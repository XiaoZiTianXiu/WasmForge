// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/VideoFileWriter.h"

#include "HAL/Platform.h"

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION

#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTLS.h"
#include "HAL/UnrealMemory.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "MediaToolsetVideoLog.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Paths.h"
#include "VideoBackendSelection.h"

#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"

THIRD_PARTY_INCLUDES_START

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

THIRD_PARTY_INCLUDES_END

#include "Windows/HideWindowsPlatformTypes.h"
#include "Microsoft/COMPointer.h"

#endif // MEDIATOOLSET_WITH_MEDIA_FOUNDATION

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION

static TAutoConsoleVariable<bool> CVarAllowHardwareEncoder(
	TEXT("r.MediaToolsetVideo.AllowHardwareEncoder"),
	false,
	TEXT("Whether video recording may use a hardware H.264 encoder. Off by default: on the machines measured, the hardware encoder was no faster than the Windows software encoder at 1920x1080 and took about three times as long to finalize the file."));

namespace UE::MediaToolsetVideo
{
namespace
{
	/** Media Foundation sample times and durations are in 100-nanosecond units. */
	constexpr double WriterTicksPerSecond = 10'000'000.0;

	FString DescribeWriterHResult(HRESULT Result)
	{
		return FString::Printf(TEXT("HRESULT 0x%08X"), static_cast<uint32>(Result));
	}

	UINT32 ComputeBitrate(FIntPoint Dimensions, double FrameRate)
	{
		const double Bitrate = static_cast<double>(Dimensions.X) * static_cast<double>(Dimensions.Y) * FrameRate * 0.1;
		return static_cast<UINT32>(FMath::Clamp<double>(Bitrate, 2'000'000.0, 50'000'000.0));
	}

	/**
	 * The sink writer converts ARGB32 to the encoder's YUV through a video processor, which by default converts to
	 * the type's constant frame rate. Across a gap in the timestamps it fills every missing tick with copies of the
	 * frame that ends the gap, so a recording would show the post-stall frame for the whole stall. With conversion
	 * off, the frame before the gap keeps its place until the next one, which the MP4 records as a longer duration.
	 */
	HRESULT DisableFrameRateConversion(IMFSinkWriter& SinkWriter, DWORD StreamIndex)
	{
		TComPtr<IMFSinkWriterEx> SinkWriterEx;
		HRESULT Hr = SinkWriter.QueryInterface(IID_PPV_ARGS(&SinkWriterEx));
		if (FAILED(Hr))
		{
			return Hr;
		}
		for (DWORD TransformIndex = 0;; ++TransformIndex)
		{
			GUID Category = GUID_NULL;
			TComPtr<IMFTransform> Transform;
			if (FAILED(SinkWriterEx->GetTransformForStream(StreamIndex, TransformIndex, &Category, &Transform)))
			{
				return S_OK;
			}
			if (Category != MFT_CATEGORY_VIDEO_PROCESSOR)
			{
				continue;
			}
			// A processor without attributes cannot take the setting, but still converts colour, so the recording goes
			// on; only its gaps may show the frame that ends them.
			TComPtr<IMFAttributes> TransformAttributes;
			Hr = Transform->GetAttributes(&TransformAttributes);
			if (FAILED(Hr) || !TransformAttributes)
			{
				UE_LOGF(LogMediaToolsetVideo, Warning, "The video processor exposes no attributes (%ls), so its frame-rate conversion stays on.", *DescribeWriterHResult(Hr));
				continue;
			}
			Hr = TransformAttributes->SetUINT32(MF_XVP_DISABLE_FRC, 1);
			if (FAILED(Hr))
			{
				return Hr;
			}
		}
	}
}

/**
 * Media Foundation H.264 MP4 writer.
 *
 * Like the reader, owns its own COM and MFStartup references, so nothing binds to the delay-loaded
 * Media Foundation DLLs until a recording opens one.
 */
class FWindowsVideoFileWriter final : public IVideoFileWriter
{
public:
	virtual ~FWindowsVideoFileWriter() override;

