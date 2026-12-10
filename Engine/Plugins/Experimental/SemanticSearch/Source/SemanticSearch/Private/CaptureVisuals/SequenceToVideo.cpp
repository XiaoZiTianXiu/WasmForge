// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisuals/SequenceToVideo.h"

#include "CaptureVisuals/CaptureVisuals.h"
#include "HAL/FileManager.h"
#include "HAL/ConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <Mfreadwrite.h>
#include <mferror.h>
#include <Codecapi.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

// Link Media Foundation libs.
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#endif

namespace
{

// Lexicographic-on-numeric-suffix sort: image_2.png < image_10.png.
TArray<FString> CollectNumberedPNGs(const FString& InDir)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(InDir / TEXT("image_*.png")), true, false);
	Files.Sort([](const FString& A, const FString& B)
	{
		auto ExtractIndex = [](const FString& Name) -> int32
		{
			int32 Start = INDEX_NONE, End = INDEX_NONE;
			Name.FindChar(TEXT('_'), Start);
			Name.FindLastChar(TEXT('.'), End);
			if (Start == INDEX_NONE || End == INDEX_NONE || End <= Start + 1) return MAX_int32;
			return FCString::Atoi(*Name.Mid(Start + 1, End - Start - 1));
		};
		return ExtractIndex(A) < ExtractIndex(B);
	});
	return Files;
}

struct FFrameBuffer
{
	int32 Width  = 0;
	int32 Height = 0;
	TArray<uint8> BGRA; // 4 bytes/pixel, top-left origin
};

bool DecodePNGToBGRA(TArrayView<const uint8> Encoded, FFrameBuffer& OutBuffer, const TCHAR* DebugLabel)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Encoded.GetData(), Encoded.Num()))
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: failed to decode PNG (%s)"), DebugLabel);
		return false;
	}

	TArray<uint8> Raw;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: GetRaw BGRA failed (%s)"), DebugLabel);
		return false;
	}

	OutBuffer.Width  = Wrapper->GetWidth();
	OutBuffer.Height = Wrapper->GetHeight();
	OutBuffer.BGRA   = MoveTemp(Raw);
	return true;
}

bool LoadPNGToBGRA(const FString& Path, FFrameBuffer& OutBuffer)
{
	TArray<uint8> Encoded;
	if (!FFileHelper::LoadFileToArray(Encoded, *Path))
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: failed to read %s"), *Path);
		return false;
	}
	return DecodePNGToBGRA(Encoded, OutBuffer, *Path);
}

#if PLATFORM_WINDOWS

