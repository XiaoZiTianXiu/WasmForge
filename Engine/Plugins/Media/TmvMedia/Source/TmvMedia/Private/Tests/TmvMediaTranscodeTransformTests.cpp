// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeTransformLayout.h"
#include "Utils/TmvMediaPathUtils.h"
#include "Utils/TmvMediaTimeUtils.h"

TEST_CLASS(FTmvMediaTranscodeTransformTests, "System.Plugins.TmvMedia.TranscodeTransform")
{
	TEST_METHOD(ZeroSizesTakeTheirNaturalValues)
	{
		using namespace UE::TmvMedia;
		FTmvMediaTranscodeTransform Transform;
		FTranscodeTransformLayout Layout;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(1920, 1080), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(0, 0), Layout.CropOrigin));
		ASSERT_THAT(AreEqual(FIntPoint(1920, 1080), Layout.CropSize));
		ASSERT_THAT(AreEqual(FIntPoint(1920, 1080), Layout.LayerSize));
		ASSERT_THAT(AreEqual(FIntPoint(1920, 1080), Layout.CanvasSize));
		ASSERT_THAT(AreEqual(FIntPoint(0, 0), Layout.BoxOrigin));
		ASSERT_THAT(IsTrue(Layout.Sin == 0.0));
		ASSERT_THAT(IsTrue(Layout.Cos == 1.0));
	}

	TEST_METHOD(QuarterTurnsSwapTheBoxWithExactSineAndCosine)
	{
		using namespace UE::TmvMedia;
		FTmvMediaTranscodeTransform Transform;
		FTranscodeTransformLayout Layout;
		for (const double Degrees : { 90.0, -270.0, 450.0 })
		{
			Transform.RotationDegrees = Degrees;
			ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 32), Layout)));
			ASSERT_THAT(AreEqual(FIntPoint(32, 64), Layout.BoxSize));
			ASSERT_THAT(IsTrue(Layout.Sin == 1.0));
			ASSERT_THAT(IsTrue(Layout.Cos == 0.0));
		}
		Transform.RotationDegrees = -90.0;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 32), Layout)));
		ASSERT_THAT(IsTrue(Layout.Sin == -1.0));
		Transform.RotationDegrees = 180.0;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 32), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(64, 32), Layout.BoxSize));
		ASSERT_THAT(IsTrue(Layout.Cos == -1.0));
	}

	/** The box is sized the way ffmpeg's rotate filter sizes it, so both renderers place the layer identically. */
	TEST_METHOD(FreeRotationBoxMatchesTheRotateFilter)
	{
		using namespace UE::TmvMedia;
		FTmvMediaTranscodeTransform Transform;
		FTranscodeTransformLayout Layout;
		Transform.RotationDegrees = 45.0;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(40, 40), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(57, 57), Layout.BoxSize));
		Transform.RotationDegrees = 30.0;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(1920, 1080), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(2203, 1895), Layout.BoxSize));
	}

	TEST_METHOD(OffsetsPlaceTheLayerAndTruncateTowardZero)
	{
		using namespace UE::TmvMedia;
		FTmvMediaTranscodeTransform Transform;
		Transform.CanvasSize = FIntPoint(30, 30);
		Transform.Offset = FVector2D(-5.7, 3.2);
		FTranscodeTransformLayout Layout;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(10, 10), Layout)));
		// trunc(10 - 5.7) = 4, trunc(10 + 3.2) = 13.
		ASSERT_THAT(AreEqual(FIntPoint(4, 13), Layout.BoxOrigin));
		// Left of the canvas centre, truncation is toward zero too: trunc(10 - 10.5) = 0, not -1.
		Transform.Offset = FVector2D(-10.5, 0.0);
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(10, 10), Layout)));
		ASSERT_THAT(AreEqual(0, Layout.BoxOrigin.X));
	}

	TEST_METHOD(CropIsClampedToTheSource)
	{
		using namespace UE::TmvMedia;
		FTmvMediaTranscodeTransform Transform;
		Transform.CropOrigin = FIntPoint(1900, -5);
		Transform.CropSize = FIntPoint(100, 2000);
		FTranscodeTransformLayout Layout;
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(1920, 1080), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(1900, 0), Layout.CropOrigin));
		ASSERT_THAT(AreEqual(FIntPoint(20, 1080), Layout.CropSize));
	}

	TEST_METHOD(RejectsOversizedAndNonFiniteTransforms)
	{
		using namespace UE::TmvMedia;
		FTranscodeTransformLayout Layout;
		FString Error;
		FTmvMediaTranscodeTransform Transform;
		Transform.CanvasSize = FIntPoint(MaxTransformDimension + 1, 10);
		ASSERT_THAT(IsFalse(ResolveTransformLayout(Transform, FIntPoint(64, 64), Layout, &Error)));
		ASSERT_THAT(IsFalse(Error.IsEmpty()));

		Transform = FTmvMediaTranscodeTransform();
		Transform.LayerSize = FIntPoint(16000, 10000);
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 64), Layout)));
		Transform.RotationDegrees = 45.0;
		ASSERT_THAT(IsFalse(ResolveTransformLayout(Transform, FIntPoint(64, 64), Layout)));

		Transform = FTmvMediaTranscodeTransform();
		Transform.Offset.X = TNumericLimits<double>::Max() * 2.0;
		ASSERT_THAT(IsFalse(ResolveTransformLayout(Transform, FIntPoint(64, 64), Layout)));
		ASSERT_THAT(IsFalse(ResolveTransformLayout(FTmvMediaTranscodeTransform(), FIntPoint(0, 64), Layout)));
	}

	TEST_METHOD(HugeFiniteRotationsAndOffsetsResolve)
	{
		using namespace UE::TmvMedia;
		FTranscodeTransformLayout Layout;
		FTmvMediaTranscodeTransform Transform;
		Transform.RotationDegrees = 90.0 + 360.0 * 1.0e9;	// Past int32 in quarter turns, exact in a double.
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 32), Layout)));
		ASSERT_THAT(AreEqual(FIntPoint(32, 64), Layout.BoxSize, TEXT("Still a quarter turn")));

		Transform = FTmvMediaTranscodeTransform();
		Transform.Offset = FVector2D(3.0e9, -3.0e9);
		ASSERT_THAT(IsTrue(ResolveTransformLayout(Transform, FIntPoint(64, 32), Layout)));
		ASSERT_THAT(IsTrue(Layout.BoxOrigin.X > Layout.CanvasSize.X && Layout.BoxOrigin.Y + Layout.BoxSize.Y < 0, TEXT("Off the canvas")));
	}

	TEST_METHOD(TrimmedRangeIsClampedToTheSource)
	{
		const TRange<FTimespan> Source(FTimespan::Zero(), FTimespan::FromSeconds(10.0));
		FTmvMediaTranscodeJobSettings Settings;
		ASSERT_THAT(IsTrue(Settings.GetTrimmedRange(Source) == Source));

		Settings.bEnableTrim = true;
		Settings.TrimStartSeconds = 2.5;
		Settings.TrimDurationSeconds = 3.0;
		TRange<FTimespan> Trimmed = Settings.GetTrimmedRange(Source);
		ASSERT_THAT(AreEqual(FTimespan::FromSeconds(2.5), Trimmed.GetLowerBoundValue()));
		ASSERT_THAT(AreEqual(FTimespan::FromSeconds(5.5), Trimmed.GetUpperBoundValue()));

		// No duration reads to the end; a window past the end is cut at the end.
		Settings.TrimDurationSeconds = 0.0;
		ASSERT_THAT(AreEqual(FTimespan::FromSeconds(10.0), Settings.GetTrimmedRange(Source).GetUpperBoundValue()));
		Settings.TrimDurationSeconds = 30.0;
		ASSERT_THAT(AreEqual(FTimespan::FromSeconds(10.0), Settings.GetTrimmedRange(Source).GetUpperBoundValue()));

		// A start past the end leaves nothing to read.
		Settings.TrimStartSeconds = 12.0;
		ASSERT_THAT(IsTrue(Settings.GetTrimmedRange(Source).IsEmpty()));
	}

	TEST_METHOD(LowerOutputRateDropsFramesAndHigherRepeatsThem)
	{
		using namespace UE::TmvMedia::TimeUtils;
		const double SourceFrame = 1.0 / 24.0;
		int32 First = 0;
		int32 End = 0;

		// 24 -> 12: every other source frame carries an output frame.
		TArray<int32> Counts;
		for (int32 Frame = 0; Frame < 6; ++Frame)
		{
			GetOutputFrameRange(FFrameRate(12, 1), Frame * SourceFrame, SourceFrame, 0.0, First, End);
			Counts.Add(End - First);
		}
		ASSERT_THAT(IsTrue(Counts == TArray<int32>({ 1, 0, 1, 0, 1, 0 })));

		// 24 -> 48: each source frame is shown twice, with contiguous indices.
		GetOutputFrameRange(FFrameRate(48, 1), 3 * SourceFrame, SourceFrame, 0.0, First, End);
		ASSERT_THAT(AreEqual(6, First));
		ASSERT_THAT(AreEqual(8, End));
	}

	TEST_METHOD(ResamplingKeepsTheFramesFfmpegKeeps)
	{
		using namespace UE::TmvMedia::TimeUtils;
		// 30 -> 24 and 30 -> 50, the source frame each output frame takes, as ffmpeg's fps filter gives them.
		const auto SourceFor = [](const FFrameRate& OutputRate, int32 OutputCount)
		{
			TArray<int32> Sources;
			Sources.Init(INDEX_NONE, OutputCount);
			const double SourceFrame = 1.0 / 30.0;
			for (int32 Frame = 0; Frame < 30; ++Frame)
			{
				int32 First = 0;
				int32 End = 0;
				GetOutputFrameRange(OutputRate, Frame * SourceFrame, SourceFrame, 0.0, First, End);
				for (int32 Output = First; Output < FMath::Min(End, OutputCount); ++Output)
				{
					Sources[Output] = Frame;
				}
			}
			return Sources;
		};
		ASSERT_THAT(IsTrue(SourceFor(FFrameRate(24, 1), 8) == TArray<int32>({ 0, 1, 3, 4, 5, 6, 8, 9 })));
		ASSERT_THAT(IsTrue(SourceFor(FFrameRate(50, 1), 10) == TArray<int32>({ 0, 0, 1, 2, 2, 3, 3, 4, 5, 5 })));
	}

	TEST_METHOD(ResamplingTicksRoundedSampleTimesStillPicksHalfUp)
	{
		using namespace UE::TmvMedia::TimeUtils;
		// 24 -> 12 puts every boundary on a half. Sample times and durations as the player reports them, in whole
		// ticks, still give each output frame the even source frame, as exact times do.
		const double TickDuration = FTimespan(ETimespan::TicksPerSecond / 24).GetTotalSeconds();
		for (int32 Frame = 0; Frame < 24; ++Frame)
		{
			int32 First = 0;
			int32 End = 0;
			GetOutputFrameRange(FFrameRate(12, 1), FTimespan::FromSeconds(Frame / 24.0).GetTotalSeconds(), TickDuration, 1.0, First, End);
			ASSERT_THAT(AreEqual(Frame % 2 == 0 ? 1 : 0, End - First));
			if (End > First)
			{
				ASSERT_THAT(AreEqual(Frame / 2, First));
			}
		}
	}

	TEST_METHOD(LastSourceFrameFillsTheOutputToItsEnd)
	{
		using namespace UE::TmvMedia::TimeUtils;
		int32 First = 0;
		int32 End = 0;
		// 2 s of 25 fps in a 30 fps output: 60 frames, the last source frame carries the tail.
		const double SourceFrame = 1.0 / 25.0;
		GetOutputFrameRange(FFrameRate(30, 1), 49 * SourceFrame, SourceFrame, 2.0, First, End);
		ASSERT_THAT(AreEqual(59, First));
		ASSERT_THAT(AreEqual(60, End));
		// Never past the output's frame count.
		GetOutputFrameRange(FFrameRate(30, 1), 3.0, SourceFrame, 2.0, First, End);
		ASSERT_THAT(AreEqual(60, End));
	}

	TEST_METHOD(FramePatternPicksOneStream)
	{
		using namespace UE::TmvMedia::PathUtils;
		FString Prefix;
		FString Suffix;
		ASSERT_THAT(IsTrue(SplitFramePattern(TEXT("Beauty.%04d.png"), Prefix, Suffix)));
		ASSERT_THAT(AreEqual(FString(TEXT("Beauty.")), Prefix));
		ASSERT_THAT(AreEqual(FString(TEXT(".png")), Suffix));
		ASSERT_THAT(IsTrue(MatchesFramePattern(TEXT("Beauty.0012.png"), Prefix, Suffix)));
		ASSERT_THAT(IsTrue(MatchesFramePattern(TEXT("beauty.12345.PNG"), Prefix, Suffix)));
		ASSERT_THAT(IsFalse(MatchesFramePattern(TEXT("Depth.0012.png"), Prefix, Suffix)));
		ASSERT_THAT(IsFalse(MatchesFramePattern(TEXT("Beauty.00a2.png"), Prefix, Suffix)));
		ASSERT_THAT(IsFalse(MatchesFramePattern(TEXT("Beauty..png"), Prefix, Suffix)));
		ASSERT_THAT(IsFalse(SplitFramePattern(TEXT("frame_0001.png"), Prefix, Suffix)));
		ASSERT_THAT(IsFalse(SplitFramePattern(TEXT("frame_%s.png"), Prefix, Suffix)));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