	virtual bool Open(const FString& InFilesystemPath, FIntPoint InDimensions, double InFrameRate, FString& OutError) override;

	virtual FIntPoint GetDimensions() const override
	{
		return Dimensions;
	}

	virtual bool WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError) override;

	virtual bool Finalize(FString& OutError) override;

private:
	bool StartMediaFoundation(FString& OutError);

	/** Releases the sink writer and closes the file, so the .partial can be moved or deleted. */
	void CloseOutput();

	TComPtr<IMFSinkWriter> SinkWriter;
	TComPtr<IMFByteStream> ByteStream;
	DWORD StreamIndex = 0;

	FIntPoint Dimensions = FIntPoint::ZeroValue;
	FString FinalPath;
	FString PartialPath;
	int64 FrameDurationTicks = 1;

	bool bFinalized = false;
	/** Whether this writer created PartialPath, and so may delete it; a file already there belongs to someone else. */
	bool bCreatedPartial = false;
	bool bMediaFoundationStarted = false;
	bool bOwnsComInitialization = false;

	/** Thread owning the COM and Media Foundation references, or 0 before Open. */
	uint32 OwningThreadId = 0;
};

FWindowsVideoFileWriter::~FWindowsVideoFileWriter()
{
	ensureMsgf(OwningThreadId == 0 || OwningThreadId == FPlatformTLS::GetCurrentThreadId(),
		TEXT("A video writer opened on thread %u is being destroyed on thread %u. Its COM "
			"apartment and Media Foundation references must be released on the thread that "
			"took them."),
		OwningThreadId, FPlatformTLS::GetCurrentThreadId());

	// Both must be released while Media Foundation is still up, and the file closed before it
	// can be deleted.
	CloseOutput();
	if (!bFinalized && bCreatedPartial)
	{
		IFileManager::Get().Delete(*PartialPath, false, true, true);
	}

	if (bMediaFoundationStarted)
	{
		::MFShutdown();
	}
	if (bOwnsComInitialization)
	{
		::CoUninitialize();
	}
}

void FWindowsVideoFileWriter::CloseOutput()
{
	SinkWriter.Reset();
	if (ByteStream)
	{
		// An unfinalized sink writer can keep the byte stream referenced after its own release,
		// and an open handle would make the .partial undeletable.
		ByteStream->Close();
		ByteStream.Reset();
	}
}

bool FWindowsVideoFileWriter::StartMediaFoundation(FString& OutError)
{
	if (!IsMediaFoundationInstalled(OutError))
	{
		return false;
	}

	OwningThreadId = FPlatformTLS::GetCurrentThreadId();

	// Same apartment as the reader. The sink writer is driven synchronously from this one thread,
	// so a single-threaded apartment that never pumps messages is sufficient.
	const HRESULT ComResult = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	// RPC_E_CHANGED_MODE means the thread already joined a different apartment and took no
	// reference, so it must not be balanced with CoUninitialize.
	bOwnsComInitialization = SUCCEEDED(ComResult);
	if (FAILED(ComResult) && ComResult != RPC_E_CHANGED_MODE)
	{
		OutError = FString::Printf(TEXT("Could not initialize COM (%s)."), *DescribeWriterHResult(ComResult));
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
		OutError = StartupResult == E_NOTIMPL
			? FString(TEXT("Windows Media Foundation is not available on this system."))
			: FString::Printf(TEXT("Could not start Windows Media Foundation (%s)."), *DescribeWriterHResult(StartupResult));
		return false;
	}

	bMediaFoundationStarted = true;
	return true;
}

