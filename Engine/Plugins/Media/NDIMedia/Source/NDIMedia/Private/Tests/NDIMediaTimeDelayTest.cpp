// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AutomationCommon.h"
#include "Tests/NDIMediaTestPlayback.h"

/**
 * Checks that Time Delay delays the displayed frame by that much, with and without Just-In-Time Rendering.
 *
 * A fake source sends numbered frames at a fixed rate. The test reads the frame number back from the media texture and
 * measures how long ago that frame was delivered.
 */
namespace UE::NDIMedia::TimeDelay::Tests
{
	using namespace UE::NDIMedia::Tests;

	/** The frame number is drawn as one black or white block per bit, most significant first. */
	constexpr int32 NumBits = 6;
	constexpr int32 BitWidth = 16;
	constexpr int32 Width = NumBits * BitWidth;
	constexpr int32 Height = 16;

	/** 64 frames at 30 fps take 2.1 s to come around, longer than the buffer holds, so a frame number is never ambiguous. */
	constexpr int32 NumFrames = 1 << NumBits;
	constexpr double FrameInterval = 1.0 / 30.0;

	/** 32 frames hold 1.07 s at 30 fps, enough for twice the delay, so a delay applied twice shows instead of being capped. */
	constexpr int32 NumVideoFrameBuffers = 32;
	constexpr double TimeDelay = 0.5;

	/** Covers the frame interval, a render frame or two of latency, and the gap between the game and platform clocks. */
	constexpr double Tolerance = 0.1;

	/** Time for the buffer to fill past the delay before measuring. */
	constexpr float SettleSeconds = 2.0f;
	constexpr int32 NumMeasurements = 30;
	constexpr float TimeoutSeconds = 10.0f;

	TArray<uint8> BuildNumberedFrame(int32 InNumber)
	{
		TArray<uint8> Frame;
		Frame.SetNumUninitialized(Width * Height * 4);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const int32 Bit = NumBits - 1 - X / BitWidth;
				const uint8 Level = ((InNumber >> Bit) & 1) ? 0xFF : 0x00;
				uint8* Pixel = Frame.GetData() + (Y * Width + X) * 4;
				Pixel[0] = Level;
				Pixel[1] = Level;
				Pixel[2] = Level;
				Pixel[3] = 0xFF;
			}
		}
		return Frame;
	}

	/** Returns the frame number in the output, or INDEX_NONE if the output is not a numbered frame. */
	int32 ReadFrameNumber(const TArray<FLinearColor>& InPixels, const FIntPoint& InSize)
	{
		if (InSize != FIntPoint(Width, Height) || InPixels.Num() != Width * Height)
		{
			return INDEX_NONE;
		}

		int32 Number = 0;
		for (int32 Index = 0; Index < NumBits; ++Index)
		{
			const FLinearColor& Pixel = InPixels[(Height / 2) * Width + Index * BitWidth + BitWidth / 2];
			Number = (Number << 1) | (Pixel.GetLuminance() > 0.5f ? 1 : 0);
		}
		return Number;
	}

	/** A playback and the age of each displayed frame measured so far. */
	struct FRun
	{
		FPlayback Playback;
		TArray<double> Ages;
	};

	/** Reads the displayed frame number back. Returns false if the output is not a numbered frame yet. */
	bool ReadDisplayedFrame(FRun& InRun, int32& OutNumber)
	{
		TArray<FLinearColor> Pixels;
		FIntPoint Size = FIntPoint::ZeroValue;
		OutNumber = ReadBack(InRun.Playback.MediaTexture.Get(), Pixels, Size) ? ReadFrameNumber(Pixels, Size) : INDEX_NONE;
		return OutNumber != INDEX_NONE && InRun.Playback.Source.GetDeliveryTime(OutNumber) > 0.0;
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FNDIMediaTimeDelayTest, "System.Plugins.NDIMedia.Player.TimeDelay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FNDIMediaTimeDelayTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const TCHAR* Rendering : { TEXT("JITR"), TEXT("NoJITR") })
	{
		OutBeautifiedNames.Add(Rendering);
		OutTestCommands.Add(Rendering);
	}
}

bool FNDIMediaTimeDelayTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Tests;
	using namespace UE::NDIMedia::TimeDelay::Tests;

	const bool bJustInTimeRendering = Parameters == TEXT("JITR");

	const TSharedRef<FRun> Run = MakeShared<FRun>();
	FFakeSource& Source = Run->Playback.Source;
	TArray<TArray<uint8>> Frames;
	for (int32 Number = 0; Number < NumFrames; ++Number)
	{
		Frames.Add(BuildNumberedFrame(Number));
	}
	Source.SetFrames(MoveTemp(Frames));
	Source.FourCC = NDIlib_FourCC_video_type_BGRA;
	Source.Width = Width;
	Source.Height = Height;
	Source.Stride = Width * 4;
	Source.FrameInterval = FrameInterval;

	const EOpenResult OpenResult = OpenFakeSource(*this, Run->Playback, [bJustInTimeRendering](UNDIMediaSource& InMediaSource)
	{
		InMediaSource.bRenderJIT = bJustInTimeRendering;
		InMediaSource.bUseTimeSynchronization = false;
		InMediaSource.TimeDelay = TimeDelay;
		InMediaSource.MaxNumVideoFrameBuffer = NumVideoFrameBuffers;
	});
	if (OpenResult != EOpenResult::Opened)
	{
		return OpenResult == EOpenResult::Skipped;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run]()
		{
			int32 Number = INDEX_NONE;
			return ReadDisplayedFrame(*Run, Number);
		},
		[this]()
		{
			AddError(TEXT("The media texture never showed a numbered frame."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(SettleSeconds));

	// One measurement per engine tick.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Run]()
		{
			int32 Number = INDEX_NONE;
			if (ReadDisplayedFrame(*Run, Number))
			{
				Run->Ages.Add(FPlatformTime::Seconds() - Run->Playback.Source.GetDeliveryTime(Number));
			}
			return Run->Ages.Num() >= NumMeasurements;
		},
		[this]()
		{
			AddError(TEXT("Timed out measuring the age of the displayed frames."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run]()
	{
		if (Run->Ages.Num() >= NumMeasurements)
		{
			Run->Ages.Sort();
			const double MedianAge = Run->Ages[Run->Ages.Num() / 2];
			AddInfo(FString::Printf(TEXT("Displayed frames are %.3f s old (median of %d) with a Time Delay of %.3f s."), MedianAge, Run->Ages.Num(), TimeDelay));
			TestTrue(FString::Printf(TEXT("Displayed frames are %.3f s old, within %.3f s of the %.3f s Time Delay"), MedianAge, Tolerance, TimeDelay),
				FMath::Abs(MedianAge - TimeDelay) <= Tolerance);
		}
		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
