// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "Tests/NDIMediaTestPlayback.h"

/**
 * Plays a fake NDI source in the ways that change what the player's threads share, with the capture thread and without:
 * - TwoPlayers: two players on one receiver, so that both show the same runtime frames.
 * - OpenClose: the player closed and opened again over and over while frames arrive.
 * - FrameRateSwitch: the source's frame rate keeps changing, which reconfigures the sample queues on the game thread
 *   while frames are added to them.
 * - ResolutionSwitch: the source keeps changing between two frame sizes, so queued samples and the output differ in size.
 * Every runtime frame must be given back once the players close.
 */
namespace UE::NDIMedia::CaptureStress::Tests
{
	constexpr int32 Width = 64;
	constexpr int32 Height = 16;

	/** How long the source plays in TwoPlayers and FrameRateSwitch. */
	constexpr double PlaySeconds = 2.0;

	/** OpenClose: times the player is opened again, each once it has received a frame. */
	constexpr int32 Reopens = 30;

	/** FrameRateSwitch and ResolutionSwitch: deliveries between changes. */
	constexpr int32 FrameRateSwitchDeliveries = 10;

	constexpr float TimeoutSeconds = 20.0f;

	struct FRun
	{
		UE::NDIMedia::Tests::FPlayback Playback;
		TStrongObjectPtr<UMediaPlayer> SecondPlayer;
		TStrongObjectPtr<UMediaTexture> SecondTexture;
		TUniquePtr<UE::NDIMedia::Tests::FConsoleVariableOverride> UseCaptureThread;
		TUniquePtr<UE::NDIMedia::Tests::FConsoleVariableOverride> UseRuntimeFrameBuffers;
		int32 FramesHeldBefore = 0;
		double StartSeconds = 0.0;
		int32 Opens = 1;
		int64 DeliveriesAtOpen = 0;
		bool bSecondTextureShown = false;
		TSet<int32> FrameRatesSeen;
		TSet<FIntPoint> SizesSeen;
	};

	/** The size of the texture's output if it shows the source's gray, or zero. */
	FIntPoint GetPictureSize(UMediaTexture* InTexture)
	{
		TArray<FLinearColor> Pixels;
		FIntPoint Size = FIntPoint::ZeroValue;
		return UE::NDIMedia::Tests::ReadBack(InTexture, Pixels, Size) && Pixels[0].G > 0.1f ? Size : FIntPoint::ZeroValue;
	}

	bool HasPicture(UMediaTexture* InTexture)
	{
		return GetPictureSize(InTexture) == FIntPoint(Width, Height);
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FNDIMediaCaptureStressTest, "System.Plugins.NDIMedia.Player.CaptureStress", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FNDIMediaCaptureStressTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const TCHAR* Case : { TEXT("TwoPlayers"), TEXT("OpenClose"), TEXT("FrameRateSwitch"), TEXT("ResolutionSwitch") })
	{
		for (const TCHAR* Receiving : { TEXT("CaptureThread"), TEXT("GameThread") })
		{
			const FString Name = FString::Printf(TEXT("%s.%s"), Case, Receiving);
			OutBeautifiedNames.Add(Name);
			OutTestCommands.Add(Name);
		}
	}
}

bool FNDIMediaCaptureStressTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Tests;
	using namespace UE::NDIMedia::CaptureStress::Tests;

	IConsoleVariable* UseCaptureThread = IConsoleManager::Get().FindConsoleVariable(TEXT("NDIMediaReceiver.UseCaptureThread"));
	IConsoleVariable* UseRuntimeFrameBuffers = IConsoleManager::Get().FindConsoleVariable(TEXT("NDIMediaReceiver.UseRuntimeFrameBuffers"));
	if (!UseCaptureThread || !UseRuntimeFrameBuffers)
	{
		AddError(TEXT("NDIMediaReceiver.UseCaptureThread or NDIMediaReceiver.UseRuntimeFrameBuffers does not exist."));
		return false;
	}

	TArray<FString> Parts;
	Parameters.ParseIntoArray(Parts, TEXT("."));
	if (Parts.Num() != 2)
	{
		AddError(FString::Printf(TEXT("Test parameters '%s' do not name a case and a receiving thread."), *Parameters));
		return false;
	}
	const FString Case = Parts[0];
	const bool bCaptureThread = Parts[1] == TEXT("CaptureThread");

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
	if (Case == TEXT("FrameRateSwitch"))
	{
		Source.FrameRateSwitchDeliveries = FrameRateSwitchDeliveries;
	}
	if (Case == TEXT("ResolutionSwitch"))
	{
		Source.ResolutionSwitchDeliveries = FrameRateSwitchDeliveries;
		Source.AlternateWidth = 2 * Width;
		Source.AlternateHeight = 2 * Height;
		Source.AlternateStride = Source.AlternateWidth * 4;
		Source.AlternateFrame.Init(0x80, Source.AlternateStride * Source.AlternateHeight);
	}

	Run->UseCaptureThread = MakeUnique<FConsoleVariableOverride>(*UseCaptureThread, bCaptureThread);
	Run->UseRuntimeFrameBuffers = MakeUnique<FConsoleVariableOverride>(*UseRuntimeFrameBuffers, true);

	Run->FramesHeldBefore = FakeFramesHeld;
	const EOpenResult OpenResult = OpenFakeSource(*this, Run->Playback, [](UNDIMediaSource&) {});
	if (OpenResult != EOpenResult::Opened)
	{
		return OpenResult == EOpenResult::Skipped;
	}

	if (Case == TEXT("TwoPlayers"))
	{
		// The second player finds the receiver the first one uses.
		Run->SecondPlayer.Reset(NewObject<UMediaPlayer>(GetTransientPackage()));
		Run->SecondTexture.Reset(NewObject<UMediaTexture>(GetTransientPackage()));
		Run->SecondTexture->SetMediaPlayer(Run->SecondPlayer.Get());
		Run->SecondTexture->UpdateResource();
		if (!TestTrue(TEXT("The second player opens the same source"), Run->SecondPlayer->OpenSource(Run->Playback.MediaSource.Get())))
		{
			return false;
		}
	}

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run, Case]()
		{
			const int64 Deliveries = Run->Playback.Source.GetDeliveries();
			if (Deliveries == 0)
			{
				return false;
			}
			const double Now = FPlatformTime::Seconds();
			if (Run->StartSeconds == 0.0)
			{
				Run->StartSeconds = Now;
			}

			if (Case == TEXT("OpenClose"))
			{
				// Closed with frames still queued and shown, then opened again once the new player has received one.
				if (Deliveries > Run->DeliveriesAtOpen)
				{
					Run->Playback.MediaPlayer->Close();
					if (Run->Opens == Reopens + 1)
					{
						return true;
					}
					Run->Playback.MediaPlayer->OpenSource(Run->Playback.MediaSource.Get());
					++Run->Opens;
					Run->DeliveriesAtOpen = Run->Playback.Source.GetDeliveries();
				}
				return false;
			}

			if (Case == TEXT("TwoPlayers"))
			{
				Run->bSecondTextureShown |= HasPicture(Run->SecondTexture.Get());
			}
			if (Case == TEXT("FrameRateSwitch"))
			{
				Run->FrameRatesSeen.Add(FMath::RoundToInt(Run->Playback.MediaPlayer->GetVideoTrackFrameRate(0, 0)));
			}
			if (Case == TEXT("ResolutionSwitch"))
			{
				Run->SizesSeen.Add(GetPictureSize(Run->Playback.MediaTexture.Get()));
			}
			return Now - Run->StartSeconds > PlaySeconds;
		},
		[this]()
		{
			AddError(TEXT("The player never received a frame, or did not close and open again in time."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, Case]()
	{
		if (Case == TEXT("TwoPlayers"))
		{
			TestTrue(TEXT("The first player shows the source"), HasPicture(Run->Playback.MediaTexture.Get()));
			TestTrue(TEXT("The second player shows the source"), Run->bSecondTextureShown);
		}
		if (Case == TEXT("FrameRateSwitch"))
		{
			AddInfo(FString::Printf(TEXT("Frame rates reported: %s."), *FString::JoinBy(Run->FrameRatesSeen, TEXT(", "), [](int32 InRate) { return FString::FromInt(InRate); })));
			TestTrue(TEXT("The player reports both frame rates of the source"), Run->FrameRatesSeen.Contains(30) && Run->FrameRatesSeen.Contains(60));
			TestTrue(TEXT("The player still shows the source"), HasPicture(Run->Playback.MediaTexture.Get()));
		}
		if (Case == TEXT("ResolutionSwitch"))
		{
			AddInfo(FString::Printf(TEXT("Picture sizes shown: %s."), *FString::JoinBy(Run->SizesSeen, TEXT(", "), [](const FIntPoint& InSize) { return InSize.ToString(); })));
			TestTrue(TEXT("The output shows both sizes of the source"), Run->SizesSeen.Contains(FIntPoint(Width, Height)) && Run->SizesSeen.Contains(FIntPoint(2 * Width, 2 * Height)));
		}
		if (Case == TEXT("OpenClose"))
		{
			TestEqual(TEXT("Times the player was opened"), Run->Opens, Reopens + 1);
		}

		Run->Playback.MediaTexture->SetMediaPlayer(nullptr);
		Run->Playback.MediaPlayer->Close();
		if (Run->SecondPlayer)
		{
			Run->SecondTexture->SetMediaPlayer(nullptr);
			Run->SecondPlayer->Close();
		}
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
			AddError(FString::Printf(TEXT("%d frames were not given back to the runtime after the players closed."), FakeFramesHeld.load() - Run->FramesHeldBefore));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]()
	{
		Run->UseCaptureThread.Reset();
		Run->UseRuntimeFrameBuffers.Reset();
		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