bool FWindowsVideoFileWriter::Open(const FString& InFilesystemPath, FIntPoint InDimensions, double InFrameRate, FString& OutError)
{
	// Teardown releases one COM and one Media Foundation reference, so a second Open would leak
	// whatever the first took.
	if (bMediaFoundationStarted || SinkWriter)
	{
		OutError = TEXT("This video writer is already open; construct another writer instead.");
		return false;
	}

	Dimensions = FIntPoint(InDimensions.X & ~1, InDimensions.Y & ~1);
	if (Dimensions.X < 2 || Dimensions.Y < 2)
	{
		OutError = FString::Printf(TEXT("Cannot encode a %dx%d video; both dimensions must be at least 2 after rounding to even."), InDimensions.X, InDimensions.Y);
		return false;
	}

	if (!StartMediaFoundation(OutError))
	{
		return false;
	}

	FinalPath = InFilesystemPath;
	PartialPath = FinalPath + TEXT(".partial");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FinalPath), true);
	// Another recording's, possibly live in another editor instance, which must not be replaced.
	if (IFileManager::Get().FileExists(*PartialPath))
	{
		OutError = FString::Printf(TEXT("Could not start the video: %s already exists."), *PartialPath);
		return false;
	}

	const bool bAllowHardwareEncoder = CVarAllowHardwareEncoder.GetValueOnAnyThread();
	UE_LOGF(LogMediaToolsetVideo, Verbose, "Opening a %dx%d H.264 writer; hardware transforms %ls.",
		Dimensions.X, Dimensions.Y, bAllowHardwareEncoder ? TEXT("allowed") : TEXT("disallowed"));

	// A filesystem path, not a URL, as in the reader: '#' and '%' are ordinary filename characters.
	HRESULT Hr = ::MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_FAIL_IF_EXIST, MF_FILEFLAGS_NONE, *PartialPath, &ByteStream);
	bCreatedPartial = SUCCEEDED(Hr);

	TComPtr<IMFAttributes> Attributes;
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFCreateAttributes(&Attributes, 2);
	}
	// With a byte stream and no URL the sink writer has no extension to infer a container from,
	// and the .partial extension would defeat that inference anyway, so name the container.
	if (SUCCEEDED(Hr))
	{
		Hr = Attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = Attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, bAllowHardwareEncoder ? 1 : 0);
	}
	// Throttling is deliberately left enabled so encoder backpressure reaches the budgeted queue.
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFCreateSinkWriterFromURL(nullptr, ByteStream, Attributes, &SinkWriter);
	}

	// The encoder rejects a type whose rate is far below 1 fps, a zero numerator included, while per-frame
	// timestamps carry the real spacing whatever the nominal rate says.
	constexpr double MinEncoderFrameRate = 1.0;
	const double Rate = InFrameRate > 0.0 ? FMath::Max(InFrameRate, MinEncoderFrameRate) : 30.0;
	const UINT32 RateNumerator = static_cast<UINT32>(FMath::RoundToInt32(Rate * 1000.0));

	TComPtr<IMFMediaType> OutType;
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFCreateMediaType(&OutType);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = OutType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = OutType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = OutType->SetUINT32(MF_MT_AVG_BITRATE, ComputeBitrate(Dimensions, Rate));
	}
	if (SUCCEEDED(Hr))
	{
		Hr = OutType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeSize(OutType, MF_MT_FRAME_SIZE, Dimensions.X, Dimensions.Y);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeRatio(OutType, MF_MT_FRAME_RATE, RateNumerator, 1000);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeRatio(OutType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = SinkWriter->AddStream(OutType, &StreamIndex);
	}

	// FColor memory order is B,G,R,A, which is MFVideoFormat_ARGB32. A positive default stride makes
	// the rows top-down; Media Foundation assumes bottom-up RGB otherwise.
	TComPtr<IMFMediaType> InType;
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFCreateMediaType(&InType);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = InType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = InType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_ARGB32);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = InType->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(Dimensions.X * 4));
	}
	if (SUCCEEDED(Hr))
	{
		Hr = InType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeSize(InType, MF_MT_FRAME_SIZE, Dimensions.X, Dimensions.Y);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeRatio(InType, MF_MT_FRAME_RATE, RateNumerator, 1000);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFSetAttributeRatio(InType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = SinkWriter->SetInputMediaType(StreamIndex, InType, nullptr);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = DisableFrameRateConversion(*SinkWriter, StreamIndex);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = SinkWriter->BeginWriting();
	}

	if (FAILED(Hr))
	{
		OutError = FString::Printf(TEXT("Could not start a %dx%d H.264 encoder (%s)."), Dimensions.X, Dimensions.Y, *DescribeWriterHResult(Hr));
		CloseOutput();
		if (bCreatedPartial)
		{
			IFileManager::Get().Delete(*PartialPath, false, true, true);
			bCreatedPartial = false;
		}
		return false;
	}
	FrameDurationTicks = FMath::Max<int64>(1, FMath::RoundToInt64(WriterTicksPerSecond / Rate));
	return true;
}

