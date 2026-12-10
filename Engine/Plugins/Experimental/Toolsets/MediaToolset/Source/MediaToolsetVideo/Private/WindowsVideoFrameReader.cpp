// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/VideoFrameReader.h"
#include "MediaToolsetVideo/Mp4EditList.h"
#include "MediaToolsetVideoLog.h"

#include "HAL/Platform.h"

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/UnrealMemory.h"
#include "ImageCore.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/ScopeExit.h"
#include "VideoBackendSelection.h"

#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"

THIRD_PARTY_INCLUDES_START

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

THIRD_PARTY_INCLUDES_END

#include "Windows/HideWindowsPlatformTypes.h"
#include "Microsoft/COMPointer.h"

#endif // MEDIATOOLSET_WITH_MEDIA_FOUNDATION

namespace UE::MediaToolsetVideo
{
	bool IsFrameBufferRangeValid(uint64 BufferBytes, uint64 RowOffset, int32 Pitch, FIntPoint Dimensions)
	{
		if (Dimensions.X <= 0 || Dimensions.Y <= 0 || RowOffset > BufferBytes)
		{
			return false;
		}
		const uint64 RowBytes = static_cast<uint64>(Dimensions.X) * 4;
		const uint64 Stride = Pitch < 0 ? static_cast<uint64>(-static_cast<int64>(Pitch)) : static_cast<uint64>(Pitch);
		if (Stride < RowBytes || RowBytes > BufferBytes - RowOffset)
		{
			return false;
		}
		const uint64 Travel = Stride * static_cast<uint64>(Dimensions.Y - 1);
		if (Pitch < 0)
		{
			return Travel <= RowOffset;
		}
		return Travel <= BufferBytes - RowOffset && RowBytes <= BufferBytes - RowOffset - Travel;
	}
}

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION

namespace UE::MediaToolsetVideo
{
namespace
{
	/** Media Foundation reports every time in 100-nanosecond units. */
	constexpr double TicksPerSecond = 10000000.0;

	/**
	 * Bounds the walk a seek performs, because a stream whose timestamps never advance would
	 * otherwise spin forever. Long-GOP encodes can need this many samples legitimately: a screen
	 * capture written with an infinite GOP has one keyframe, so a request far enough past it is
	 * refused even though the file is sound.
	 */
	constexpr int32 MaxSamplesPerSeek = 4096;

	static FString FormatHResult(HRESULT Result)
	{
		WIDECHAR Buffer[1024] = {};
		const uint32 Length = ::FormatMessage(
			FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, Result, 0,
			Buffer, UE_ARRAY_COUNT(Buffer), nullptr);
		if (Length == 0)
		{
			return FString::Printf(TEXT("HRESULT 0x%08X"), static_cast<uint32>(Result));
		}
		return FString(Buffer).TrimStartAndEnd();
	}

	/**
	 * Everything else decodes from subsampled YUV, where no alpha exists upstream, so an RGB
	 * output's alpha byte is whatever the video processor left behind rather than transparency
	 * to be preserved.
	 */
	static bool VideoSubtypeHasAlpha(const GUID& Subtype)
	{
		return Subtype == MFVideoFormat_ARGB32
			|| Subtype == MFVideoFormat_A2R10G10B10
			|| Subtype == MFVideoFormat_A16B16G16R16F;
	}

	static FString DescribeVideoSubtype(const GUID& Subtype)
	{
		if (Subtype == MFVideoFormat_H264 || Subtype == MFVideoFormat_H264_ES)
		{
			return TEXT("H.264");
		}
		if (Subtype == MFVideoFormat_HEVC || Subtype == MFVideoFormat_HEVC_ES)
		{
			return TEXT("H.265");
		}
		if (Subtype == MFVideoFormat_MPEG2)
		{
			return TEXT("MPEG-2");
		}
		if (Subtype == MFVideoFormat_MP4V)
		{
			return TEXT("MPEG-4 Visual");
		}
		if (Subtype == MFVideoFormat_MJPG)
		{
			return TEXT("Motion JPEG");
		}
		// Uncompressed, so only ever a decode output here - but naming them keeps the
		// negotiated format legible rather than a bare D3D format number.
		if (Subtype == MFVideoFormat_ARGB32)
		{
			return TEXT("ARGB32");
		}
		if (Subtype == MFVideoFormat_RGB32)
		{
			return TEXT("RGB32");
		}
		if (Subtype == MFVideoFormat_WMV1 || Subtype == MFVideoFormat_WMV2 || Subtype == MFVideoFormat_WMV3)
		{
			return TEXT("Windows Media Video");
		}

		// Video subtype GUIDs are built from MFVideoFormat_Base with the codec's
		// FourCC in the first field, so an unlisted codec still names itself.
		FString FourCCText;
		for (int32 ByteIndex = 0; ByteIndex < 4; ++ByteIndex)
		{
			const uint8 Character = static_cast<uint8>((Subtype.Data1 >> (ByteIndex * 8)) & 0xFF);
			if (Character < 0x20 || Character > 0x7E)
			{
				return FString::Printf(TEXT("Unrecognized (0x%08X)"), static_cast<uint32>(Subtype.Data1));
			}
			FourCCText.AppendChar(static_cast<TCHAR>(Character));
		}
		return FourCCText;
	}

