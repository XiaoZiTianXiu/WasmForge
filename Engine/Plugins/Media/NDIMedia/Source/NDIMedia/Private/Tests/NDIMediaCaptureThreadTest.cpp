// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Tests/NDIMediaTestPlayback.h"

/**
 * Checks that the player receives NDI frames on its capture thread, which keeps receiving while the game thread is busy,
 * and on the game thread with NDIMediaReceiver.UseCaptureThread off. MetadataFlood: a source that sends metadata as fast
 * as it is asked for neither starves video nor keeps the player from closing.
 */
namespace UE::NDIMedia::CaptureThread::Tests
{
	constexpr int32 Width = 64;
	constexpr int32 Height = 16;

	/** How long the game thread is kept busy: about 18 frames of the 60 fps fake source. */
	constexpr float BusySeconds = 0.3f;

	/** Frames the capture thread must receive meanwhile, leaving room for a slow machine. */
	constexpr int64 MinFramesWhileBusy = 6;

	constexpr float TimeoutSeconds = 10.0f;

	/** MetadataFlood: closing waits for the capture thread, which must stop within this. */
	constexpr double MaxCloseSeconds = 1.0;

	struct FRun
	{
		UE::NDIMedia::Tests::FPlayback Playback;
		TUniquePtr<UE::NDIMedia::Tests::FConsoleVariableOverride> UseCaptureThread;
		int64 FramesWhileBusy = 0;
		int64 MetadataWhileBusy = 0;
		double CloseSeconds = 0.0;
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FNDIMediaCaptureThreadTest, "System.Plugins.NDIMedia.Player.CaptureThread", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FNDIMediaCaptureThreadTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const TCHAR* Receiving : { TEXT("CaptureThread"), TEXT("GameThread"), TEXT("MetadataFlood") })
	{
		OutBeautifiedNames.Add(Receiving);
		OutTestCommands.Add(Receiving);
	}
}

bool FNDIMediaCaptureThreadTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Tests;
	using namespace UE::NDIMedia::CaptureThread::Tests;

	IConsoleVariable* UseCaptureThread = IConsoleManager::Get().FindConsoleVariable(TEXT("NDIMediaReceiver.UseCaptureThread"));
	if (!UseCaptureThread)
	{
		AddError(TEXT("NDIMediaReceiver.UseCaptureThread does not exist."));
		return false;
	}
	const bool bMetadataFlood = Parameters == TEXT("MetadataFlood");
	const bool bCaptureThread = bMetadataFlood || Parameters == TEXT("CaptureThread");

	const TSharedRef<FRun> Run = MakeShared<FRun>();
	FFakeSource& Source = Run->Playback.Source;
	TArray<TArray<uint8>> Frames;
	Frames.Add(TArray<uint8>());
	Frames[0].Init(0x80, Width * Height * 4);
	Source.SetFrames(MoveTemp(Frames));
	Source.FourCC = NDIlib_FourCC_video_type_BGRA;
	Source.Width = Width;
	Source.Height = Height;
	Source.Stride = Width * 4;
	Source.bFloodMetadata = bMetadataFlood;

	// The player reads the setting when it opens.
	Run->UseCaptureThread = MakeUnique<FConsoleVariableOverride>(*UseCaptureThread, bCaptureThread);
	const EOpenResult OpenResult = OpenFakeSource(*this, Run->Playback, [bMetadataFlood](UNDIMediaSource& InMediaSource)
	{
		InMediaSource.bCaptureAncillary = bMetadataFlood;
	});
	if (OpenResult != EOpenResult::Opened)
	{
		return OpenResult == EOpenResult::Skipped;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run]()
		{
			return Run->Playback.Source.GetDeliveries() > 0;
		},
		[this]()
		{
			AddError(TEXT("The player never received a frame."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]()
	{
		const int64 DeliveriesBefore = Run->Playback.Source.GetDeliveries();
		const int64 MetadataBefore = Run->Playback.Source.MetadataDeliveries.load();
		FPlatformProcess::Sleep(BusySeconds);
		Run->FramesWhileBusy = Run->Playback.Source.GetDeliveries() - DeliveriesBefore;
		Run->MetadataWhileBusy = Run->Playback.Source.MetadataDeliveries.load() - MetadataBefore;
		return true;
	}));

	if (bMetadataFlood)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]()
		{
			const double StartSeconds = FPlatformTime::Seconds();
			Run->Playback.MediaPlayer->Close();
			Run->CloseSeconds = FPlatformTime::Seconds() - StartSeconds;
			return true;
		}));
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, bCaptureThread, bMetadataFlood]()
	{
		Run->UseCaptureThread.Reset();

		AddInfo(FString::Printf(TEXT("%lld frames received while the game thread was busy for %.1f s."), Run->FramesWhileBusy, BusySeconds));
		if (bMetadataFlood)
		{
			AddInfo(FString::Printf(TEXT("%lld metadata frames meanwhile; closing took %.3f s."), Run->MetadataWhileBusy, Run->CloseSeconds));
			TestTrue(TEXT("The source floods metadata"), Run->MetadataWhileBusy > 10 * Run->FramesWhileBusy);
			TestTrue(TEXT("Closing stops the capture thread promptly"), Run->CloseSeconds < MaxCloseSeconds);
		}
		if (bCaptureThread)
		{
			TestTrue(TEXT("The capture thread keeps receiving while the game thread is busy"), Run->FramesWhileBusy >= MinFramesWhileBusy);
		}
		else
		{
			TestEqual(TEXT("Frames received while the game thread is busy, without the capture thread"), Run->FramesWhileBusy, static_cast<int64>(0));
		}
		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