bool FWindowsVideoFileWriter::WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError)
{
	if (!SinkWriter)
	{
		OutError = TEXT("The video writer is not open.");
		return false;
	}
	const int64 PixelCount = static_cast<int64>(Dimensions.X) * Dimensions.Y;
	if (Pixels.Num() != PixelCount)
	{
		OutError = FString::Printf(TEXT("A frame of %d pixels does not match the %dx%d video."), Pixels.Num(), Dimensions.X, Dimensions.Y);
		return false;
	}
	const DWORD ByteCount = static_cast<DWORD>(PixelCount * sizeof(FColor));

	TComPtr<IMFMediaBuffer> Buffer;
	HRESULT Hr = ::MFCreateMemoryBuffer(ByteCount, &Buffer);
	if (SUCCEEDED(Hr))
	{
		BYTE* Destination = nullptr;
		Hr = Buffer->Lock(&Destination, nullptr, nullptr);
		if (SUCCEEDED(Hr))
		{
			FMemory::Memcpy(Destination, Pixels.GetData(), ByteCount);
			Hr = Buffer->Unlock();
		}
	}
	if (SUCCEEDED(Hr))
	{
		Hr = Buffer->SetCurrentLength(ByteCount);
	}

	TComPtr<IMFSample> Sample;
	if (SUCCEEDED(Hr))
	{
		Hr = ::MFCreateSample(&Sample);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = Sample->AddBuffer(Buffer);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = Sample->SetSampleTime(FMath::RoundToInt64(TimeSeconds * WriterTicksPerSecond));
	}
	if (SUCCEEDED(Hr))
	{
		Hr = Sample->SetSampleDuration(FrameDurationTicks);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = SinkWriter->WriteSample(StreamIndex, Sample);
	}

	if (FAILED(Hr))
	{
		OutError = FString::Printf(TEXT("Could not encode the frame at %.3f seconds (%s)."), TimeSeconds, *DescribeWriterHResult(Hr));
		return false;
	}
	return true;
}

bool FWindowsVideoFileWriter::Finalize(FString& OutError)
{
	if (!SinkWriter)
	{
		OutError = TEXT("The video writer is not open.");
		return false;
	}

	const HRESULT Hr = SinkWriter->Finalize();
	CloseOutput();
	if (FAILED(Hr))
	{
		OutError = FString::Printf(TEXT("Could not finish writing the video (%s)."), *DescribeWriterHResult(Hr));
		IFileManager::Get().Delete(*PartialPath, false, true, true);
		return false;
	}

	// Never replaced: a file already at FinalPath is another recording's.
	if (IFileManager::Get().FileExists(*FinalPath))
	{
		OutError = FString::Printf(TEXT("Could not save the finished video: %s already exists."), *FinalPath);
		IFileManager::Get().Delete(*PartialPath, false, true, true);
		return false;
	}
	if (!IFileManager::Get().Move(*FinalPath, *PartialPath, false))
	{
		OutError = FString::Printf(TEXT("Could not move the finished video to %s."), *FinalPath);
		IFileManager::Get().Delete(*PartialPath, false, true, true);
		return false;
	}

	bFinalized = true;
	return true;
}

TUniquePtr<IVideoFileWriter> CreateMediaFoundationVideoFileWriter()
{
	return MakeUnique<FWindowsVideoFileWriter>();
}

} // namespace UE::MediaToolsetVideo

#endif // MEDIATOOLSET_WITH_MEDIA_FOUNDATION