	/**
	 * Reads Key, an MFVideoArea attribute of Type, as a whole-pixel rectangle inside FrameSize. False when Type
	 * lacks it, or when it is empty or reaches outside the frame, so the caller can fall back to the next source.
	 */
	static bool GetVideoAreaInFrame(IMFMediaType& Type, const GUID& Key, FIntPoint FrameSize, FIntPoint& OutOffset, FIntPoint& OutSize)
	{
		MFVideoArea Area = {};
		UINT32 BlobBytes = 0;
		if (FAILED(Type.GetBlob(Key, reinterpret_cast<UINT8*>(&Area), sizeof(Area), &BlobBytes)) || BlobBytes != sizeof(Area))
		{
			return false;
		}
		// MFOffset is 16.16 fixed point; an RGB frame can only be cropped at whole pixels.
		const FIntPoint Offset(
			FMath::RoundToInt32(Area.OffsetX.value + Area.OffsetX.fract / 65536.0),
			FMath::RoundToInt32(Area.OffsetY.value + Area.OffsetY.fract / 65536.0));
		const FIntPoint Size(static_cast<int32>(Area.Area.cx), static_cast<int32>(Area.Area.cy));
		if (Offset.X < 0 || Offset.Y < 0 || Size.X <= 0 || Size.Y <= 0
			|| Size.X > FrameSize.X - Offset.X || Size.Y > FrameSize.Y - Offset.Y)
		{
			return false;
		}
		OutOffset = Offset;
		OutSize = Size;
		return true;
	}
}

/**
 * Media Foundation video reader.
 *
 * Owns its own MFStartup/MFShutdown pair rather than sharing a process-wide one:
 * a tool call is the only thing that opens a video, so nothing binds to the
 * delay-loaded Media Foundation DLLs until an agent asks for a frame.
 */
class FWindowsVideoFrameReader final : public IVideoFrameReader
{
public:
	virtual ~FWindowsVideoFrameReader() override;

	virtual bool Open(const FString& FilesystemPath, FString& OutError) override;

	virtual const FVideoFileInfo& GetInfo() const override
	{
		return Info;
	}

	virtual bool ReadFrameAt(double InTimeSeconds, FImage& OutImage,
		double& OutActualTimeSeconds, TFunctionRef<bool()> ShouldAbort, FString& OutError) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend bool CopyVideoSampleForTesting(
		IMFSample& Sample,
		FIntPoint Dimensions,
		int32 Stride,
		FIntPoint ApertureOffset,
		FIntPoint ApertureSize,
		FImage& OutImage,
		FString& OutError);
#endif

	bool StartMediaFoundation(FString& OutError);

	/**
	 * How a decoded sample is laid out in memory, captured with each retained sample.
	 *
	 * A mid-stream MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED re-caches the members while the
	 * covering frame is still one from the old format; reading that buffer with the new stride
	 * runs off the end of it.
	 */
	struct FOutputLayout
	{
		/** The decoded buffer's size, which codecs pad to whole macroblocks, e.g. 1920x1088 for 1080p. */
		FIntPoint FrameSize = FIntPoint::ZeroValue;
		/** The displayed rectangle within FrameSize: what OutImage holds. */
		FIntPoint ApertureOffset = FIntPoint::ZeroValue;
		FIntPoint Dimensions = FIntPoint::ZeroValue;
		GUID Subtype = GUID_NULL;
		int32 Stride = 0;
		bool bNativeHasAlpha = false;
	};

	/**
	 * Lowers PresentationOffsetTicks to the first decoded frame's time, for Media
	 * Foundation versions that apply the edit list themselves. False only when the
	 * output layout could not be re-read.
	 */
	bool MeasurePresentationOffset(FString& OutError);

	bool CacheOutputLayout(FString& OutError);

	/**
	 * Sets Info.Dimensions and OutputApertureOffset to the displayed part of OutputFrameSize: the decoder output's
	 * minimum display aperture, else its geometric aperture, else the same two from the native stream type, else
	 * the whole frame.
	 */
	void CacheDisplayAperture(IMFMediaType& CurrentType);

	FOutputLayout CurrentOutputLayout() const;

	bool CopySampleToImage(IMFSample& Sample, const FOutputLayout& Layout, FImage& OutImage,
		FString& OutError) const;

	TComPtr<IMFSourceReader> SourceReader;

	FVideoFileInfo Info;

	/**
	 * Gap between the sample times Media Foundation reports and the presentation
	 * timeline the file's edit list defines. Added to seek targets and subtracted
	 * from reported times so both sides of this class speak the presentation
	 * timeline; zero wherever there is no edit to honour, and zero where Media
	 * Foundation has already applied the edit itself, which some Windows versions do.
	 */
	int64 PresentationOffsetTicks = 0;

	/**
	 * Subtype the decode output is currently in.
	 *
	 * ARGB32 or RGB32 as Open negotiates it, but re-read from the reader on every
	 * layout cache, since the stream can change format mid-decode.
	 */
	GUID OutputSubtype = GUID_NULL;

	/** Whether the file's own format carries alpha, and so whether alpha is meaningful. */
	bool bNativeFormatHasAlpha = false;

	/** Signed row pitch of the decoded output; negative where frames arrive bottom-up. */
	int32 OutputStride = 0;

	/** Decoded buffer size and the display aperture's offset within it; Info.Dimensions is the aperture's size. */
	FIntPoint OutputFrameSize = FIntPoint::ZeroValue;
	FIntPoint OutputApertureOffset = FIntPoint::ZeroValue;

	/** Which attribute the aperture came from, for the decode log line. */
	const TCHAR* OutputApertureSource = TEXT("MF_MT_FRAME_SIZE");

	bool bMediaFoundationStarted = false;
	bool bOwnsComInitialization = false;