// Minimal WMF Sink Writer wrapper: BGRA8 in (RGB32 in MF terms) -> H.264 MP4 out.
class FMP4Writer
{
public:
	bool Initialize(const FString& OutPath, int32 InWidth, int32 InHeight, int32 InFPS)
	{
		// Clamp FPS to a safe positive value before any cast or use as a
		// divisor. The public SEMANTICSEARCH_API entry points
		// (EncodeImageSequenceToMP4, EncodeCaptureResultsToMP4) accept
		// raw int32 and don't validate — zero would crash on the
		// FrameDurationHNS division below, and a negative value would
		// wrap to a huge uint32 and corrupt the MF frame-rate attribute.
		constexpr int32 DefaultFPS = 30;
		if (InFPS <= 0)
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("FMP4Writer::Initialize: invalid FPS %d, clamping to %d."),
				InFPS, DefaultFPS);
			InFPS = DefaultFPS;
		}

		// Reject non-positive or oversized dimensions before casting to uint32.
		// A negative int32 silently becomes a huge uint32, after which
		// FrameStride = Width*4 and FrameBytes = FrameStride*Height can
		// overflow and either ask MFCreateMemoryBuffer for a nonsense
		// allocation or cause every frame to silently fail the byte-size
		// check in WriteFrame.
		constexpr int32 MaxDim = 16384; // generous upper bound; well past 8K
		if (InWidth <= 0 || InHeight <= 0 || InWidth > MaxDim || InHeight > MaxDim)
		{
			UE_LOG(LogSemanticSearchCapture, Error,
				TEXT("FMP4Writer::Initialize: invalid dimensions %dx%d (must be 1..%d)."),
				InWidth, InHeight, MaxDim);
			return false;
		}

		Width  = (uint32)InWidth;
		Height = (uint32)InHeight;
		FPS    = (uint32)InFPS;

		HRESULT HR = MFStartup(MF_VERSION);
		if (FAILED(HR)) { LogHR(TEXT("MFStartup"), HR); return false; }
		bMFStarted = true;

		// Sink writer.
		HR = MFCreateSinkWriterFromURL((LPCWSTR)*OutPath, nullptr, nullptr, &SinkWriter);
		if (FAILED(HR)) { LogHR(TEXT("MFCreateSinkWriterFromURL"), HR); return false; }

		// Output type: H.264.
		IMFMediaType* OutType = nullptr;
		HR = MFCreateMediaType(&OutType);
		if (FAILED(HR)) { LogHR(TEXT("MFCreateMediaType(out)"), HR); return false; }
		OutType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		OutType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		OutType->SetUINT32(MF_MT_AVG_BITRATE, 8 * 1024 * 1024); // 8 Mbps
		OutType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		MFSetAttributeSize(OutType, MF_MT_FRAME_SIZE, Width, Height);
		MFSetAttributeRatio(OutType, MF_MT_FRAME_RATE, FPS, 1);
		MFSetAttributeRatio(OutType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

		HR = SinkWriter->AddStream(OutType, &StreamIndex);
		OutType->Release();
		if (FAILED(HR)) { LogHR(TEXT("AddStream"), HR); return false; }

		// Input type: 32-bit RGB (BGRA in memory).
		IMFMediaType* InType = nullptr;
		HR = MFCreateMediaType(&InType);
		if (FAILED(HR)) { LogHR(TEXT("MFCreateMediaType(in)"), HR); return false; }
		InType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		InType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
		InType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		MFSetAttributeSize(InType, MF_MT_FRAME_SIZE, Width, Height);
		MFSetAttributeRatio(InType, MF_MT_FRAME_RATE, FPS, 1);
		MFSetAttributeRatio(InType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

		HR = SinkWriter->SetInputMediaType(StreamIndex, InType, nullptr);
		InType->Release();
		if (FAILED(HR)) { LogHR(TEXT("SetInputMediaType"), HR); return false; }

		HR = SinkWriter->BeginWriting();
		if (FAILED(HR)) { LogHR(TEXT("BeginWriting"), HR); return false; }

		FrameStride = Width * 4; // BGRA
		FrameBytes  = FrameStride * Height;
		FrameDurationHNS = 10'000'000LL / FPS; // 100-ns units
		return true;
	}

	bool WriteFrame(const TArray<uint8>& BGRA)
	{
		if (!SinkWriter) return false;
		if ((uint32)BGRA.Num() != FrameBytes)
		{
			UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: frame byte size mismatch (got %d, expected %u)"), BGRA.Num(), FrameBytes);
			return false;
		}

		IMFMediaBuffer* Buffer = nullptr;
		HRESULT HR = MFCreateMemoryBuffer(FrameBytes, &Buffer);
		if (FAILED(HR)) { LogHR(TEXT("MFCreateMemoryBuffer"), HR); return false; }

		BYTE* Dst = nullptr;
		HR = Buffer->Lock(&Dst, nullptr, nullptr);
		if (FAILED(HR)) { Buffer->Release(); LogHR(TEXT("Buffer->Lock"), HR); return false; }

		// MFVideoFormat_RGB32 is bottom-up; flip rows when copying.
		for (uint32 Row = 0; Row < Height; ++Row)
		{
			const uint8* SrcRow = BGRA.GetData() + (Height - 1 - Row) * FrameStride;
			FMemory::Memcpy(Dst + Row * FrameStride, SrcRow, FrameStride);
		}

		Buffer->Unlock();
		Buffer->SetCurrentLength(FrameBytes);

		IMFSample* Sample = nullptr;
		HR = MFCreateSample(&Sample);
		if (FAILED(HR)) { Buffer->Release(); LogHR(TEXT("MFCreateSample"), HR); return false; }

		// All three of these can fail per the WMF contract; a failed AddBuffer
		// would otherwise produce an empty sample that WriteSample either
		// rejects or silently encodes as a corrupt frame.
		HR = Sample->AddBuffer(Buffer);
		if (FAILED(HR)) { Sample->Release(); Buffer->Release(); LogHR(TEXT("Sample->AddBuffer"), HR); return false; }
		HR = Sample->SetSampleTime(FrameIndex * FrameDurationHNS);
		if (FAILED(HR)) { Sample->Release(); Buffer->Release(); LogHR(TEXT("Sample->SetSampleTime"), HR); return false; }
		HR = Sample->SetSampleDuration(FrameDurationHNS);
		if (FAILED(HR)) { Sample->Release(); Buffer->Release(); LogHR(TEXT("Sample->SetSampleDuration"), HR); return false; }

		HR = SinkWriter->WriteSample(StreamIndex, Sample);
		Sample->Release();
		Buffer->Release();
		if (FAILED(HR)) { LogHR(TEXT("WriteSample"), HR); return false; }

		++FrameIndex;
		return true;
	}

	bool Finalize()
	{
		bool bOK = true;
		if (SinkWriter)
		{
			HRESULT HR = SinkWriter->Finalize();
			if (FAILED(HR)) { LogHR(TEXT("SinkWriter->Finalize"), HR); bOK = false; }
			SinkWriter->Release();
			SinkWriter = nullptr;
		}
		if (bMFStarted)
		{
			MFShutdown();
			bMFStarted = false;
		}
		return bOK;
	}

	~FMP4Writer() { Finalize(); }

private:
	static void LogHR(const TCHAR* Label, HRESULT HR)
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: %s failed (HRESULT 0x%08X)"), Label, (uint32)HR);
	}

	IMFSinkWriter* SinkWriter = nullptr;
	uint32 Width = 0, Height = 0, FPS = 30;
	DWORD  StreamIndex = 0;
	uint32 FrameStride = 0, FrameBytes = 0;
	int64  FrameDurationHNS = 0;
	int64  FrameIndex = 0;
	bool   bMFStarted = false;
};

