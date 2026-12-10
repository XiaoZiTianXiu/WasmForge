// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Encoder/TmvMediaImageEncoderOptions.h"
#include "HAL/FileManager.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Media/UnrealCanvasMediaJobs.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/Function.h"
#include "Tests/AutomationCommon.h"
#include "Transcoder/TmvMediaTranscodeList.h"

namespace UE::UnrealCanvasBridge::Tests::MediaJobs
{
	TSharedPtr<FJsonObject> ParseJson(const FString& InJson)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(InJson);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	FString MakeTempDir()
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasMediaJobs"), FGuid::NewGuid().ToString()));
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	/** JSON-safe path: forward slashes, as Unreal Canvas sends them. */
	FString JsonPath(const FString& InPath)
	{
		return InPath.Replace(TEXT("\\"), TEXT("/"));
	}

	/** Red rises 8 levels a frame and green moves 70 from one frame to the next, so a frame is
	 *  well past the tests' tolerances from its neighbours. */
	FColor FrameColor(int32 InFrame)
	{
		return FColor(static_cast<uint8>(40 + InFrame * 8), static_cast<uint8>(40 + (InFrame % 3) * 70), 90, 255);
	}

	/** A merge test's overlay colour, 30 levels apart from frame to frame. */
	FColor OverlayColor(int32 InFrame)
	{
		return FColor(static_cast<uint8>(220 - InFrame * 30), static_cast<uint8>(40 + InFrame * 30), 200, 255);
	}

	/** InCount frames, 64x48, coloured by InColor(frame, x). */
	bool WriteFrames(const FString& InDir, int32 InCount, TFunctionRef<FColor(int32, int32)> InColor)
	{
		IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		for (int32 Frame = 0; Frame < InCount; ++Frame)
		{
			FImage Image(64, 48, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArrayView64<FColor> Pixels = Image.AsBGRA8();
			for (int32 Index = 0; Index < 64 * 48; ++Index)
			{
				Pixels[Index] = InColor(Frame, Index % 64);
			}
			TArray64<uint8> Png;
			if (!ImageWrapper.CompressImage(Png, EImageFormat::PNG, Image, 0)
				|| !FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(InDir, FString::Printf(TEXT("frame_%06d.png"), Frame))))
			{
				return false;
			}
		}
		return true;
	}

	/** 24 frames, 64x48, with the left half white. */
	bool WriteFrames(const FString& InDir)
	{
		return WriteFrames(InDir, 24, [](int32 InFrame, int32 InX) { return InX < 32 ? FColor::White : FrameColor(InFrame); });
	}

	bool LoadPng(const FString& InPath, FImage& OutImage)
	{
		TArray64<uint8> Bytes;
		IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (!FFileHelper::LoadFileToArray(Bytes, *InPath) || !ImageWrapper.DecompressImage(Bytes.GetData(), Bytes.Num(), OutImage))
		{
			return false;
		}
		OutImage.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		return true;
	}

	bool IsNear(const FColor& InColor, const FColor& InExpected, int32 InTolerance)
	{
		return FMath::Abs(InColor.R - InExpected.R) <= InTolerance && FMath::Abs(InColor.G - InExpected.G) <= InTolerance
			&& FMath::Abs(InColor.B - InExpected.B) <= InTolerance;
	}

	/** Shared state of the merge test's latent steps. */
	struct FMergeEndToEnd
	{
		FString Dir;
		TArray<FString> JobIds;
		double Deadline = 0.0;
	};

	/** Starts the job InJson asks for, or adds an error. */
	bool StartJob(FAutomationTestBase& InTest, const FString& InJson, TArray<FString>& OutJobIds)
	{
		using namespace UE::UnrealCanvasBridge::Media;
		FMediaJobRequest Request;
		FString Error;
		const FString JobId = ParseMediaJobRequest(*ParseJson(InJson), Request, Error) ? FMediaJobs::Get().Start(Request, Error) : FString();
		if (JobId.IsEmpty())
		{
			InTest.AddError(Error);
			return false;
		}
		OutJobIds.Add(JobId);
		return true;
	}