	/** Thread owning the COM and Media Foundation references, or 0 before Open. */
	uint32 OwningThreadId = 0;
};

FWindowsVideoFrameReader::~FWindowsVideoFrameReader()
{
	ensureMsgf(OwningThreadId == 0 || OwningThreadId == FPlatformTLS::GetCurrentThreadId(),
		TEXT("A video reader opened on thread %u is being destroyed on thread %u. Its COM "
			"apartment and Media Foundation references must be released on the thread that "
			"took them."),
		OwningThreadId, FPlatformTLS::GetCurrentThreadId());

	// The source reader must be released while Media Foundation is still up.
	SourceReader.Reset();

	if (bMediaFoundationStarted)
	{
		::MFShutdown();
	}

	// The reference belongs to the thread that took it, including the S_FALSE case where
	// CoInitializeEx still took one.
	if (bOwnsComInitialization)
	{
		::CoUninitialize();
	}
}

bool IsMediaFoundationInstalled(FString& OutError)
{
	// Media Foundation is delay-loaded, so calling into a missing DLL raises a structured
	// exception rather than failing the call. Probing every module this reader binds turns
	// that into an error message on installs that ship only some of them. The list is the
	// binary's own delay-load table, not the SDK documentation, which still attributes
	// MFCreateFile to mf.dll where this links it from mfplat.
	static const TCHAR* const RequiredModules[] = {
		TEXT("mfplat.dll"), TEXT("mfreadwrite.dll"), TEXT("propsys.dll")
	};
	for (const TCHAR* RequiredModule : RequiredModules)
	{
		void* ModuleHandle = FPlatformProcess::GetDllHandle(RequiredModule);
		if (!ModuleHandle)
		{
			OutError = FString::Printf(
				TEXT("Windows Media Foundation is not installed on this system (%s is missing)."),
				RequiredModule);
			return false;
		}
		FPlatformProcess::FreeDllHandle(ModuleHandle);
	}
	return true;
}

bool FWindowsVideoFrameReader::StartMediaFoundation(FString& OutError)
{
	if (!IsMediaFoundationInstalled(OutError))
	{
		return false;
	}

	// Recorded before the first reference is taken, so a partial failure still names the
	// owning thread.
	OwningThreadId = FPlatformTLS::GetCurrentThreadId();

	// A single-threaded apartment on a worker that never pumps messages, where MTA would be the
	// conventional choice. Sound because this reader only calls IMFSourceReader::ReadSample
	// synchronously, which returns its sample on the calling thread and needs no pump to deliver
	// it; kept because it is the apartment every test and measurement has run under.
	const HRESULT ComResult = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	// RPC_E_CHANGED_MODE means the thread already joined a different apartment,
	// which Media Foundation tolerates. It did not take a reference, so it must
	// not be balanced with CoUninitialize.
	bOwnsComInitialization = SUCCEEDED(ComResult);
	if (FAILED(ComResult) && ComResult != RPC_E_CHANGED_MODE)
	{
		OutError = FString::Printf(TEXT("Could not initialize COM: %s"), *FormatHResult(ComResult));
		return false;
	}

	const HRESULT StartupResult = ::MFStartup(MF_VERSION);
	if (FAILED(StartupResult))
	{
		if (bOwnsComInitialization)
		{
			::CoUninitialize();
			bOwnsComInitialization = false;
		}

		// E_NOTIMPL means the DLLs are present but stubbed out, which is a
		// configuration rather than a fault.
		OutError = StartupResult == E_NOTIMPL
			? FString(TEXT("Windows Media Foundation is not available on this system."))
			: FString::Printf(TEXT("Could not start Windows Media Foundation: %s"),
				*FormatHResult(StartupResult));
		return false;
	}

	bMediaFoundationStarted = true;
	return true;
}

bool FWindowsVideoFrameReader::Open(const FString& FilesystemPath, FString& OutError)
{
	// The single-flag teardown releases one COM and one Media Foundation reference, so a
	// second Open would leak whatever the first took.
	if (SourceReader || bMediaFoundationStarted)
	{
		OutError = TEXT("This video reader is already open; construct another reader instead.");
		return false;
	}

	if (!StartMediaFoundation(OutError))
	{
		return false;
	}

	TComPtr<IMFAttributes> Attributes;
	HRESULT Result = ::MFCreateAttributes(&Attributes, 1);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not create source reader attributes: %s"),
			*FormatHResult(Result));
		return false;
	}

	// Lets the source reader insert the video processor that converts the decoder's
	// native YUV output into the ARGB32 requested below.
	Result = Attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, 1);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not enable video processing: %s"),
			*FormatHResult(Result));
		return false;
	}

	// Open a filesystem path, not a URL: '#' and '%' are ordinary filename
	// characters and must not be interpreted as fragments or percent escapes.
	TComPtr<IMFByteStream> ByteStream;
	Result = ::MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
		MF_FILEFLAGS_NONE, *FilesystemPath, &ByteStream);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not open the video file: %s"),
			*FormatHResult(Result));
		return false;
	}

	Result = ::MFCreateSourceReaderFromByteStream(ByteStream, Attributes, &SourceReader);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Not a media file Windows Media Foundation can read: %s"),
			*FormatHResult(Result));
		return false;
	}

	PROPVARIANT DurationVariant;
	::PropVariantInit(&DurationVariant);
	if (SUCCEEDED(SourceReader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,
		MF_PD_DURATION, &DurationVariant)))
	{
		int64 DurationTicks = 0;
		if (SUCCEEDED(::PropVariantToInt64(DurationVariant, &DurationTicks)) && DurationTicks > 0)
		{
			Info.DurationSeconds = static_cast<double>(DurationTicks) / TicksPerSecond;
		}
	}
	::PropVariantClear(&DurationVariant);

	// Read from the container rather than the reader: the duration above already
	// counts from the edit list, so leaving sample times on the composition timeline
	// would put the final frames past a duration derived from a different origin.
	// This is only an upper bound; Open checks it against the first decoded frame
	// once the output type is set.
	PresentationOffsetTicks = FMath::Max<int64>(0,
		FMath::RoundToInt64(ReadMp4VideoPresentationOffsetSeconds(FilesystemPath) * TicksPerSecond));

	Result = SourceReader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, false);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not deselect the media streams: %s"),
			*FormatHResult(Result));
		return false;
	}

	Result = SourceReader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, true);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("The file has no video stream: %s"), *FormatHResult(Result));
		return false;
	}

	// The codec and frame rate come from the native type: once the output type is
	// set below, the reader reports the converted ARGB32 subtype instead.
	TComPtr<IMFMediaType> NativeType;
	Result = SourceReader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &NativeType);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("The file has no readable video stream: %s"),
			*FormatHResult(Result));
		return false;
	}

	GUID NativeSubtype = GUID_NULL;
	if (SUCCEEDED(NativeType->GetGUID(MF_MT_SUBTYPE, &NativeSubtype)))
	{
		Info.VideoCodec = DescribeVideoSubtype(NativeSubtype);
		bNativeFormatHasAlpha = VideoSubtypeHasAlpha(NativeSubtype);
	}

	uint32 FrameRateNumerator = 0;
	uint32 FrameRateDenominator = 0;
	if (SUCCEEDED(::MFGetAttributeRatio(NativeType, MF_MT_FRAME_RATE,
		&FrameRateNumerator, &FrameRateDenominator)) && FrameRateDenominator != 0)
	{
		Info.FrameRate = static_cast<double>(FrameRateNumerator) / static_cast<double>(FrameRateDenominator);
	}

	// Both are byte-order BGRA on little-endian hardware, so a decoded frame lands
	// in FImage's BGRA8 layout without a second conversion pass. ARGB32 is tried
	// first for its real alpha, but the video processor does not offer it for every
	// decoder, so RGB32 is accepted as well.
	const GUID CandidateSubtypes[] = { MFVideoFormat_ARGB32, MFVideoFormat_RGB32 };
	HRESULT LastSubtypeResult = E_FAIL;
	bool bOutputTypeSet = false;
	for (const GUID& CandidateSubtype : CandidateSubtypes)
	{
		TComPtr<IMFMediaType> OutputType;
		Result = ::MFCreateMediaType(&OutputType);
		if (SUCCEEDED(Result))
		{
			Result = OutputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		}
		if (SUCCEEDED(Result))
		{
			Result = OutputType->SetGUID(MF_MT_SUBTYPE, CandidateSubtype);
		}
		if (SUCCEEDED(Result))
		{
			Result = SourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,
				nullptr, OutputType);
		}
		if (SUCCEEDED(Result))
		{
			OutputSubtype = CandidateSubtype;
			bOutputTypeSet = true;
			break;
		}
		LastSubtypeResult = Result;
	}

	if (!bOutputTypeSet)
	{
		// Names the codec so the failure identifies which format is unsupported.
		OutError = FString::Printf(
			TEXT("No installed decoder can convert this video from %s to ARGB32 or RGB32: %s"),
			Info.VideoCodec.IsEmpty() ? TEXT("an unidentified codec") : *Info.VideoCodec,
			*FormatHResult(LastSubtypeResult));
		return false;
	}

	if (!CacheOutputLayout(OutError))
	{
		return false;
	}

	// Whether sample times include the edit list depends on the Windows version:
	// Windows 11 reports the first frame at the edit list's offset, Windows Server
	// 2022 at zero, having applied the edit already. Adding the container's offset
	// there as well would seek that much late and label each frame that much early.
	// The first frame's time shows which case applies, since it sits at the offset
	// only when the edit was left to this class.
	if (PresentationOffsetTicks > 0 && !MeasurePresentationOffset(OutError))
	{
		return false;
	}

	// The negotiated subtype and the stride's sign are what decide whether frames
	// carry alpha and whether they arrive bottom-up, and neither is visible from
	// the file itself.
	UE_LOGF(LogMediaToolsetVideo, Log,
		"Decoding %ls as %ls into a %dx%d %ls output, cropped to %dx%d at (%d, %d) by %ls (source alpha: %ls, stride: %d).",
		*FilesystemPath, *Info.VideoCodec, OutputFrameSize.X, OutputFrameSize.Y,
		*DescribeVideoSubtype(OutputSubtype), Info.Dimensions.X, Info.Dimensions.Y,
		OutputApertureOffset.X, OutputApertureOffset.Y, OutputApertureSource,
		bNativeFormatHasAlpha ? TEXT("yes") : TEXT("no"), OutputStride);

	if (Info.FrameRate > 0.0 && Info.DurationSeconds > 0.0)
	{
		Info.FrameCount = FMath::RoundToInt64(Info.DurationSeconds * Info.FrameRate);
	}

	// Left deselected: the audio stream only has to resolve, not decode.
	TComPtr<IMFMediaType> AudioType;
	Info.bHasAudio = SUCCEEDED(SourceReader->GetNativeMediaType(
		MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &AudioType));

	return true;
}