#endif // PLATFORM_WINDOWS

} // namespace

bool EncodeImageSequenceToMP4(const FString& InDir, const FString& OutPath, int32 FPS)
{
#if !PLATFORM_WINDOWS
	UE_LOG(LogSemanticSearchCapture, Error, TEXT("SequenceToVideo: only implemented on Windows"));
	return false;
#else
	const TArray<FString> Files = CollectNumberedPNGs(InDir);
	if (Files.IsEmpty())
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: no image_*.png found in %s"), *InDir);
		return false;
	}

	FFrameBuffer First;
	if (!LoadPNGToBGRA(InDir / Files[0], First))
	{
		return false;
	}

	FMP4Writer Writer;
	if (!Writer.Initialize(OutPath, First.Width, First.Height, FPS))
	{
		return false;
	}

	if (!Writer.WriteFrame(First.BGRA))
	{
		Writer.Finalize();
		return false;
	}

	for (int32 i = 1; i < Files.Num(); ++i)
	{
		FFrameBuffer Frame;
		if (!LoadPNGToBGRA(InDir / Files[i], Frame))
		{
			Writer.Finalize();
			return false;
		}
		if (Frame.Width != First.Width || Frame.Height != First.Height)
		{
			UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: frame %d size %dx%d differs from first %dx%d"),
				i, Frame.Width, Frame.Height, First.Width, First.Height);
			Writer.Finalize();
			return false;
		}
		if (!Writer.WriteFrame(Frame.BGRA))
		{
			Writer.Finalize();
			return false;
		}
	}

	const bool bOK = Writer.Finalize();
	if (bOK)
	{
		UE_LOG(LogSemanticSearchCapture, Display, TEXT("SequenceToVideo: wrote %d frames at %d fps -> %s"),
			Files.Num(), FPS, *OutPath);
	}
	return bOK;
#endif
}

bool EncodeCaptureResultsToMP4(TConstArrayView<FCaptureResult> Results, const FString& OutPath, int32 FPS)
{
#if !PLATFORM_WINDOWS
	UE_LOG(LogSemanticSearchCapture, Error, TEXT("SequenceToVideo: only implemented on Windows"));
	return false;
#else
	if (Results.IsEmpty())
	{
		UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: empty results, nothing to encode"));
		return false;
	}

	FFrameBuffer First;
	if (!DecodePNGToBGRA(Results[0].Media.Data, First, TEXT("frame 0")))
	{
		return false;
	}

	FMP4Writer Writer;
	if (!Writer.Initialize(OutPath, First.Width, First.Height, FPS))
	{
		return false;
	}

	if (!Writer.WriteFrame(First.BGRA))
	{
		Writer.Finalize();
		return false;
	}

	for (int32 i = 1; i < Results.Num(); ++i)
	{
		FFrameBuffer Frame;
		const FString Label = FString::Printf(TEXT("frame %d"), i);
		if (!DecodePNGToBGRA(Results[i].Media.Data, Frame, *Label))
		{
			Writer.Finalize();
			return false;
		}
		if (Frame.Width != First.Width || Frame.Height != First.Height)
		{
			UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: frame %d size %dx%d differs from first %dx%d"),
				i, Frame.Width, Frame.Height, First.Width, First.Height);
			Writer.Finalize();
			return false;
		}
		if (!Writer.WriteFrame(Frame.BGRA))
		{
			Writer.Finalize();
			return false;
		}
	}

	const bool bOK = Writer.Finalize();
	if (bOK)
	{
		UE_LOG(LogSemanticSearchCapture, Display, TEXT("SequenceToVideo: encoded %d frames at %d fps -> %s"),
			Results.Num(), FPS, *OutPath);
	}
	return bOK;
#endif
}

// ---------------------------------------------------------------------------
// SemanticSearch.CaptureVisuals.SequenceToVideo <inDir> [outPath] [fps]
// ---------------------------------------------------------------------------

static FAutoConsoleCommand GSequenceToVideoCmd(
	TEXT("SemanticSearch.CaptureVisuals.SequenceToVideo"),
	TEXT("Encode a numbered PNG sequence (image_*.png) in <inDir> to an H.264 MP4.\n"
	     "Args: <inDir> [outPath] [fps]\n"
	     "outPath defaults to <inDir>/sequence.mp4, fps defaults to 30."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.IsEmpty())
			{
				UE_LOG(LogSemanticSearchCapture, Warning, TEXT("SequenceToVideo: missing <inDir> argument"));
				return;
			}
			const FString InDir   = Args[0];
			const FString OutPath = Args.IsValidIndex(1) ? Args[1] : (InDir / TEXT("sequence.mp4"));
			const int32   FPS     = Args.IsValidIndex(2) ? FMath::Max(1, FCString::Atoi(*Args[2])) : 30;

			UE_LOG(LogSemanticSearchCapture, Display, TEXT("SequenceToVideo: encoding %s -> %s @ %d fps"), *InDir, *OutPath, FPS);
			EncodeImageSequenceToMP4(InDir, OutPath, FPS);
		}));