	/** Polls the jobs: false while one runs, true once all are done or one failed (an error is added, the ids cleared). */
	bool AreJobsFinished(FAutomationTestBase& InTest, FMergeEndToEnd& InState, const TCHAR* InWhat)
	{
		using namespace UE::UnrealCanvasBridge::Media;
		for (const FString& JobId : InState.JobIds)
		{
			FMediaJobStatus Status;
			if (!FMediaJobs::Get().GetStatus(JobId, Status) || FPlatformTime::Seconds() > InState.Deadline)
			{
				InTest.AddError(FString::Printf(TEXT("A %s job was lost or timed out."), InWhat));
				InState.JobIds.Reset();
				return true;
			}
			if (Status.State == EMediaJobState::Running)
			{
				return false;
			}
			if (Status.State != EMediaJobState::Done)
			{
				InTest.AddError(FString::Printf(TEXT("A %s job ended %s: %s"), InWhat, LexToString(Status.State), *Status.Error));
				InState.JobIds.Reset();
				return true;
			}
		}
		return true;
	}

	/** Shared state of the end-to-end test's latent steps. */
	struct FEndToEnd
	{
		FString Dir;
		FString Mp4;
		FString Png;
		FString JobId;
		double Deadline = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaJobParseTest, "UnrealCanvas.Media.Jobs.ParseRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasMediaJobParseTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Media;
	using namespace UE::UnrealCanvasBridge::Tests::MediaJobs;

	const FString Dir = MakeTempDir();
	const FString Input = FPaths::Combine(Dir, TEXT("in.mp4"));
	FFileHelper::SaveStringToFile(TEXT("not really a video"), *Input);

	FMediaJobRequest Request;
	FString Error;
	const FString Full = FString::Printf(TEXT(
		"{\"input\":\"%s\",\"output\":\"%s/out.MP4\","
		"\"transform\":{\"crop\":{\"x\":10,\"y\":20,\"w\":300,\"h\":200},\"layerWidth\":600,\"layerHeight\":400,"
		"\"flipH\":true,\"rotateDeg\":90,\"canvasWidth\":400,\"canvasHeight\":600,\"offsetX\":-3.5,\"background\":\"transparent\"},"
		"\"trim\":{\"start\":1.5,\"duration\":2},\"frameRate\":29.97,\"audio\":false}"), *JsonPath(Input), *JsonPath(Dir));
	TestTrue(TEXT("full request parses"), ParseMediaJobRequest(*ParseJson(Full), Request, Error));
	TestEqual(TEXT("output kind"), Request.OutputKind, EMediaOutputKind::Video);
	TestEqual(TEXT("extension is lower case"), Request.OutputExtension, FString(TEXT("mp4")));
	TestTrue(TEXT("transform"), Request.Transform.IsSet());
	if (Request.Transform.IsSet())
	{
		const FTmvMediaTranscodeTransform& Transform = Request.Transform.GetValue();
		TestEqual(TEXT("crop origin"), Transform.CropOrigin, FIntPoint(10, 20));
		TestEqual(TEXT("crop size"), Transform.CropSize, FIntPoint(300, 200));
		TestEqual(TEXT("layer"), Transform.LayerSize, FIntPoint(600, 400));
		TestEqual(TEXT("canvas"), Transform.CanvasSize, FIntPoint(400, 600));
		TestTrue(TEXT("flip h"), Transform.bFlipHorizontal);
		TestEqual(TEXT("rotation"), Transform.RotationDegrees, 90.0);
		TestEqual(TEXT("offset"), Transform.Offset.X, -3.5);
		TestEqual(TEXT("transparent background"), Transform.BackgroundColor.A, 0.0f);
	}
	TestEqual(TEXT("trim start"), Request.TrimStartSeconds.Get(-1.0), 1.5);
	TestEqual(TEXT("trim duration"), Request.TrimDurationSeconds.Get(-1.0), 2.0);
	TestTrue(TEXT("29.97 is exact NTSC"), Request.OutputFrameRate.IsSet() && Request.OutputFrameRate.GetValue() == FFrameRate(30000, 1001));
	TestFalse(TEXT("audio off"), Request.bAudio);

