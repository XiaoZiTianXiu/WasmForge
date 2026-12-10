// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestUtils.h"

#include "EpicRtcStreamer.h"
#include "GenericPlatform/GenericPlatformTime.h"
#include "IPixelStreaming2Module.h"
#include "Logging.h"
#include "PixelCaptureInputFrameRHI.h"
#include "PixelStreaming2PluginSettings.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "UtilsAsync.h"
#include "VideoProducer.h"
#include "SocketSubsystem.h"
#include "SocketUtils.h"

#if WITH_TESTS

namespace UE::PixelStreaming2
{
	int32 TestUtils::NextStreamerPort()
	{
		// Start of IANA un-registerable ports (49152 - 65535)
		static int NextStreamerPort = 49152;
		NextStreamerPort = GetNextAvailablePort(NextStreamerPort);
		return NextStreamerPort;
	}

	int32 TestUtils::NextPlayerPort()
	{
		// Half of IANA un-registerable ports (49152 - 65535)
		static int NextPlayerPort = 57344;
		NextPlayerPort = GetNextAvailablePort(NextPlayerPort);
		return NextPlayerPort;
	}

	/* ---------- Latent Automation Commands ----------- */

	bool FWaitSeconds::Update()
	{
		double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > WaitSeconds)
		{
			return true;
		}
		return false;
	}

	bool FSendSolidColorFrame::Update()
	{
		const int32 Width = FrameConfig.Width;
		const int32 Height = FrameConfig.Height;

		TArray<FColor> Pixels;
		Pixels.Init(FColor(FrameConfig.R, FrameConfig.G, FrameConfig.B, 255), Width * Height);

		FTextureRHIRef SolidColorTexture;

		FEvent* Signal = FGenericPlatformProcess::GetSynchEventFromPool(true);
		ENQUEUE_RENDER_COMMAND(CreateAndPushSolidColorBgraFrame)
		(
			[&SolidColorTexture, &Pixels, Width, Height, Signal, Producer = this->VideoProducer](FRHICommandListImmediate& RHICmdList) {
				FRHITextureCreateDesc Desc =
					FRHITextureCreateDesc::Create2D(TEXT("PS2TestSolidColorFrame"), Width, Height, EPixelFormat::PF_B8G8R8A8)
						.SetFlags(ETextureCreateFlags::ShaderResource | ETextureCreateFlags::RenderTargetable)
						.SetInitialState(ERHIAccess::SRVMask);

				SolidColorTexture = RHICmdList.CreateTexture(Desc);

				const FUpdateTextureRegion2D Region(0, 0, 0, 0, Width, Height);
				RHICmdList.UpdateTexture2D(
					SolidColorTexture, 0,
					Region,
					Width * sizeof(FColor),
					reinterpret_cast<const uint8*>(Pixels.GetData()));

				Producer->PushFrame(FPixelCaptureInputFrameRHI(SolidColorTexture));

				Signal->Trigger();
				
			});
		Signal->Wait();
		FGenericPlatformProcess::ReturnSynchEventToPool(Signal);

		return true;
	}

	bool FSendCustomMessageToStreamer::Update()
	{
		UE_LOGF(LogPixelStreaming2RTC, Log, "FSendCustomMessageToStreamer: %ls", *MessageType);
		if (Player->DataChannelAvailable())
		{
			if (!Player->SendMessage(MessageType, Body))
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Data channel send message failed.");
			}
		}
		else
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "No DataChannel on player.");
		}

		return true;
	}

	bool FSendDataChannelMessageToStreamer::Update()
	{
		UE_LOGF(LogPixelStreaming2RTC, Log, "SendDataChannelMessageToStreamer: %ls, %ls", *MessageType, *Body);
		if (Player->DataChannelAvailable())
		{
			if (!Player->SendMessage(MessageType, Body))
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Data channel send message failed.");
			}
		}
		else
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "No DataChannel on player.");
		}

		return true;
	}

	bool FSendDataChannelMessageFromStreamer::Update()
	{
		UE_LOGF(LogPixelStreaming2RTC, Log, "SendDataChannelMessageFromStreamer: %ls, %ls", *MessageType, *Body);
		if (Streamer)
		{
			Streamer->SendAllPlayersMessage(MessageType, Body);
		}
		else
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "No DataChannel on player.");
		}

		return true;
	}

	bool FWaitForFrameReceived::Update()
	{
		if (VideoConsumer && VideoConsumer->HasReceivedFrame())
		{
			UE_LOGF(LogPixelStreaming2RTC, Log, "Successfully received streamed frame.");

			FTextureRHIRef ReceivedTexture = VideoConsumer->GetReceivedFrame();
			if (!ReceivedTexture.IsValid())
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Received frame texture is null.");
				VideoConsumer->ResetReceivedFrame();
				return true;
			}

			const int32 ActualWidth = ReceivedTexture->GetDesc().Extent.X;
			const int32 ActualHeight = ReceivedTexture->GetDesc().Extent.Y;

			FString WidthTestString = FString::Printf(TEXT("Expected frame res=%dx%d, actual res=%dx%d"),
				FrameConfig.Width,
				FrameConfig.Height,
				ActualWidth,
				ActualHeight);

			if (FrameConfig.Width != ActualWidth || FrameConfig.Height != ActualHeight)
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "%ls", *WidthTestString);
			}
			else
			{
				UE_LOGF(LogPixelStreaming2RTC, Log, "%ls", *WidthTestString);
			}

			/* ----- Read back the received BGRA texture ----- */

			FRHIGPUTextureReadback Readback(TEXT("FWaitForFrameReceivedReadback"));
			TArray<FColor>		   ResultPixels;
			ResultPixels.SetNumZeroed(ActualWidth * ActualHeight);

			FEvent* Signal = FGenericPlatformProcess::GetSynchEventFromPool(true);

			ENQUEUE_RENDER_COMMAND(WaitForFrameReceivedReadback)
			(
				[&Readback, &ResultPixels, ReceivedTexture, ActualWidth, ActualHeight, Signal](FRHICommandListImmediate& RHICmdList) {
					FRDGBuilder	   GraphBuilder(RHICmdList);
					FRDGTextureRef RDGTexture = RegisterExternalTexture(GraphBuilder, ReceivedTexture, TEXT("ReceivedFrameTexture"));
					AddEnqueueCopyPass(GraphBuilder, &Readback, RDGTexture);
					GraphBuilder.Execute();
					RHICmdList.SubmitAndBlockUntilGPUIdle();

					int32		  RowPitchInPixels = 0;
					const FColor* Pixels = static_cast<const FColor*>(Readback.Lock(RowPitchInPixels));
					for (int32 Y = 0; Y < ActualHeight; Y++)
					{
						for (int32 X = 0; X < ActualWidth; X++)
						{
							ResultPixels[Y * ActualWidth + X] = Pixels[Y * RowPitchInPixels + X];
						}
					}
					Readback.Unlock();
					Signal->Trigger();
				});

			Signal->Wait();
			FGenericPlatformProcess::ReturnSynchEventToPool(Signal);

			/* ----- Test every pixel of the received frame ---- */

			// Match pixel values within a tolerance as compression can result in color variations, but not much as this is a solid color.
			const int Tolerance = 15;
			int		  MaxBDelta = 0;
			int		  MaxGDelta = 0;
			int		  MaxRDelta = 0;
			int32	  FailingPixelCount = 0;
			int32	  FirstFailX = -1;
			int32	  FirstFailY = -1;
			FColor	  FirstFailPixel(0, 0, 0, 0);

			for (int32 Y = 0; Y < ActualHeight; Y++)
			{
				for (int32 X = 0; X < ActualWidth; X++)
				{
					const FColor& Pixel = ResultPixels[Y * ActualWidth + X];
					const int	  BDelta = FMath::Abs(static_cast<int>(FrameConfig.B) - static_cast<int>(Pixel.B));
					const int	  GDelta = FMath::Abs(static_cast<int>(FrameConfig.G) - static_cast<int>(Pixel.G));
					const int	  RDelta = FMath::Abs(static_cast<int>(FrameConfig.R) - static_cast<int>(Pixel.R));

					MaxBDelta = FMath::Max(MaxBDelta, BDelta);
					MaxGDelta = FMath::Max(MaxGDelta, GDelta);
					MaxRDelta = FMath::Max(MaxRDelta, RDelta);

					if (BDelta > Tolerance || GDelta > Tolerance || RDelta > Tolerance)
					{
						if (FailingPixelCount == 0)
						{
							FirstFailX = X;
							FirstFailY = Y;
							FirstFailPixel = Pixel;
						}
						++FailingPixelCount;
					}
				}
			}

			if (FailingPixelCount > 0)
			{
				UE_LOGF(LogPixelStreaming2RTC, Error,
					"Solid color frame mismatch: %d/%d pixels exceeded tolerance=%d. First failure at (%d,%d): expected B=%d G=%d R=%d, got B=%d G=%d R=%d. Max per-channel delta: B=%d G=%d R=%d.",
					FailingPixelCount, ActualWidth * ActualHeight, Tolerance,
					FirstFailX, FirstFailY,
					FrameConfig.B, FrameConfig.G, FrameConfig.R,
					FirstFailPixel.B, FirstFailPixel.G, FirstFailPixel.R,
					MaxBDelta, MaxGDelta, MaxRDelta);
			}
			else
			{
				UE_LOGF(LogPixelStreaming2RTC, Log,
					"Solid color frame validated. Expected B=%d G=%d R=%d. Max per-channel delta across %d pixels: B=%d G=%d R=%d (tolerance=%d).",
					FrameConfig.B, FrameConfig.G, FrameConfig.R,
					ActualWidth * ActualHeight,
					MaxBDelta, MaxGDelta, MaxRDelta, Tolerance);
			}

			// So we can use this consumer for this test again if we want.
			VideoConsumer->ResetReceivedFrame();

			return true;
		}

		double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > TimeoutSeconds)
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "Timed out waiting to receive a frame of video through the video sink.");
			return true;
		}
		return false;
	}

	bool FWaitForDataChannelOrTimeout::Update()
	{
		if (OutPlayer->DataChannelAvailable())
		{
			return true;
		}

		double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > TimeoutSeconds)
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "Timed out waiting to data channel to be available.");
			return true;
		}
		return false; // Not connected or timed out so run this latent test again next frame
	}

	bool FWaitForDataChannelMessageOrTimeout::Update()
	{
		double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > TimeoutSeconds)
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "Player timed out waiting for a datachannel message.");
			return true;
		}
		return *bComplete.Get(); // Not connected or timed out so run this latent test again next frame
	}

	bool FWaitForBoolOrTimeout::Update()
	{
		double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > WaitSeconds)
		{
			if ((*bCheck.Get()) != bExpectedValue)
			{
				UE_LOGFMT(LogPixelStreaming2RTC, Error, "{0} failed. Expected [{1}] but got [{2}]", CheckName, bExpectedValue, *bCheck.Get());
			}
			return true;
		}

		if ((*bCheck.Get()) == bExpectedValue)
		{
			return true;
		}
		return false; // We keep updating this until the timeout is complete and then we check that there's no tracks added
	}

	bool FCleanupAllPlayers::Update()
	{
		bool bPlayersReset = false;
		for (TSharedPtr<FMockPlayer>& Player : OutPlayers)
		{
			if (Player)
			{
				Player.Reset();
				bPlayersReset = true;
			}
		}

		if (bPlayersReset)
		{
			// If the players have been reset, we need to wait a frame as their websockets need to tick to properly close
			return false;
		}

		if (OutStreamer)
		{
			OutStreamer->StopStreaming();
			OutStreamer.Reset();
		}

		if (OutSignallingServer)
		{
			OutSignallingServer->Stop();
			OutSignallingServer.Reset();
		}

		return true;
	}

	bool FExecuteLambda::Update()
	{
		Func();
		return true;
	}

	bool FCheckLambdaOrTimeout::Update()
	{
		const double DeltaTime = FPlatformTime::Seconds() - StartTime;
		if (DeltaTime > TimeoutSeconds)
		{
			UE_LOGFMT(LogPixelStreaming2RTC, Error, "Timed out waiting for lambda [{0}] to return true.", CheckName);
			return true;
		}

		return Func();
	}

	bool FReleaseScopedGuards::Update()
	{
    	// The guards are released when this command is destroyed (i.e. after this returns true).
    	return true;
	}

	/* ---------- Utility functions ----------- */

	void SetMediaDirection(EMediaType MediaType, EMediaDirection Direction, TArray<TSharedRef<IGuardCVarValue>>& OutGuards)
	{
		bool bTransmit = Direction == EMediaDirection::SendOnly || Direction == EMediaDirection::Bidirectional;
		bool bReceive = Direction == EMediaDirection::RecvOnly || Direction == EMediaDirection::Bidirectional;

		if (MediaType == EMediaType::Audio)
		{
			OutGuards.Add(MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCDisableTransmitAudio, !bTransmit));
			OutGuards.Add(MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCDisableReceiveAudio, !bReceive));
		}
		else if (MediaType == EMediaType::Video)
		{
			OutGuards.Add(MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCDisableTransmitVideo, !bTransmit));
			OutGuards.Add(MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCDisableReceiveVideo, !bReceive));
		}
	}

	TSharedPtr<IPixelStreaming2Streamer> CreateStreamer(const FString& StreamerName, int StreamerPort)
	{
		TSharedPtr<IPixelStreaming2Streamer> OutStreamer = IPixelStreaming2Module::Get().CreateStreamer(StreamerName);
		OutStreamer->SetVideoProducer(FVideoProducerBase::Create());
		OutStreamer->SetConnectionURL(FString::Printf(TEXT("ws://127.0.0.1:%d"), StreamerPort));

		OutStreamer->OnStreamingStarted().AddLambda([](IPixelStreaming2Streamer*) {
			UE_LOGF(LogPixelStreaming2RTC, Verbose, "CreateStreamer: Streamer Connected");
		});

		return OutStreamer;
	}

	TSharedPtr<FMockPlayer> CreatePlayer(FMockPlayerConfig Config)
	{
		TSharedPtr<FMockPlayer> OutPlayer = FMockPlayer::Create(Config);

		return OutPlayer;
	}

	TSharedPtr<UE::PixelStreaming2Servers::IServer> CreateSignallingServer(int StreamerPort, int PlayerPort)
	{
		// Make signalling server
		TSharedPtr<UE::PixelStreaming2Servers::IServer> OutSignallingServer = UE::PixelStreaming2Servers::MakeSignallingServer();

		UE::PixelStreaming2Servers::FLaunchArgs LaunchArgs;
		LaunchArgs.ProcessArgs = FString::Printf(TEXT("--StreamerPort=%d --HttpPort=%d"), StreamerPort, PlayerPort);
		bool bLaunchedSignallingServer = OutSignallingServer->Launch(LaunchArgs);
		if (!bLaunchedSignallingServer)
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "Failed to launch signalling server.");
		}
		UE_LOGF(LogPixelStreaming2RTC, Log, "Signalling server launched=%ls", bLaunchedSignallingServer ? TEXT("true") : TEXT("false"));
		return OutSignallingServer;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_TESTS