bool FWindowsVideoFrameReader::MeasurePresentationOffset(FString& OutError)
{
	PROPVARIANT StartVariant;
	HRESULT Result = ::InitPropVariantFromInt64(0, &StartVariant);
	if (SUCCEEDED(Result))
	{
		Result = SourceReader->SetCurrentPosition(GUID_NULL, StartVariant);
		::PropVariantClear(&StartVariant);
	}
	if (FAILED(Result))
	{
		// Keeps the container's offset, which is what every seek assumed before this check.
		return true;
	}

	// ReadFrameAt seeks before every read, so leaving the reader past the first
	// frame here costs nothing.
	for (int32 SampleIndex = 0; SampleIndex < MaxSamplesPerSeek; ++SampleIndex)
	{
		TComPtr<IMFSample> Sample;
		DWORD Flags = 0;
		LONGLONG ReadTicks = 0;
		Result = SourceReader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr,
			&Flags, &ReadTicks, &Sample);
		if (FAILED(Result) || (Flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)))
		{
			// Left to ReadFrameAt, which reports a stream that cannot decode with the request it failed on.
			return true;
		}

		if ((Flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !CacheOutputLayout(OutError))
		{
			return false;
		}

		if (!Sample)
		{
			continue;
		}

		LONGLONG SampleTicks = ReadTicks;
		if (FAILED(Sample->GetSampleTime(&SampleTicks)))
		{
			SampleTicks = ReadTicks;
		}
		PresentationOffsetTicks = FMath::Clamp<int64>(SampleTicks, 0, PresentationOffsetTicks);
		return true;
	}
	return true;
}