	auto Fails = [&Error](const FString& InJson)
	{
		FMediaJobRequest Ignored;
		Error.Reset();
		return !ParseMediaJobRequest(*ParseJson(InJson), Ignored, Error) && !Error.IsEmpty();
	};
	TestTrue(TEXT("no input"), Fails(FString::Printf(TEXT("{\"output\":\"%s/o.mp4\"}"), *JsonPath(Dir))));
	TestTrue(TEXT("missing input file"), Fails(FString::Printf(TEXT("{\"input\":\"%s/missing.mp4\",\"output\":\"%s/o.mp4\"}"), *JsonPath(Dir), *JsonPath(Dir))));
	TestTrue(TEXT("unsupported output"), Fails(FString::Printf(TEXT("{\"input\":\"%s\",\"output\":\"%s/o.webm\"}"), *JsonPath(Input), *JsonPath(Dir))));
	TestTrue(TEXT("unknown background"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"output\":\"%s/o.mp4\",\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":2,\"h\":2},\"layerWidth\":2,\"layerHeight\":2,\"canvasWidth\":2,\"canvasHeight\":2,\"background\":\"red\"}}"),
		*JsonPath(Input), *JsonPath(Dir))));
	TestTrue(TEXT("sequence with a trim"), Fails(FString::Printf(TEXT(
		"{\"sequence\":{\"pattern\":\"%s/f_%%04d.png\",\"frameRate\":24},\"output\":\"%s/o.mp4\",\"trim\":{\"start\":1}}"), *JsonPath(Dir), *JsonPath(Dir))));
	TestTrue(TEXT("sequence to an image"), Fails(FString::Printf(TEXT(
		"{\"sequence\":{\"pattern\":\"%s/f_%%04d.png\",\"frameRate\":24},\"output\":\"%s/o.png\"}"), *JsonPath(Dir), *JsonPath(Dir))));
	TestTrue(TEXT("output sequence without a frame token"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"outputSequence\":{\"dir\":\"%s/f\",\"pattern\":\"frame.png\"}}"), *JsonPath(Input), *JsonPath(Dir))));
	TestTrue(TEXT("output sequence without a name"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"outputSequence\":{\"dir\":\"%s/f\",\"pattern\":\"%%06d.png\"}}"), *JsonPath(Input), *JsonPath(Dir))));
	TestTrue(TEXT("crop past any frame"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"output\":\"%s/o.mp4\",\"transform\":{\"crop\":{\"x\":2147483648,\"y\":0,\"w\":2,\"h\":2},\"layerWidth\":2,\"layerHeight\":2,\"canvasWidth\":2,\"canvasHeight\":2}}"),
		*JsonPath(Input), *JsonPath(Dir))));
	TestTrue(TEXT("negative layer"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"output\":\"%s/o.mp4\",\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":2,\"h\":2},\"layerWidth\":-2,\"layerHeight\":2,\"canvasWidth\":2,\"canvasHeight\":2}}"),
		*JsonPath(Input), *JsonPath(Dir))));

	// The background cropped to a 200x100 canvas, and the overlay placed on it.
	const FString Overlay = FPaths::Combine(Dir, TEXT("logo.png"));
	FFileHelper::SaveStringToFile(TEXT("not really an image"), *Overlay);
	auto Merge = [&Input, &Dir, &Overlay](const FString& InOverlayFields, int32 InOverlayCanvasWidth)
	{
		return FString::Printf(TEXT(
			"{\"input\":\"%s\",\"output\":\"%s/o.mp4\","
			"\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":200,\"h\":100},\"layerWidth\":200,\"layerHeight\":100,\"canvasWidth\":200,\"canvasHeight\":100},"
			"\"overlay\":{\"input\":\"%s\",%s\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":50,\"h\":50},\"layerWidth\":50,\"layerHeight\":50,"
			"\"canvasWidth\":%d,\"canvasHeight\":100,\"offsetX\":20,\"background\":\"transparent\"}}}"),
			*JsonPath(Input), *JsonPath(Dir), *JsonPath(Overlay), *InOverlayFields, InOverlayCanvasWidth);
	};
	FMediaJobRequest MergeRequest;
	TestTrue(TEXT("merge parses"), ParseMediaJobRequest(*ParseJson(Merge(TEXT("\"mode\":\"screen\",\"opacity\":0.25,\"end\":\"loop\","), 200)), MergeRequest, Error));
	if (TestTrue(TEXT("overlay"), MergeRequest.Overlay.IsSet()))
	{
		const FTmvMediaTranscodeOverlay& Parsed = MergeRequest.Overlay.GetValue();
		TestEqual(TEXT("overlay file"), Parsed.FilePath.FilePath, JsonPath(Overlay));
		TestEqual(TEXT("overlay mode"), Parsed.BlendMode, ETmvMediaTranscodeBlendMode::Screen);
		TestEqual(TEXT("overlay opacity"), Parsed.Opacity, 0.25f);
		TestEqual(TEXT("overlay end"), Parsed.End, ETmvMediaTranscodeOverlayEnd::Loop);
		TestEqual(TEXT("overlay layer"), Parsed.Transform.LayerSize, FIntPoint(50, 50));
		TestEqual(TEXT("overlay offset"), Parsed.Transform.Offset.X, 20.0);
	}
	FMediaJobRequest Defaults;
	TestTrue(TEXT("merge defaults parse"), ParseMediaJobRequest(*ParseJson(Merge(FString(), 200)), Defaults, Error));
	TestTrue(TEXT("overlay defaults: over, opaque, hold"), Defaults.Overlay.IsSet() && Defaults.Overlay->BlendMode == ETmvMediaTranscodeBlendMode::Over
		&& Defaults.Overlay->Opacity == 1.0f && Defaults.Overlay->End == ETmvMediaTranscodeOverlayEnd::Hold);
	TestTrue(TEXT("overlay canvas is not the transform's"), Fails(Merge(FString(), 100)));
	TestTrue(TEXT("unknown overlay mode"), Fails(Merge(TEXT("\"mode\":\"overlay\","), 200)));
	TestTrue(TEXT("overlay opacity past 1"), Fails(Merge(TEXT("\"opacity\":1.5,"), 200)));
	TestTrue(TEXT("unknown overlay end"), Fails(Merge(TEXT("\"end\":\"freeze\","), 200)));
	TestTrue(TEXT("overlay without a transform"), Fails(FString::Printf(TEXT(
		"{\"input\":\"%s\",\"output\":\"%s/o.mp4\",\"overlay\":{\"input\":\"%s\",\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":2,\"h\":2},"
		"\"layerWidth\":2,\"layerHeight\":2,\"canvasWidth\":2,\"canvasHeight\":2}}}"), *JsonPath(Input), *JsonPath(Dir), *JsonPath(Overlay))));
	TestTrue(TEXT("missing overlay file"), Fails(Merge(FString(), 200).Replace(TEXT("logo.png"), TEXT("missing.png"))));

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaJobBuildItemTest, "UnrealCanvas.Media.Jobs.BuildItem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasMediaJobBuildItemTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Media;

	FMediaJobRequest Request;
	Request.InputPath = TEXT("C:/in.mp4");
	Request.OutputPath = TEXT("C:/out/clip.mp4");
	Request.OutputKind = EMediaOutputKind::Video;
	Request.OutputExtension = TEXT("mp4");
	FTmvMediaTranscodeListItem Item;
	FString Error;
	TestTrue(TEXT("mp4 builds"), BuildTranscodeItem(Request, TEXT("C:/staging"), Item, Error));
	TestEqual(TEXT("mp4 is a container"), Item.Settings.OutputFormat, ETmvMediaTranscodeOutputFormat::Container);
	TestEqual(TEXT("mp4 muxer"), Item.Settings.Muxer.Name, FName(TEXT("Mp4")));
	TestEqual(TEXT("mp4 encoder"), Item.EncoderOptions.Get().GetEncoderName(), FName(TEXT("Bgra8")));
	TestEqual(TEXT("written to staging"), Item.Settings.OutputPath.Path, FString(TEXT("C:/staging")));
	TestTrue(TEXT("mp4 carries audio"), Item.Settings.bIncludeAudio);
	TestTrue(TEXT("video read with a player"), Item.Settings.bUseMediaPlayer);
	TestFalse(TEXT("no mips for mp4"), Item.Settings.bEnableMipMapping);
	TestFalse(TEXT("no overlay unless asked"), Item.Settings.bEnableOverlay);

	// The job is validated as it is built, and that checks the overlay file is there.
	const FString OverlayDir = UE::UnrealCanvasBridge::Tests::MediaJobs::MakeTempDir();
	FTmvMediaTranscodeOverlay Overlay;
	Overlay.FilePath.FilePath = FPaths::Combine(OverlayDir, TEXT("logo.png"));
	FFileHelper::SaveStringToFile(TEXT("only has to exist"), *Overlay.FilePath.FilePath);
	Overlay.BlendMode = ETmvMediaTranscodeBlendMode::Multiply;
	Request.Transform = FTmvMediaTranscodeTransform();
	Request.Overlay = Overlay;
	TestTrue(TEXT("merge builds"), BuildTranscodeItem(Request, TEXT("C:/staging"), Item, Error));
	TestTrue(TEXT("merge draws the overlay"), Item.Settings.bEnableOverlay && Item.Settings.bEnableTransform
		&& Item.Settings.Overlay.FilePath.FilePath == Overlay.FilePath.FilePath && Item.Settings.Overlay.BlendMode == ETmvMediaTranscodeBlendMode::Multiply);
	Request.Transform.Reset();
	Request.Overlay.Reset();
	IFileManager::Get().DeleteDirectory(*OverlayDir, false, true);

	Request.OutputPath = TEXT("C:/out/frame.jpeg");
	Request.OutputKind = EMediaOutputKind::Image;
	Request.OutputExtension = TEXT("jpeg");
	Request.TrimStartSeconds = 2.0;
	TestTrue(TEXT("image builds"), BuildTranscodeItem(Request, TEXT("C:/staging"), Item, Error));
	TestEqual(TEXT("image is a file sequence"), Item.Settings.OutputFormat, ETmvMediaTranscodeOutputFormat::FileSequence);
	TestTrue(TEXT("image encoder"), Item.EncoderOptions.GetPtr<FTmvMediaImageEncoderOptions>() != nullptr
		&& Item.EncoderOptions.Get<FTmvMediaImageEncoderOptions>().Format == ETmvMediaImageEncoderFormat::Jpeg);
	TestTrue(TEXT("one frame at the trim start"), Item.Settings.bEnableTrim && Item.Settings.TrimStartSeconds == 2.0 && Item.Settings.TrimDurationSeconds > 0.0 && Item.Settings.TrimDurationSeconds < 0.01);
	TestFalse(TEXT("a still carries no audio"), Item.Settings.bIncludeAudio);

	Request.OutputPath = TEXT("C:/frames");
	Request.OutputPattern = TEXT("frame_%06d.png");
	Request.OutputKind = EMediaOutputKind::ImageSequence;
	Request.OutputExtension = TEXT("png");
	Request.TrimStartSeconds.Reset();
	TestTrue(TEXT("sequence builds"), BuildTranscodeItem(Request, TEXT("C:/staging"), Item, Error));
	TestEqual(TEXT("frames go to the directory"), Item.Settings.OutputPath.Path, FString(TEXT("C:/frames")));
	TestEqual(TEXT("frame prefix"), Item.Settings.OutputBaseName, FString(TEXT("frame_")));
	TestEqual(TEXT("frame padding"), Item.Settings.ZeroPadFrameNumbers, 6);
	TestFalse(TEXT("a sequence reads every frame"), Item.Settings.bEnableTrim);

	Request = FMediaJobRequest();
	Request.InputPath = TEXT("C:/frames/frame_%06d.png");
	Request.bInputIsSequence = true;
	Request.SequenceFrameRate = FFrameRate(30, 1);
	Request.OutputPath = TEXT("C:/out/seq.mp4");
	Request.OutputExtension = TEXT("mp4");
	TestTrue(TEXT("sequence input builds"), BuildTranscodeItem(Request, TEXT("C:/staging"), Item, Error));
	TestFalse(TEXT("sequence read from files"), Item.Settings.bUseMediaPlayer);
	TestEqual(TEXT("sequence rate"), Item.Settings.FrameRate, FFrameRate(30, 1));
	TestTrue(TEXT("sequence rate is the output's"), Item.Settings.GetFrameRateOverride() == TOptional<FFrameRate>(FFrameRate(30, 1)));

	TestEqual(TEXT("23.976"), MakeFrameRate(23.976), FFrameRate(24000, 1001));
	TestEqual(TEXT("25"), MakeFrameRate(25.0), FFrameRate(25, 1));
	TestEqual(TEXT("12.5"), MakeFrameRate(12.5), FFrameRate(12500, 1000));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaJobEndToEndTest, "UnrealCanvas.Media.Jobs.EncodeThenExtractTransformedFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasMediaJobEndToEndTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Media;
	using namespace UE::UnrealCanvasBridge::Tests::MediaJobs;

	TSharedRef<FEndToEnd> State = MakeShared<FEndToEnd>();
	State->Dir = MakeTempDir();
	const FString Frames = FPaths::Combine(State->Dir, TEXT("frames"));
	IFileManager::Get().MakeDirectory(*Frames, true);
	if (!TestTrue(TEXT("frames written"), WriteFrames(Frames)))
	{
		return false;
	}
	State->Mp4 = FPaths::Combine(State->Dir, TEXT("out"), TEXT("seq.mp4"));
	State->Png = FPaths::Combine(State->Dir, TEXT("out"), TEXT("frame.png"));

	FMediaJobRequest Encode;
	FString Error;
	const FString EncodeJson = FString::Printf(TEXT("{\"sequence\":{\"pattern\":\"%s/frame_%%06d.png\",\"frameRate\":24},\"output\":\"%s\"}"), *JsonPath(Frames), *JsonPath(State->Mp4));
	if (!TestTrue(TEXT("encode request parses"), ParseMediaJobRequest(*ParseJson(EncodeJson), Encode, Error)))
	{
		AddError(Error);
		return false;
	}
	State->JobId = FMediaJobs::Get().Start(Encode, Error);
	if (!TestFalse(TEXT("encode job starts"), State->JobId.IsEmpty()))
	{
		AddError(Error);
		return false;
	}
	State->Deadline = FPlatformTime::Seconds() + 120.0;

	// Wait for the encode, then extract frame 12 (0.5 s), flipped, through a second job.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]() -> bool
	{
		FMediaJobStatus Status;
		if (!FMediaJobs::Get().GetStatus(State->JobId, Status) || FPlatformTime::Seconds() > State->Deadline)
		{
			AddError(TEXT("The encode job was lost or timed out."));
			return true;
		}
		if (Status.State == EMediaJobState::Running)
		{
			return false;
		}
		if (!TestEqual(TEXT("encode done"), FString(LexToString(Status.State)), FString(TEXT("done"))) || !FPaths::FileExists(State->Mp4))
		{
			AddError(Status.Error);
			State->JobId.Reset();
			return true;
		}

		FMediaJobRequest Extract;
		FString Error;
		const FString ExtractJson = FString::Printf(TEXT(
			"{\"input\":\"%s\",\"output\":\"%s\",\"trim\":{\"start\":0.5},"
			"\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":64,\"h\":48},\"layerWidth\":64,\"layerHeight\":48,\"flipH\":true,\"canvasWidth\":64,\"canvasHeight\":48,\"background\":\"black\"}}"),
			*JsonPath(State->Mp4), *JsonPath(State->Png));
		if (!ParseMediaJobRequest(*ParseJson(ExtractJson), Extract, Error))
		{
			AddError(Error);
			State->JobId.Reset();
			return true;
		}
		State->JobId = FMediaJobs::Get().Start(Extract, Error);
		if (State->JobId.IsEmpty())
		{
			AddError(Error);
		}
		State->Deadline = FPlatformTime::Seconds() + 120.0;
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]() -> bool
	{
		if (State->JobId.IsEmpty())
		{
			return true;
		}
		FMediaJobStatus Status;
		if (!FMediaJobs::Get().GetStatus(State->JobId, Status) || FPlatformTime::Seconds() > State->Deadline)
		{
			AddError(TEXT("The extract job was lost or timed out."));
			return true;
		}
		if (Status.State == EMediaJobState::Running)
		{
			return false;
		}
		TestEqual(TEXT("extract done"), FString(LexToString(Status.State)), FString(TEXT("done")));
		TestEqual(TEXT("one output"), Status.Outputs.Num(), 1);

		TArray64<uint8> Bytes;
		FImage Image;
		IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (TestTrue(TEXT("frame decodes"), FFileHelper::LoadFileToArray(Bytes, *State->Png) && ImageWrapper.DecompressImage(Bytes.GetData(), Bytes.Num(), Image)))
		{
			Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			if (TestEqual(TEXT("frame size"), FIntPoint(Image.SizeX, Image.SizeY), FIntPoint(64, 48)))
			{
				// Flipped: the white half is on the right, and the colour is frame 12's.
				const FColor Left = Image.AsBGRA8()[24 * 64 + 10];
				const FColor Right = Image.AsBGRA8()[24 * 64 + 54];
				const FColor Expected = FrameColor(12);
				TestTrue(TEXT("right half is white"), Right.R > 245 && Right.G > 245 && Right.B > 245);
				TestTrue(FString::Printf(TEXT("left half is frame 12's colour (got %s, expected %s)"), *Left.ToString(), *Expected.ToString()),
					FMath::Abs(Left.R - Expected.R) <= 10 && FMath::Abs(Left.G - Expected.G) <= 10 && FMath::Abs(Left.B - Expected.B) <= 10);
			}
		}
		IFileManager::Get().DeleteDirectory(*State->Dir, false, true);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaJobMergeTest, "UnrealCanvas.Media.Jobs.MergeVideoOverlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasMediaJobMergeTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Media;
	using namespace UE::UnrealCanvasBridge::Tests::MediaJobs;

	// A one second background, and a quarter second overlay with a colour of its own on each frame.
	TSharedRef<FMergeEndToEnd> State = MakeShared<FMergeEndToEnd>();
	State->Dir = MakeTempDir();
	const FString BackgroundFrames = FPaths::Combine(State->Dir, TEXT("bg"));
	const FString OverlayFrames = FPaths::Combine(State->Dir, TEXT("fg"));
	IFileManager::Get().MakeDirectory(*BackgroundFrames, true);
	IFileManager::Get().MakeDirectory(*OverlayFrames, true);
	if (!TestTrue(TEXT("frames written"), WriteFrames(BackgroundFrames)
		&& WriteFrames(OverlayFrames, 6, [](int32 InFrame, int32) { return OverlayColor(InFrame); })))
	{
		return false;
	}
	for (const TCHAR* Name : { TEXT("bg"), TEXT("fg") })
	{
		const FString Json = FString::Printf(TEXT("{\"sequence\":{\"pattern\":\"%s/%s/frame_%%06d.png\",\"frameRate\":24},\"output\":\"%s/%s.mp4\"}"),
			*JsonPath(State->Dir), Name, *JsonPath(State->Dir), Name);
		if (!StartJob(*this, Json, State->JobIds))
		{
			return false;
		}
	}
	State->Deadline = FPlatformTime::Seconds() + 120.0;

	// The overlay scaled to 32x24 in the middle of the background, written frame by frame, once per end behaviour.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]() -> bool
	{
		if (!AreJobsFinished(*this, *State, TEXT("encode")))
		{
			return false;
		}
		if (State->JobIds.IsEmpty())
		{
			return true;
		}
		State->JobIds.Reset();
		const FString Dir = JsonPath(State->Dir);
		const TCHAR* Merges[][3] = {
			{ TEXT("loop"), TEXT("over"), TEXT("1") },
			{ TEXT("hide"), TEXT("screen"), TEXT("0.5") },
			{ TEXT("hold"), TEXT("over"), TEXT("1") },
		};
		for (const auto& Merge : Merges)
		{
			const FString Json = FString::Printf(TEXT(
				"{\"input\":\"%s/bg.mp4\",\"outputSequence\":{\"dir\":\"%s/%s\",\"pattern\":\"frame_%%06d.png\"},"
				"\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":64,\"h\":48},\"layerWidth\":64,\"layerHeight\":48,\"canvasWidth\":64,\"canvasHeight\":48},"
				"\"overlay\":{\"input\":\"%s/fg.mp4\",\"end\":\"%s\",\"mode\":\"%s\",\"opacity\":%s,"
				"\"transform\":{\"crop\":{\"x\":0,\"y\":0,\"w\":64,\"h\":48},\"layerWidth\":32,\"layerHeight\":24,\"canvasWidth\":64,\"canvasHeight\":48,"
				"\"background\":\"transparent\"}}}"),
				*Dir, *Dir, Merge[0], *Dir, Merge[0], Merge[1], Merge[2]);
			if (!StartJob(*this, Json, State->JobIds))
			{
				State->JobIds.Reset();
				return true;
			}
		}
		State->Deadline = FPlatformTime::Seconds() + 120.0;
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]() -> bool
	{
		if (!AreJobsFinished(*this, *State, TEXT("merge")))
		{
			return false;
		}
		if (State->JobIds.IsEmpty())
		{
			IFileManager::Get().DeleteDirectory(*State->Dir, false, true);
			return true;
		}

		// Inside the overlay (x 16 to 47, y 12 to 35) over the background's coloured half, and outside it.
		constexpr int32 Tolerance = 12;
		auto ExpectPixel = [this, State](const TCHAR* InMerge, int32 InFrame, int32 InX, int32 InY, const FColor& InExpected, const TCHAR* InWhat)
		{
			FImage Image;
			const FString Path = FPaths::Combine(State->Dir, InMerge, FString::Printf(TEXT("frame_%06d.png"), InFrame));
			if (TestTrue(FString::Printf(TEXT("%s decodes to 64x48"), *Path), LoadPng(Path, Image) && Image.SizeX == 64 && Image.SizeY == 48))
			{
				const FColor Color = Image.AsBGRA8()[InY * 64 + InX];
				TestTrue(FString::Printf(TEXT("%s, %s frame %d: got %s, expected %s"), InWhat, InMerge, InFrame, *Color.ToString(), *InExpected.ToString()),
					IsNear(Color, InExpected, Tolerance));
			}
		};

		ExpectPixel(TEXT("loop"), 2, 40, 24, OverlayColor(2), TEXT("overlay frame 2"));
		ExpectPixel(TEXT("loop"), 8, 40, 24, OverlayColor(2), TEXT("looped to overlay frame 2"));
		ExpectPixel(TEXT("loop"), 13, 40, 24, OverlayColor(1), TEXT("looped to overlay frame 1"));
		ExpectPixel(TEXT("loop"), 13, 60, 4, FrameColor(13), TEXT("background outside the overlay"));
		ExpectPixel(TEXT("hold"), 20, 40, 24, OverlayColor(5), TEXT("held on the last overlay frame"));

		// Screen at half opacity, in 8-bit sRGB: out = bg + (255 - (255 - bg) * (255 - fg) / 255 - bg) / 2.
		auto ScreenHalf = [](uint8 InBackground, uint8 InOverlay)
		{
			const float Screen = 255.0f - (255.0f - InBackground) * (255.0f - InOverlay) / 255.0f;
			return static_cast<uint8>(FMath::RoundToInt32(InBackground + (Screen - InBackground) * 0.5f));
		};
		const FColor Background = FrameColor(3);
		const FColor Overlay = OverlayColor(3);
		ExpectPixel(TEXT("hide"), 3, 40, 24, FColor(ScreenHalf(Background.R, Overlay.R), ScreenHalf(Background.G, Overlay.G), ScreenHalf(Background.B, Overlay.B)),
			TEXT("screen at half opacity"));
		ExpectPixel(TEXT("hide"), 10, 40, 24, FrameColor(10), TEXT("hidden after the overlay's end"));

		IFileManager::Get().DeleteDirectory(*State->Dir, false, true);
		return true;
	}));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
