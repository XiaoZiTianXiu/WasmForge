// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "Tests/NDIMediaTestPlayback.h"

/**
 * Checks that the player shows received NDI frames from the runtime's buffers, keeping the frames while their samples
 * are in use and giving every one back once it closes, and that it copies them with NDIMediaReceiver.UseRuntimeFrameBuffers off.
 */
namespace UE::NDIMedia::FrameBuffers::Tests
{
	constexpr int32 Width = 64;
	constexpr int32 Height = 16;

	/** How long frames are watched while playing. */
	constexpr double PlaySeconds = 1.0;

	/** Keeps several samples queued, about 6 frames of the 60 fps fake source, whichever thread receives them. */
	constexpr double TimeDelay = 0.1;

	constexpr float TimeoutSeconds = 10.0f;

	struct FRun
	{
		UE::NDIMedia::Tests::FPlayback Playback;
		TUniquePtr<UE::NDIMedia::Tests::FConsoleVariableOverride> UseRuntimeFrameBuffers;
		double StartSeconds = 0.0;
		int32 MostFramesHeld = 0;
		int32 FramesHeldBefore = 0;
		bool bShown = false;
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FNDIMediaFrameBuffersTest, "System.Plugins.NDIMedia.Player.FrameBuffers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FNDIMediaFrameBuffersTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const TCHAR* Buffers : { TEXT("RuntimeBuffers"), TEXT("Copies") })
	{
		OutBeautifiedNames.Add(Buffers);
		OutTestCommands.Add(Buffers);
	}
}

bool FNDIMediaFrameBuffersTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Tests;
	using namespace UE::NDIMedia::FrameBuffers::Tests;

	IConsoleVariable* UseRuntimeFrameBuffers = IConsoleManager::Get().FindConsoleVariable(TEXT("NDIMediaReceiver.UseRuntimeFrameBuffers"));
	if (!UseRuntimeFrameBuffers)
	{
		AddError(TEXT("NDIMediaReceiver.UseRuntimeFrameBuffers does not exist."));
		return false;
	}
	const bool bRuntimeBuffers = Parameters == TEXT("RuntimeBuffers");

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

	// Read per frame.
	Run->UseRuntimeFrameBuffers = MakeUnique<FConsoleVariableOverride>(*UseRuntimeFrameBuffers, bRuntimeBuffers);
	Run->FramesHeldBefore = FakeFramesHeld;
	const EOpenResult OpenResult = OpenFakeSource(*this, Run->Playback, [](UNDIMediaSource& InMediaSource)
	{
		InMediaSource.TimeDelay = TimeDelay;
	});
	if (OpenResult != EOpenResult::Opened)
	{
		return OpenResult == EOpenResult::Skipped;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run]()
		{
			if (Run->Playback.Source.GetDeliveries() == 0)
			{
				return false;
			}
			if (Run->StartSeconds == 0.0)
			{
				Run->StartSeconds = FPlatformTime::Seconds();
			}
			Run->MostFramesHeld = FMath::Max(Run->MostFramesHeld, FakeFramesHeld.load() - Run->FramesHeldBefore);
			if (!Run->bShown)
			{
				TArray<FLinearColor> Pixels;
				FIntPoint Size = FIntPoint::ZeroValue;
				Run->bShown = ReadBack(Run->Playback.MediaTexture.Get(), Pixels, Size) && Size == FIntPoint(Width, Height) && Pixels[0].G > 0.1f;
			}
			return FPlatformTime::Seconds() - Run->StartSeconds > PlaySeconds;
		},
		[this]()
		{
			AddError(TEXT("The player never received a frame."));
			return true;
		},
		TimeoutSeconds));

	// Closed and disconnected from the texture, the player lets go of every sample, and so of every frame.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]()
	{
		Run->Playback.MediaTexture->SetMediaPlayer(nullptr);
		Run->Playback.MediaPlayer->Close();
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run]()
		{
			FlushRenderingCommands();
			return FakeFramesHeld.load() == Run->FramesHeldBefore;
		},
		[this, Run]()
		{
			AddError(FString::Printf(TEXT("%d frames were not given back to the runtime after the player closed."), FakeFramesHeld.load() - Run->FramesHeldBefore));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, bRuntimeBuffers]()
	{
		Run->UseRuntimeFrameBuffers.Reset();

		AddInfo(FString::Printf(TEXT("At most %d frames held while playing."), Run->MostFramesHeld));
		TestTrue(TEXT("The player shows the frames"), Run->bShown);
		if (bRuntimeBuffers)
		{
			// The queued samples keep their frames.
			TestTrue(TEXT("Samples keep the received frames"), Run->MostFramesHeld >= 2);
		}
		else
		{
			// A frame is given back once its copy is made, so at most the one being received is out.
			TestTrue(TEXT("Frames are given back once copied"), Run->MostFramesHeld <= 1);
		}
		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