bool FWindowsVideoFrameReader::CacheOutputLayout(FString& OutError)
{
	TComPtr<IMFMediaType> CurrentType;
	HRESULT Result = SourceReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &CurrentType);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not read the decode output format: %s"),
			*FormatHResult(Result));
		return false;
	}

	// Re-read rather than trusting what Open negotiated: this also runs after the
	// reader reports MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED mid-stream, where a
	// stale subtype would mislead the derived-stride fallback below.
	GUID CurrentSubtype = GUID_NULL;
	if (SUCCEEDED(CurrentType->GetGUID(MF_MT_SUBTYPE, &CurrentSubtype)))
	{
		OutputSubtype = CurrentSubtype;
	}

	uint32 Width = 0;
	uint32 Height = 0;
	Result = ::MFGetAttributeSize(CurrentType, MF_MT_FRAME_SIZE, &Width, &Height);
	if (FAILED(Result) || Width == 0 || Height == 0)
	{
		OutError = FString::Printf(TEXT("Could not read the video dimensions: %s"),
			*FormatHResult(Result));
		return false;
	}
	OutputFrameSize = FIntPoint(static_cast<int32>(Width), static_cast<int32>(Height));
	CacheDisplayAperture(*CurrentType.Get());

	// MF_MT_DEFAULT_STRIDE is a signed value carried in a UINT32 attribute; the
	// sign is the orientation, so it must survive the round trip.
	uint32 DefaultStride = 0;
	if (SUCCEEDED(CurrentType->GetUINT32(MF_MT_DEFAULT_STRIDE, &DefaultStride)) && DefaultStride != 0)
	{
		OutputStride = static_cast<int32>(DefaultStride);
		return true;
	}

	LONG DerivedStride = 0;
	if (SUCCEEDED(::MFGetStrideForBitmapInfoHeader(OutputSubtype.Data1, Width, &DerivedStride))
		&& DerivedStride != 0)
	{
		OutputStride = static_cast<int32>(DerivedStride);
		return true;
	}

	OutputStride = static_cast<int32>(Width) * 4;
	return true;
}

void FWindowsVideoFrameReader::CacheDisplayAperture(IMFMediaType& CurrentType)
{
	// Left null on failure, which skips the native sources.
	TComPtr<IMFMediaType> NativeType;
	SourceReader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, MF_SOURCE_READER_CURRENT_TYPE_INDEX, &NativeType);

	struct FApertureSource
	{
		IMFMediaType* Type;
		const GUID& Key;
		const TCHAR* Name;
	};
	const FApertureSource Sources[] = {
		{ &CurrentType, MF_MT_MINIMUM_DISPLAY_APERTURE, TEXT("MF_MT_MINIMUM_DISPLAY_APERTURE") },
		{ &CurrentType, MF_MT_GEOMETRIC_APERTURE, TEXT("MF_MT_GEOMETRIC_APERTURE") },
		{ NativeType.Get(), MF_MT_MINIMUM_DISPLAY_APERTURE, TEXT("the native MF_MT_MINIMUM_DISPLAY_APERTURE") },
		{ NativeType.Get(), MF_MT_GEOMETRIC_APERTURE, TEXT("the native MF_MT_GEOMETRIC_APERTURE") },
	};
	for (const FApertureSource& Source : Sources)
	{
		FIntPoint Offset;
		FIntPoint Size;
		if (Source.Type && GetVideoAreaInFrame(*Source.Type, Source.Key, OutputFrameSize, Offset, Size))
		{
			OutputApertureOffset = Offset;
			Info.Dimensions = Size;
			OutputApertureSource = Source.Name;
			return;
		}
	}
	OutputApertureOffset = FIntPoint::ZeroValue;
	Info.Dimensions = OutputFrameSize;
	OutputApertureSource = TEXT("MF_MT_FRAME_SIZE");
}

