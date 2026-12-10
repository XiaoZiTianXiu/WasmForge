// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "IPixelStreaming2InputHandler.h"
#include "Logging.h"
#include "Misc/AutomationTest.h"
#include "PixelStreaming2InputEnums.h"
#include "Serialization/MemoryReader.h"
#include "Tests/AutomationCommon.h"
#include "TestUtils.h"
#include "UtilsCoder.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2FreezeFrameTest, "System.Plugins.PixelStreaming2.FPS2FreezeFrameTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2FreezeFrameTest::RunTest(const FString& Parameters)
	{
		// Freeze frame goes over the data channel as a JPEG, but the SDP handshake still needs an
		// accepted video codec. Pin VP8 like the other end-to-end tests so the handshake succeeds.
		if (!IsCodecSupported(EVideoCodec::VP8))
		{
			AddExpectedError(TEXT("VP8 codec is not supported on this platform/configuration. Skipping test."), EAutomationExpectedMessageFlags::MatchType::Exact, 1, false);
			UE_LOGF(LogPixelStreaming2RTC, Warning, "VP8 codec is not supported on this platform/configuration. Skipping test.");
			return true;
		}

		TArray<TSharedRef<IGuardCVarValue>> Guards = {
			MakeShared<TGuardCVarValue<FString>>(UPixelStreaming2PluginSettings::CVarEncoderCodec, UE::PixelStreaming2::GetCVarStringFromEnum(EVideoCodec::VP8)),
			MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCNegotiateCodecs, false)
		};

		// CreateCheckerboardTexture paints a four-quadrant pattern (TL/BR = ColorOne, TR/BL = ColorTwo).
		// Distinct colours per quadrant let us catch stride, row-flip, and channel-swap regressions in the
		// freeze-frame readback path that a solid-colour source would silently pass.
		const int32	 TextureSize = 256;
		const FColor ColorOne(80 /*R*/, 160 /*G*/, 80 /*B*/, 255 /*A*/);
		const FColor ColorTwo(200 /*R*/, 80 /*G*/, 160 /*B*/, 255 /*A*/);

		int32 StreamerPort = TestUtils::NextStreamerPort();
		int32 PlayerPort = TestUtils::NextPlayerPort();

		TSharedPtr<UE::PixelStreaming2Servers::IServer> SignallingServer = CreateSignallingServer(StreamerPort, PlayerPort);

		FString								 StreamerName(FString::Printf(TEXT("MockStreamer%d"), StreamerPort));
		TSharedPtr<IPixelStreaming2Streamer> Streamer = CreateStreamer(StreamerName, StreamerPort);
		TSharedPtr<FMockPlayer>				 Player = CreatePlayer();

		TSharedPtr<IPixelStreaming2InputHandler> InputHandler = Streamer->GetInputHandler().Pin();
		TestNotNull(TEXT("Streamer input handler is valid"), InputHandler.Get());
		const uint8 FreezeFrameId = InputHandler->GetFromStreamerProtocol()->Find(EPixelStreaming2FromStreamerMessage::FreezeFrame)->GetID();

		// Create a known source texture and root it so the GC can't collect it before the
		// freeze-frame render command consumes it.
		UTexture2D* SourceTexture = FImageUtils::CreateCheckerboardTexture(ColorOne, ColorTwo, TextureSize);
		TestNotNull(TEXT("Source UTexture2D was created"), SourceTexture);
		if (!SourceTexture)
		{
			ADD_LATENT_AUTOMATION_COMMAND(FCleanupAllPlayers(SignallingServer, Streamer, { Player }))
			ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
			return false;
		}

		SourceTexture->SRGB = false;
		SourceTexture->Filter = TF_Nearest;
		SourceTexture->UpdateResource();
		SourceTexture->AddToRoot();

		TSharedPtr<bool> bStreamingStarted = MakeShared<bool>(false);
		Streamer->OnStreamingStarted().AddLambda([bStreamingStarted](IPixelStreaming2Streamer*) {
			*(bStreamingStarted.Get()) = true;
		});

		// Reassemble freeze-frame chunks. Each datagram carries: uint8 MessageType, int32 TotalPayloadSize, then the chunk bytes.
		// The same header is repeated for every chunk until TotalPayloadSize bytes have been delivered.
		TSharedPtr<TArray<uint8>> JpegBuffer = MakeShared<TArray<uint8>>();
		TSharedPtr<int32>		  ExpectedJpegSize = MakeShared<int32>(0);
		TSharedPtr<bool>		  bFreezeFrameReceived = MakeShared<bool>(false);

		Player->OnMessageReceived.AddLambda([JpegBuffer, ExpectedJpegSize, bFreezeFrameReceived, FreezeFrameId](const TArray<uint8>& RawBuffer) {
			if (RawBuffer.Num() < static_cast<int32>(sizeof(uint8) + sizeof(int32)))
			{
				return;
			}

			FMemoryReader Ar(RawBuffer);

			uint8 MessageType = 0;
			Ar << MessageType;
			if (MessageType != FreezeFrameId)
			{
				return;
			}

			int32 TotalSize = 0;
			Ar << TotalSize;
			*ExpectedJpegSize.Get() = TotalSize;

			const int32 PayloadSize = static_cast<int32>(Ar.TotalSize() - Ar.Tell());
			if (PayloadSize > 0)
			{
				const int32 WriteOffset = JpegBuffer->AddUninitialized(PayloadSize);
				Ar.Serialize(JpegBuffer->GetData() + WriteOffset, PayloadSize);
			}

			if (TotalSize > 0 && JpegBuffer->Num() >= TotalSize)
			{
				*bFreezeFrameReceived.Get() = true;
			}
		});

		ADD_LATENT_AUTOMATION_COMMAND(FExecuteLambda([Streamer]() { Streamer->StartStreaming(); }))
		ADD_LATENT_AUTOMATION_COMMAND(FCheckLambdaOrTimeout(TEXT("check streaming started"), [bStreamingStarted]() { return *bStreamingStarted.Get(); }, 5.0))
		ADD_LATENT_AUTOMATION_COMMAND(FExecuteLambda([Player, PlayerPort, StreamerName]() { Player->Connect(PlayerPort, StreamerName); }))
		ADD_LATENT_AUTOMATION_COMMAND(FCheckLambdaOrTimeout(TEXT("check player connected"), [Player]() { return Player->IsConnected(); }, 5.0))
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForDataChannelOrTimeout(5.0, Player))

		// Trigger the freeze-frame send. FreezeStream enqueues a render command that reads back
		// the texture data and sends the resulting JPEG over the data channel.
		ADD_LATENT_AUTOMATION_COMMAND(FExecuteLambda([Streamer, SourceTexture]() { Streamer->FreezeStream(SourceTexture); }))

		// Wait for all freeze-frame chunks to be reassembled on the player side.
		ADD_LATENT_AUTOMATION_COMMAND(FCheckLambdaOrTimeout(TEXT("freeze frame fully received"), [bFreezeFrameReceived]() { return *bFreezeFrameReceived.Get(); }, 10.0))

		// Decode the JPEG and compare against the source pixels.
		ADD_LATENT_AUTOMATION_COMMAND(FExecuteLambda([JpegBuffer, ExpectedJpegSize, TextureSize, ColorOne, ColorTwo]() {
			if (JpegBuffer->Num() == 0)
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "No freeze frame JPEG bytes were received.");
				return;
			}

			if (JpegBuffer->Num() != *ExpectedJpegSize.Get())
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Freeze frame JPEG size mismatch: received %d bytes, expected %d.", JpegBuffer->Num(), *ExpectedJpegSize.Get());
				return;
			}

			FImage DecodedImage;
			if (!FImageUtils::DecompressImage(JpegBuffer->GetData(), JpegBuffer->Num(), DecodedImage))
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Failed to parse received freeze frame JPEG (%d bytes).", JpegBuffer->Num());
				return;
			}

			const int32 ActualWidth = static_cast<int32>(DecodedImage.GetWidth());
			const int32 ActualHeight = static_cast<int32>(DecodedImage.GetHeight());
			if (ActualWidth != TextureSize || ActualHeight != TextureSize)
			{
				UE_LOGF(LogPixelStreaming2RTC, Error, "Freeze frame dimensions mismatch. Expected %dx%d, got %dx%d.", TextureSize, TextureSize, ActualWidth, ActualHeight);
				return;
			}

			DecodedImage.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			const FColor* DecodedPixels = DecodedImage.AsBGRA8().GetData();

			// Quality-100 JPEG round-trips a flat colour near-losslessly, but YCbCr DCT introduces some bleed
			// within a few pixels of a sharp colour edge. Skip a band around the quadrant boundaries before
			// comparing.
			const int32 HalfWidth = ActualWidth / 2;
			const int32 HalfHeight = ActualHeight / 2;
			const int32 BoundaryMargin = 8;
			const int	Tolerance = 5;

			int		MaxBDelta = 0;
			int		MaxGDelta = 0;
			int		MaxRDelta = 0;
			int32	FailingPixelCount = 0;
			int32	SampledPixelCount = 0;
			int32	FirstFailX = -1;
			int32	FirstFailY = -1;
			FColor	FirstFailPixel(0, 0, 0, 0);
			FColor	FirstFailExpected(0, 0, 0, 0);

			for (int32 Y = 0; Y < ActualHeight; Y++)
			{
				if (FMath::Abs(Y - HalfHeight) < BoundaryMargin)
				{
					continue;
				}

				for (int32 X = 0; X < ActualWidth; X++)
				{
					if (FMath::Abs(X - HalfWidth) < BoundaryMargin)
					{
						continue;
					}

					const bool	 bLeft = X < HalfWidth;
					const bool	 bTop = Y < HalfHeight;
					const FColor Expected = (bLeft == bTop) ? ColorOne : ColorTwo;

					const FColor& Pixel = DecodedPixels[Y * ActualWidth + X];
					const int	  BDelta = FMath::Abs(static_cast<int>(Expected.B) - static_cast<int>(Pixel.B));
					const int	  GDelta = FMath::Abs(static_cast<int>(Expected.G) - static_cast<int>(Pixel.G));
					const int	  RDelta = FMath::Abs(static_cast<int>(Expected.R) - static_cast<int>(Pixel.R));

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
							FirstFailExpected = Expected;
						}
						++FailingPixelCount;
					}
					++SampledPixelCount;
				}
			}

			if (FailingPixelCount > 0)
			{
				UE_LOGF(LogPixelStreaming2RTC, Error,
					"Freeze frame mismatch: %d/%d sampled pixels exceeded tolerance=%d. First failure at (%d,%d): expected B=%d G=%d R=%d, got B=%d G=%d R=%d. Max per-channel delta: B=%d G=%d R=%d.",
					FailingPixelCount, SampledPixelCount, Tolerance,
					FirstFailX, FirstFailY,
					FirstFailExpected.B, FirstFailExpected.G, FirstFailExpected.R,
					FirstFailPixel.B, FirstFailPixel.G, FirstFailPixel.R,
					MaxBDelta, MaxGDelta, MaxRDelta);
			}
			else
			{
				UE_LOGF(LogPixelStreaming2RTC, Log,
					"Freeze frame validated. Received JPEG size=%d. Max per-channel delta across %d sampled pixels: B=%d G=%d R=%d (tolerance=%d).",
					JpegBuffer->Num(), SampledPixelCount,
					MaxBDelta, MaxGDelta, MaxRDelta, Tolerance);
			}
		}))

		// Release the source texture once we know the streamer is done with it.
		ADD_LATENT_AUTOMATION_COMMAND(FExecuteLambda([SourceTexture]() {
			if (SourceTexture && SourceTexture->IsRooted())
			{
				SourceTexture->RemoveFromRoot();
			}
		}))

		ADD_LATENT_AUTOMATION_COMMAND(FCleanupAllPlayers(SignallingServer, Streamer, { Player }))
		ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