bool FWindowsVideoFrameReader::ReadFrameAt(double InTimeSeconds, FImage& OutImage,
	double& OutActualTimeSeconds, TFunctionRef<bool()> ShouldAbort, FString& OutError)
{
	if (!SourceReader)
	{
		OutError = TEXT("No video file is open.");
		return false;
	}

	// Clamped before the conversion, since a huge time would overflow int64 ticks. Past
	// the duration the answer is the last frame anyway, and with no duration the bound
	// still leaves headroom for the presentation offset added below.
	const double MaxRequestSeconds = Info.DurationSeconds > 0.0
		? Info.DurationSeconds
		: static_cast<double>(MAX_int64 / 4) / TicksPerSecond;
	// Rounded, not truncated: a time that lands exactly on a frame boundary is not
	// exactly representable as a double, so truncating the product lands a tick
	// short and answers with the previous frame.
	int64 RequestedTicks = FMath::RoundToInt64(FMath::Clamp(InTimeSeconds, 0.0, MaxRequestSeconds) * TicksPerSecond);

	// A request at or past the duration seeks past the last frame, where the first
	// read returns end-of-stream carrying no sample and there is nothing to hand
	// back. Clamping into the final frame's interval makes the last frame the
	// answer instead of an error. A container that declares no duration cannot be
	// clamped, and such a request still fails below.
	const int64 LastTick = Info.DurationSeconds > 0.0
		? FMath::Max<int64>(0, static_cast<int64>(Info.DurationSeconds * TicksPerSecond) - 1)
		: INDEX_NONE;
	if (LastTick != INDEX_NONE)
	{
		RequestedTicks = FMath::Clamp<int64>(RequestedTicks, 0, LastTick);
	}

	// Reported rather than the caller's value, so a clamped request describes the
	// moment actually sought.
	const double RequestedSeconds = static_cast<double>(RequestedTicks) / TicksPerSecond;

	// Everything from here to the reported answer is in the file's composition
	// timeline, which is what seeks and sample times use. Each term is bounded on its own
	// but their sum is not, and a file declaring both an extreme duration and an extreme
	// edit list would leave the signed domain rather than merely seek to the wrong place.
	const int64 SeekTicks = PresentationOffsetTicks > MAX_int64 - RequestedTicks
		? MAX_int64
		: RequestedTicks + PresentationOffsetTicks;

	// Where sample times leave the edit list unapplied, the duration counts from the edit list
	// while sample times do not, so the last frames sit past the duration the source reader
	// admits and it answers a seek there with end-of-stream and no sample. Starting the walk
	// inside the range it accepts still reaches them.
	const int64 SeekPositionTicks = LastTick != INDEX_NONE ? FMath::Clamp<int64>(SeekTicks, 0, LastTick) : SeekTicks;

	PROPVARIANT PositionVariant;
	HRESULT Result = ::InitPropVariantFromInt64(SeekPositionTicks, &PositionVariant);
	if (SUCCEEDED(Result))
	{
		Result = SourceReader->SetCurrentPosition(GUID_NULL, PositionVariant);
		::PropVariantClear(&PositionVariant);
	}
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not seek to %.3f seconds: %s"),
			RequestedSeconds, *FormatHResult(Result));
		return false;
	}

	// SetCurrentPosition lands on the keyframe at or before the request, which can
	// be a whole keyframe interval early, so every frame from there is decoded and
	// discarded until one is still on screen at the requested time. Returning the
	// first sample after the seek would silently describe an earlier moment.
	TComPtr<IMFSample> CoveringSample;
	int64 CoveringTicks = 0;
	FOutputLayout CoveringLayout;

	// Separates "stopped because a frame covers the request" from "stopped because
	// the walk hit its ceiling". Without it, exhausting the ceiling would return
	// the last frame decoded as though it were the answer.
	bool bFoundCoveringFrame = false;

	for (int32 SampleIndex = 0; SampleIndex < MaxSamplesPerSeek; ++SampleIndex)
	{
		if (ShouldAbort())
		{
			OutError = TEXT("Video decoding was stopped before reaching the requested time.");
			return false;
		}
		TComPtr<IMFSample> Sample;
		DWORD Flags = 0;
		LONGLONG ReadTicks = 0;
		Result = SourceReader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr,
			&Flags, &ReadTicks, &Sample);
		if (FAILED(Result))
		{
			OutError = FString::Printf(TEXT("Could not decode a frame at %.3f seconds: %s"),
				RequestedSeconds, *FormatHResult(Result));
			return false;
		}

		if (Flags & MF_SOURCE_READERF_ERROR)
		{
			OutError = FString::Printf(
				TEXT("The video stream reported an error while decoding %.3f seconds."),
				RequestedSeconds);
			return false;
		}

		if (Flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
		{
			if (!CacheOutputLayout(OutError))
			{
				return false;
			}
		}

		if (Flags & MF_SOURCE_READERF_ENDOFSTREAM)
		{
			// End of stream carries no sample of its own. Whatever was decoded before
			// it is the final frame, which is the right answer for a request inside
			// that frame's interval.
			bFoundCoveringFrame = CoveringSample.IsValid();
			break;
		}

		if (!Sample)
		{
			// A stream tick carries no frame; keep reading.
			continue;
		}

		LONGLONG SampleTicks = ReadTicks;
		if (FAILED(Sample->GetSampleTime(&SampleTicks)))
		{
			SampleTicks = ReadTicks;
		}

		int64 SampleDurationTicks = 0;
		LONGLONG ReportedDuration = 0;
		if (SUCCEEDED(Sample->GetSampleDuration(&ReportedDuration)) && ReportedDuration > 0)
		{
			SampleDurationTicks = ReportedDuration;
		}
		else if (Info.FrameRate > 0.0)
		{
			SampleDurationTicks = static_cast<int64>(TicksPerSecond / Info.FrameRate);
		}

		if (SampleTicks > SeekTicks)
		{
			// This frame is not on screen yet at the requested time, so the one
			// before it still is. Bracketing this way is the only test available to
			// a variable-frame-rate container that reports neither a sample duration
			// nor a frame rate: with no duration to add, the next frame's start is
			// what proves the previous frame was still showing.
			if (CoveringSample)
			{
				bFoundCoveringFrame = true;
				break;
			}

			// The request precedes the first frame, so this is the closest thing to an answer.
			CoveringSample = Sample;
			CoveringTicks = SampleTicks;
			CoveringLayout = CurrentOutputLayout();
			bFoundCoveringFrame = true;
			break;
		}

		CoveringSample = Sample;
		CoveringTicks = SampleTicks;
		CoveringLayout = CurrentOutputLayout();

		// A frame whose presentation interval ends at or before the request is part
		// of the run-up from the keyframe, not the frame the caller asked about.
		// Skipped where the interval length is unknown; the bracket above catches
		// that case on the following sample instead.
		if (SampleDurationTicks > 0 && SampleTicks + SampleDurationTicks > SeekTicks)
		{
			bFoundCoveringFrame = true;
			break;
		}
	}

	if (!CoveringSample)
	{
		OutError = FString::Printf(TEXT("No video frame could be decoded at %.3f seconds."),
			RequestedSeconds);
		return false;
	}

	if (!bFoundCoveringFrame)
	{
		// Reachable with perfectly ordered timestamps whenever SetCurrentPosition
		// reports success without moving, as index-less and fragmented files can, so
		// this cannot be treated as the frame that was asked for.
		OutError = FString::Printf(
			TEXT("Gave up after decoding %d frames without reaching %.3f seconds; the stream's ")
			TEXT("timestamps do not advance, or its keyframes are further apart than that."),
			MaxSamplesPerSeek, RequestedSeconds);
		return false;
	}

	OutActualTimeSeconds =
		static_cast<double>(FMath::Max<int64>(0, CoveringTicks - PresentationOffsetTicks)) / TicksPerSecond;
	return CopySampleToImage(*CoveringSample, CoveringLayout, OutImage, OutError);
}

FWindowsVideoFrameReader::FOutputLayout FWindowsVideoFrameReader::CurrentOutputLayout() const
{
	FOutputLayout Layout;
	Layout.FrameSize = OutputFrameSize;
	Layout.ApertureOffset = OutputApertureOffset;
	Layout.Dimensions = Info.Dimensions;
	Layout.Subtype = OutputSubtype;
	Layout.Stride = OutputStride;
	Layout.bNativeHasAlpha = bNativeFormatHasAlpha;
	return Layout;
}

bool FWindowsVideoFrameReader::CopySampleToImage(IMFSample& Sample, const FOutputLayout& Layout,
	FImage& OutImage, FString& OutError) const
{
	if (Layout.FrameSize.X <= 0 || Layout.FrameSize.Y <= 0 || Layout.FrameSize.X > MAX_int32 / 4
		|| Layout.Dimensions.X <= 0 || Layout.Dimensions.Y <= 0 || Layout.ApertureOffset.X < 0 || Layout.ApertureOffset.Y < 0
		|| Layout.Dimensions.X > Layout.FrameSize.X - Layout.ApertureOffset.X || Layout.Dimensions.Y > Layout.FrameSize.Y - Layout.ApertureOffset.Y)
	{
		OutError = TEXT("The decoded frame has invalid dimensions.");
		return false;
	}
	const int32 RowBytes = Layout.FrameSize.X * 4;
	TComPtr<IMFMediaBuffer> Buffer;
	HRESULT Result = Sample.ConvertToContiguousBuffer(&Buffer);
	if (FAILED(Result))
	{
		OutError = FString::Printf(TEXT("Could not access the decoded frame: %s"), *FormatHResult(Result));
		return false;
	}

	TComPtr<IMF2DBuffer2> Buffer2D;
	bool bLocked2D = false;
	bool bLocked = false;
	ON_SCOPE_EXIT
	{
		if (bLocked2D)
		{
			Buffer2D->Unlock2D();
		}
		else if (bLocked)
		{
			Buffer->Unlock();
		}
	};

	BYTE* Base = nullptr;
	BYTE* Scanline = nullptr;
	DWORD BufferBytes = 0;
	int32 Pitch = Layout.Stride;
	TArray64<uint8> Packed;
	if (SUCCEEDED(Buffer2D.FromQueryInterface(IID_IMF2DBuffer2, Buffer)) && Buffer2D)
	{
		LONG LockedPitch = 0;
		Result = Buffer2D->Lock2DSize(MF2DBuffer_LockFlags_Read, &Scanline, &LockedPitch, &Base, &BufferBytes);
		if (FAILED(Result))
		{
			OutError = FString::Printf(TEXT("Could not lock the decoded frame: %s"), *FormatHResult(Result));
			return false;
		}
		bLocked2D = true;
		Pitch = LockedPitch;
	}
	else
	{
		TComPtr<IMF2DBuffer> Legacy2D;
		if (SUCCEEDED(Legacy2D.FromQueryInterface(IID_IMF2DBuffer, Buffer)) && Legacy2D)
		{
			// A legacy 2D lock exposes pitch but not allocation bounds. Use it only
			// to identify orientation, then request the bounded packed representation.
			{
				BYTE* IgnoredScanline = nullptr;
				LONG NativePitch = 0;
				Result = Legacy2D->Lock2D(&IgnoredScanline, &NativePitch);
				if (FAILED(Result))
				{
					OutError = TEXT("Could not determine the decoded frame orientation.");
					return false;
				}
				ON_SCOPE_EXIT
				{
					Legacy2D->Unlock2D();
				};
				Pitch = NativePitch < 0 ? -RowBytes : RowBytes;
			}
			Result = Legacy2D->GetContiguousLength(&BufferBytes);
			const uint64 ExpectedBytes = static_cast<uint64>(RowBytes) * Layout.FrameSize.Y;
			if (FAILED(Result) || BufferBytes != ExpectedBytes)
			{
				OutError = TEXT("The packed frame size does not match its dimensions.");
				return false;
			}
			Packed.SetNumUninitialized(BufferBytes);
			Result = Legacy2D->ContiguousCopyTo(Packed.GetData(), BufferBytes);
			if (FAILED(Result))
			{
				OutError = TEXT("Could not copy the packed decoded frame.");
				return false;
			}
			Base = Packed.GetData();
		}
		else
		{
			Result = Buffer->Lock(&Base, nullptr, &BufferBytes);
			if (FAILED(Result))
			{
				OutError = FString::Printf(TEXT("Could not lock the decoded frame: %s"), *FormatHResult(Result));
				return false;
			}
			bLocked = true;
		}
		const uint64 RowOffset = Pitch < 0 ? static_cast<uint64>(-static_cast<int64>(Pitch)) * (Layout.FrameSize.Y - 1) : 0;
		if (!Base || !IsFrameBufferRangeValid(BufferBytes, RowOffset, Pitch, Layout.FrameSize))
		{
			OutError = TEXT("The decoded frame buffer is too small for its layout.");
			return false;
		}
		Scanline = Base + RowOffset;
	}

	const UPTRINT BaseAddress = reinterpret_cast<UPTRINT>(Base);
	const UPTRINT RowAddress = reinterpret_cast<UPTRINT>(Scanline);
	if (!Base || !Scanline || RowAddress < BaseAddress ||
		!IsFrameBufferRangeValid(BufferBytes, RowAddress - BaseAddress, Pitch, Layout.FrameSize))
	{
		OutError = TEXT("The decoded frame buffer is too small for its layout.");
		return false;
	}

	// The whole buffer was range-checked above, and the aperture lies inside it, so every row read here is in bounds.
	Scanline += static_cast<int64>(Pitch) * Layout.ApertureOffset.Y + static_cast<int64>(Layout.ApertureOffset.X) * 4;
	const int32 ApertureRowBytes = Layout.Dimensions.X * 4;
	OutImage.Init(Layout.Dimensions.X, Layout.Dimensions.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	const bool bNeedsOpaqueAlpha = !(Layout.bNativeHasAlpha && Layout.Subtype == MFVideoFormat_ARGB32);
	uint8* DestRow = OutImage.RawData.GetData();
	for (int32 Row = 0; Row < Layout.Dimensions.Y; ++Row)
	{
		FMemory::Memcpy(DestRow, Scanline, ApertureRowBytes);
		if (bNeedsOpaqueAlpha)
		{
			for (int32 Alpha = 3; Alpha < ApertureRowBytes; Alpha += 4)
			{
				DestRow[Alpha] = 0xFF;
			}
		}
		DestRow += ApertureRowBytes;
		if (Row + 1 < Layout.Dimensions.Y)
		{
			Scanline += Pitch;
		}
	}
	return true;
}

TUniquePtr<IVideoFrameReader> CreateMediaFoundationVideoFrameReader()
{
	return MakeUnique<FWindowsVideoFrameReader>();
}

#if WITH_DEV_AUTOMATION_TESTS
bool CopyVideoSampleForTesting(
	IMFSample& Sample,
	FIntPoint Dimensions,
	int32 Stride,
	FImage& OutImage,
	FString& OutError)
{
	return CopyVideoSampleForTesting(Sample, Dimensions, Stride, FIntPoint::ZeroValue, Dimensions, OutImage, OutError);
}

bool CopyVideoSampleForTesting(
	IMFSample& Sample,
	FIntPoint Dimensions,
	int32 Stride,
	FIntPoint ApertureOffset,
	FIntPoint ApertureSize,
	FImage& OutImage,
	FString& OutError)
{
	FWindowsVideoFrameReader::FOutputLayout Layout;
	Layout.FrameSize = Dimensions;
	Layout.ApertureOffset = ApertureOffset;
	Layout.Dimensions = ApertureSize;
	Layout.Stride = Stride;
	Layout.Subtype = MFVideoFormat_RGB32;
	FWindowsVideoFrameReader Reader;
	return Reader.CopySampleToImage(Sample, Layout, OutImage, OutError);
}

bool GetMinimumDisplayApertureForTesting(IMFMediaType& Type, FIntPoint FrameSize, FIntPoint& OutOffset, FIntPoint& OutSize)
{
	return GetVideoAreaInFrame(Type, MF_MT_MINIMUM_DISPLAY_APERTURE, FrameSize, OutOffset, OutSize);
}
#endif

} // namespace UE::MediaToolsetVideo

#endif // MEDIATOOLSET_WITH_MEDIA_FOUNDATION
