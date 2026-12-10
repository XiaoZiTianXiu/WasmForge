// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphImageOperators.h"
#include "ImagePixelData.h"
#include "Math/Float16Color.h"
#include "Math/NumericLimits.h"
#include "Math/RandomStream.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace UE::MovieGraph::ImageOperatorTests
{
	/** A one-row float image whose red channel holds InValues. Green and blue hold other values, and alpha is InAlpha. */
	static TImagePixelData<FLinearColor> MakeRow(const TArray<float>& InValues, const float InAlpha = 1.f)
	{
		TArray64<FLinearColor> Pixels;
		for (const float Value : InValues)
		{
			Pixels.Add(FLinearColor(Value, 7.f, -3.f, InAlpha));
		}
		return TImagePixelData<FLinearColor>(FIntPoint(InValues.Num(), 1), MoveTemp(Pixels));
	}

	static void Apply(const TArray<TObjectPtr<UMovieGraphImageOperator>>& InOperators, FImagePixelData* InOutImage)
	{
		for (const FMovieGraphImageOperation& Operation : UE::MovieGraph::MakeImageOperations(InOperators))
		{
			Operation(InOutImage);
		}
	}

	static UMovieGraphImageOperator_Remap* MakeRemap(const EMovieGraphRemapRange InRange, const EMovieGraphRemapCountedValues InCountedValues)
	{
		UMovieGraphImageOperator_Remap* Remap = NewObject<UMovieGraphImageOperator_Remap>(GetTransientPackage());
		Remap->Range = InRange;
		Remap->CountedValues = InCountedValues;
		return Remap;
	}

	/** Channel To Gray of red, Reciprocal, then Remap of the 1st to 98th percentile of values above zero: depth with near white. */
	static TArray<TObjectPtr<UMovieGraphImageOperator>> MakeDepthNormalization()
	{
		UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::AboveZero);
		return { NewObject<UMovieGraphImageOperator_ChannelToGray>(GetTransientPackage()), NewObject<UMovieGraphImageOperator_Reciprocal>(GetTransientPackage()), Remap };
	}

	/**
	 * MakeDepthNormalization's result, computed by sorting rather than by selection: reciprocal depth, clipped to its 1st and 98th
	 * percentiles over the pixels with depth and mapped to 0-1. A pixel without depth (zero or less, or not finite) is 0.
	 */
	static TArray<float> NormalizeDepthBySorting(const TArray<float>& InDepth)
	{
		TArray<float> Values;
		TArray<float> WithDepth;
		for (const float Depth : InDepth)
		{
			const float Value = Depth > 0.f ? 1.0f / Depth : Depth;
			Values.Add(FMath::IsFinite(Value) ? Value : 0.f);
			if (Values.Last() > 0.f)
			{
				WithDepth.Add(Values.Last());
			}
		}

		TArray<float> Normalized;
		Normalized.Init(0.f, InDepth.Num());
		const int64 Count = WithDepth.Num();
		if (Count < 2)
		{
			return Normalized;
		}

		const int64 LowIndex = FMath::Clamp<int64>(FMath::FloorToInt64(1.f / 100.f * Count), 0, Count - 1);
		const int64 HighIndex = FMath::Clamp<int64>(FMath::CeilToInt64(98.f / 100.f * Count) - 1, LowIndex, Count - 1);
		std::sort(WithDepth.GetData(), WithDepth.GetData() + Count);
		const float Low = WithDepth[LowIndex];
		float High = FMath::Max(WithDepth[HighIndex], Low + UE_SMALL_NUMBER);
		if (High <= Low)
		{
			High = std::nextafter(Low, TNumericLimits<float>::Max());
		}
		const float InvRange = 1.0f / (High - Low);
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			if (Values[Index] > 0.f)
			{
				Normalized[Index] = (FMath::Clamp(Values[Index], Low, High) - Low) * InvRange;
			}
		}
		return Normalized;
	}

	/** Remap of InValues between two percentiles (0-100) of every finite value, computed by sorting. Values that aren't finite are 0. */
	static TArray<float> RemapBySorting(const TArray<float>& InValues, const float InLowPercentile, const float InHighPercentile)
	{
		TArray<float> Finite;
		for (const float Value : InValues)
		{
			if (FMath::IsFinite(Value))
			{
				Finite.Add(Value);
			}
		}

		TArray<float> Mapped;
		Mapped.Init(0.f, InValues.Num());
		const int64 Count = Finite.Num();
		if (Count < 2)
		{
			return Mapped;
		}

		const int64 LowIndex = FMath::Clamp<int64>(FMath::FloorToInt64(FMath::Min(InLowPercentile, InHighPercentile) / 100.f * Count), 0, Count - 1);
		const int64 HighIndex = FMath::Clamp<int64>(FMath::CeilToInt64(FMath::Max(InLowPercentile, InHighPercentile) / 100.f * Count) - 1, LowIndex, Count - 1);
		std::sort(Finite.GetData(), Finite.GetData() + Count);
		const float Low = Finite[LowIndex];
		float High = FMath::Max(Finite[HighIndex], Low + UE_SMALL_NUMBER);
		if (High <= Low)
		{
			High = std::nextafter(Low, TNumericLimits<float>::Max());
		}
		const float InvRange = 1.0f / (High - Low);
		const bool bInvert = InHighPercentile < InLowPercentile;
		for (int32 Index = 0; Index < InValues.Num(); ++Index)
		{
			if (FMath::IsFinite(InValues[Index]))
			{
				const float Clamped = FMath::Clamp(InValues[Index], Low, High);
				Mapped[Index] = (bInvert ? High - Clamped : Clamped - Low) * InvRange;
			}
		}
		return Mapped;
	}

	static bool IsGray(const FLinearColor& InPixel, const float InExpected)
	{
		return FMath::IsNearlyEqual(InPixel.R, InExpected, 1e-5f) && InPixel.G == InPixel.R && InPixel.B == InPixel.R && InPixel.A == 1.f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorChannelToGrayTest, "MovieRenderPipeline.Graph.ImageOperators.ChannelToGray",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorChannelToGrayTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> Row = MakeRow({ 5.f });
	UMovieGraphImageOperator_ChannelToGray* Gray = NewObject<UMovieGraphImageOperator_ChannelToGray>(GetTransientPackage());
	Gray->Channel = EMovieGraphImageChannel::Green;
	Apply({ Gray }, &Row);
	TestEqual(TEXT("Green is copied into red, green and blue, and alpha is kept"), Row.Pixels[0], FLinearColor(7.f, 7.f, 7.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorReciprocalTest, "MovieRenderPipeline.Graph.ImageOperators.Reciprocal",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorReciprocalTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> Row = MakeRow({ 4.f, 0.f, std::numeric_limits<float>::infinity() });
	Apply({ NewObject<UMovieGraphImageOperator_Reciprocal>(GetTransientPackage()) }, &Row);
	TestEqual(TEXT("Values above zero become their reciprocal, others and alpha are kept"), Row.Pixels[0], FLinearColor(0.25f, 1.f / 7.f, -3.f, 1.f));
	TestEqual(TEXT("Zero is kept"), Row.Pixels[1].R, 0.f);
	TestEqual(TEXT("Infinity becomes 0"), Row.Pixels[2].R, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorKeepAlphaTest, "MovieRenderPipeline.Graph.ImageOperators.KeepAlpha",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorKeepAlphaTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> Row = MakeRow({ 0.f, 100.f, 200.f, 400.f }, 0.5f);
	Apply(MakeDepthNormalization(), &Row);
	TestEqual(TEXT("A pixel that isn't counted keeps its alpha"), Row.Pixels[0].A, 0.5f);
	TestEqual(TEXT("A mapped pixel keeps its alpha"), Row.Pixels[1].A, 0.5f);

	TImagePixelData<FLinearColor> NoRange = MakeRow({ 0.f, 3.f }, 0.25f);
	Apply({ MakeRemap(EMovieGraphRemapRange::MinMax, EMovieGraphRemapCountedValues::AboveZero) }, &NoRange);
	TestEqual(TEXT("Without a range, pixels keep their alpha"), NoRange.Pixels[1], FLinearColor(0.f, 0.f, 0.f, 0.25f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapPercentilesTest, "MovieRenderPipeline.Graph.ImageOperators.RemapClipsToPercentiles",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapPercentilesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TArray<float> Values;
	for (int32 Value = 1; Value <= 100; ++Value)
	{
		Values.Add(static_cast<float>(Value));
	}
	TImagePixelData<FLinearColor> Row = MakeRow(Values);
	Apply({ MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::Finite) }, &Row);

	// The 1st and 98th percentiles of 1..100 are 2 and 98: values outside them clamp.
	TestEqual(TEXT("Below the low percentile is 0"), Row.Pixels[0].R, 0.f);
	TestEqual(TEXT("The low percentile is 0"), Row.Pixels[1].R, 0.f);
	TestTrue(TEXT("Halfway is 0.5"), FMath::IsNearlyEqual(Row.Pixels[49].R, 0.5f, 1e-5f));
	TestTrue(TEXT("The high percentile is 1"), FMath::IsNearlyEqual(Row.Pixels[97].R, 1.f, 1e-5f));
	TestTrue(TEXT("Above the high percentile is 1"), FMath::IsNearlyEqual(Row.Pixels[99].R, 1.f, 1e-5f));
	TestTrue(TEXT("Green and blue are mapped with the same range"), FMath::IsNearlyEqual(Row.Pixels[0].G, 5.f / 96.f, 1e-5f) && Row.Pixels[0].B == 0.f);
	TestEqual(TEXT("Alpha is kept"), Row.Pixels[0].A, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapMinMaxAndFixedTest, "MovieRenderPipeline.Graph.ImageOperators.RemapMinMaxAndFixed",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapMinMaxAndFixedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> MinMax = MakeRow({ 2.f, 4.f, 6.f });
	Apply({ MakeRemap(EMovieGraphRemapRange::MinMax, EMovieGraphRemapCountedValues::Finite) }, &MinMax);
	TestTrue(TEXT("Min to Max maps the lowest to 0, the middle to 0.5 and the highest to 1"),
		MinMax.Pixels[0].R == 0.f && FMath::IsNearlyEqual(MinMax.Pixels[1].R, 0.5f, 1e-5f) && FMath::IsNearlyEqual(MinMax.Pixels[2].R, 1.f, 1e-5f));

	TImagePixelData<FLinearColor> Fixed = MakeRow({ -5.f, 2.f, 15.f });
	UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Fixed, EMovieGraphRemapCountedValues::Finite);
	Remap->RangeMin = 0.f;
	Remap->RangeMax = 10.f;
	Apply({ Remap }, &Fixed);
	TestTrue(TEXT("A fixed range clamps and maps"),
		Fixed.Pixels[0].R == 0.f && FMath::IsNearlyEqual(Fixed.Pixels[1].R, 0.2f, 1e-5f) && FMath::IsNearlyEqual(Fixed.Pixels[2].R, 1.f, 1e-5f));

	TImagePixelData<FLinearColor> NotFinite = MakeRow({ 2.f });
	Remap->RangeMax = std::numeric_limits<float>::infinity();
	Apply({ Remap }, &NotFinite);
	TestEqual(TEXT("A fixed range that isn't finite maps every pixel to 0"), NotFinite.Pixels[0], FLinearColor(0.f, 0.f, 0.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapInvertedTest, "MovieRenderPipeline.Graph.ImageOperators.RemapInvertedRange",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapInvertedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> Fixed = MakeRow({ -5.f, 2.f, 15.f });
	UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Fixed, EMovieGraphRemapCountedValues::Finite);
	Remap->RangeMin = 10.f;
	Remap->RangeMax = 0.f;
	Apply({ Remap }, &Fixed);
	TestTrue(TEXT("A fixed range from high to low maps Range Min to 0 and Range Max to 1"),
		Fixed.Pixels[0].R == 1.f && FMath::IsNearlyEqual(Fixed.Pixels[1].R, 0.8f, 1e-5f) && Fixed.Pixels[2].R == 0.f);

	TArray<float> Values;
	for (int32 Value = 1; Value <= 100; ++Value)
	{
		Values.Add(static_cast<float>(Value));
	}
	TImagePixelData<FLinearColor> Percentiles = MakeRow(Values);
	UMovieGraphImageOperator_Remap* Inverted = MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::Finite);
	Inverted->LowPercentile = 98.f;
	Inverted->HighPercentile = 1.f;
	Apply({ Inverted }, &Percentiles);
	TestTrue(TEXT("Percentiles from high to low map the 98th to 0 and the 1st to 1"),
		FMath::IsNearlyEqual(Percentiles.Pixels[1].R, 1.f, 1e-5f) && Percentiles.Pixels[97].R == 0.f && FMath::IsNearlyEqual(Percentiles.Pixels[49].R, 0.5f, 1e-5f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapWideRangeTest, "MovieRenderPipeline.Graph.ImageOperators.RemapWideRange",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapWideRangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	// The range's width, twice the largest float, overflows a float.
	TImagePixelData<FLinearColor> Row = MakeRow({ -TNumericLimits<float>::Max(), 0.f, TNumericLimits<float>::Max() });
	UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Fixed, EMovieGraphRemapCountedValues::Finite);
	Remap->RangeMin = -TNumericLimits<float>::Max();
	Remap->RangeMax = TNumericLimits<float>::Max();
	Apply({ Remap }, &Row);
	TestEqual(TEXT("The lowest float is 0"), Row.Pixels[0].R, 0.f);
	TestEqual(TEXT("Zero is 0.5"), Row.Pixels[1].R, 0.5f);
	TestEqual(TEXT("The largest float is 1"), Row.Pixels[2].R, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapEmptyRangeTest, "MovieRenderPipeline.Graph.ImageOperators.RemapEmptyRange",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapEmptyRangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	// 99 pixels at 5 and one at 10: both percentiles are 5, a value whose precision UE_SMALL_NUMBER is below.
	TArray<float> Values;
	Values.Init(5.f, 99);
	Values.Add(10.f);
	TImagePixelData<FLinearColor> Row = MakeRow(Values);
	Apply({ MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::Finite) }, &Row);
	TestEqual(TEXT("The shared percentile value is 0, not NaN"), Row.Pixels[0].R, 0.f);
	TestEqual(TEXT("Above the range is 1, not NaN"), Row.Pixels[99].R, 1.f);

	// No float is above the largest, so the range can only widen downwards.
	TImagePixelData<FLinearColor> Largest = MakeRow({ 1.f, TNumericLimits<float>::Max() });
	UMovieGraphImageOperator_Remap* AtLargest = MakeRemap(EMovieGraphRemapRange::Fixed, EMovieGraphRemapCountedValues::Finite);
	AtLargest->RangeMin = TNumericLimits<float>::Max();
	AtLargest->RangeMax = TNumericLimits<float>::Max();
	Apply({ AtLargest }, &Largest);
	TestTrue(TEXT("A range of only the largest float maps it to 1 and lower values to 0, not NaN"), Largest.Pixels[0].R == 0.f && Largest.Pixels[1].R == 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapCountedValuesTest, "MovieRenderPipeline.Graph.ImageOperators.RemapCountsOnlyFiniteValues",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapCountedValuesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	// Infinity in most pixels must not become the range's top, which would turn every finite pixel black.
	const float Infinity = std::numeric_limits<float>::infinity();
	TImagePixelData<FLinearColor> Row = MakeRow({ 1.f, 2.f, Infinity, Infinity, Infinity, std::numeric_limits<float>::quiet_NaN() });
	UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::Finite);
	Remap->LowPercentile = 0.f;
	Remap->HighPercentile = 100.f;
	Apply({ Remap }, &Row);
	TestEqual(TEXT("The lowest finite value is 0"), Row.Pixels[0].R, 0.f);
	TestTrue(TEXT("The highest finite value is 1"), FMath::IsNearlyEqual(Row.Pixels[1].R, 1.f, 1e-5f));
	TestEqual(TEXT("Infinity isn't counted and is 0"), Row.Pixels[2], FLinearColor(0.f, 0.f, 0.f, 1.f));
	TestEqual(TEXT("Not a number isn't counted and is 0"), Row.Pixels[5], FLinearColor(0.f, 0.f, 0.f, 1.f));

	TImagePixelData<FLinearColor> OneAboveZero = MakeRow({ 0.f, -1.f, 3.f });
	Apply({ MakeRemap(EMovieGraphRemapRange::MinMax, EMovieGraphRemapCountedValues::AboveZero) }, &OneAboveZero);
	TestEqual(TEXT("With fewer than two counted values, every pixel is 0"), OneAboveZero.Pixels[2], FLinearColor(0.f, 0.f, 0.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorDepthNormalizationTest, "MovieRenderPipeline.Graph.ImageOperators.DepthNormalization",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorDepthNormalizationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TImagePixelData<FLinearColor> Row = MakeRow({ 0.f, 100.f, 200.f, 400.f, -5.f });
	Apply(MakeDepthNormalization(), &Row);

	// Reciprocals 0.01, 0.005 and 0.0025 span the range, so near (100) is white and far (400) black.
	TestTrue(TEXT("No depth is black"), IsGray(Row.Pixels[0], 0.f));
	TestTrue(TEXT("Nearest is white"), IsGray(Row.Pixels[1], 1.f));
	TestTrue(TEXT("Middle is in between"), IsGray(Row.Pixels[2], 1.f / 3.f));
	TestTrue(TEXT("Farthest is black"), IsGray(Row.Pixels[3], 0.f));
	TestTrue(TEXT("A negative depth is black"), IsGray(Row.Pixels[4], 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorDepthNormalizationSortedTest, "MovieRenderPipeline.Graph.ImageOperators.DepthNormalizationMatchesSortedReference",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorDepthNormalizationSortedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	// Depths of a scene: mostly in a room, some without depth, some sky, and values that aren't finite. The image is large enough to be
	// split into many parallel batches.
	FRandomStream Random(1234);
	TArray<float> Depth;
	for (int32 Index = 0; Index < 500 * 1000 + 123; ++Index)
	{
		const float Kind = Random.FRand();
		if (Kind < 0.05f)
		{
			Depth.Add(0.f);
		}
		else if (Kind < 0.07f)
		{
			Depth.Add(-Random.FRandRange(1.f, 100.f));
		}
		else if (Kind < 0.2f)
		{
			Depth.Add(1.0e13f);
		}
		else if (Kind < 0.21f)
		{
			Depth.Add((Index % 2 == 1) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN());
		}
		else
		{
			Depth.Add(Random.FRandRange(50.f, 5000.f));
		}
	}

	TImagePixelData<FLinearColor> Image = MakeRow(Depth);
	Apply(MakeDepthNormalization(), &Image);
	const TArray<float> Expected = NormalizeDepthBySorting(Depth);
	int32 Mismatches = 0;
	for (int32 Index = 0; Index < Depth.Num(); ++Index)
	{
		const FLinearColor& Pixel = Image.Pixels[Index];
		if (Pixel.R != Expected[Index] || Pixel.G != Pixel.R || Pixel.B != Pixel.R || Pixel.A != 1.f)
		{
			++Mismatches;
		}
	}
	TestEqual(TEXT("Every pixel matches the sorted reference exactly"), Mismatches, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorRemapPercentilesSortedTest, "MovieRenderPipeline.Graph.ImageOperators.RemapPercentilesMatchSorting",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorRemapPercentilesSortedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	// Negative and positive values, both zeros, repeats and values that aren't finite, so that the selection meets every kind of float.
	FRandomStream Random(42);
	TArray<float> Values;
	for (int32 Index = 0; Index < 200 * 1000; ++Index)
	{
		const float Kind = Random.FRand();
		if (Kind < 0.02f)
		{
			Values.Add((Index % 2 == 1) ? 0.f : -0.f);
		}
		else if (Kind < 0.04f)
		{
			Values.Add((Index % 2 == 1) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN());
		}
		else if (Kind < 0.1f)
		{
			Values.Add(static_cast<float>(Random.RandRange(-3, 3)));
		}
		else
		{
			Values.Add(Random.FRandRange(-1000.f, 1000.f) * Random.FRand() * Random.FRand());
		}
	}

	const FVector2f Percentiles[] = { { 1.f, 98.f }, { 0.f, 100.f }, { 25.f, 75.f }, { 98.f, 1.f }, { 50.f, 50.f } };
	for (const FVector2f& Pair : Percentiles)
	{
		TImagePixelData<FLinearColor> Row = MakeRow(Values);
		UMovieGraphImageOperator_Remap* Remap = MakeRemap(EMovieGraphRemapRange::Percentiles, EMovieGraphRemapCountedValues::Finite);
		Remap->LowPercentile = Pair.X;
		Remap->HighPercentile = Pair.Y;
		Apply({ Remap }, &Row);
		const TArray<float> Expected = RemapBySorting(Values, Pair.X, Pair.Y);
		int32 Mismatches = 0;
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			if (Row.Pixels[Index].R != Expected[Index])
			{
				++Mismatches;
			}
		}
		TestEqual(FString::Printf(TEXT("Percentiles %g to %g match sorting exactly"), Pair.X, Pair.Y), Mismatches, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorHalfFloatTest, "MovieRenderPipeline.Graph.ImageOperators.HalfFloat",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorHalfFloatTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TArray64<FFloat16Color> Pixels = { FFloat16Color(FLinearColor(100.f, 0.f, 0.f, 1.f)), FFloat16Color(FLinearColor(400.f, 0.f, 0.f, 1.f)) };
	TImagePixelData<FFloat16Color> Row(FIntPoint(2, 1), MoveTemp(Pixels));
	Apply(MakeDepthNormalization(), &Row);
	TestTrue(TEXT("Near is white"), IsGray(Row.Pixels[0].GetFloats(), 1.f));
	TestTrue(TEXT("Far is black"), IsGray(Row.Pixels[1].GetFloats(), 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorEightBitTest, "MovieRenderPipeline.Graph.ImageOperators.EightBitIsUnchanged",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorEightBitTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	TArray64<FColor> Pixels = { FColor(10, 20, 30, 255), FColor(200, 100, 50, 255) };
	TImagePixelData<FColor> Row(FIntPoint(2, 1), MoveTemp(Pixels));
	// The warning is logged once per run, so an earlier test or render may have used it up.
	AddExpectedMessage(TEXT("need more than 8 bits per channel"), EAutomationExpectedMessageFlags::Contains, -1);
	Apply(MakeDepthNormalization(), &Row);
	TestTrue(TEXT("8-bit pixels are unchanged"), Row.Pixels[0] == FColor(10, 20, 30, 255) && Row.Pixels[1] == FColor(200, 100, 50, 255));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorMakeOperationsTest, "MovieRenderPipeline.Graph.ImageOperators.MakeOperationsSkipsEmptyEntries",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorMakeOperationsTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UMovieGraphImageOperator>> Operators = { nullptr, NewObject<UMovieGraphImageOperator_Reciprocal>(GetTransientPackage()) };
	TestEqual(TEXT("An empty entry makes no operation"), UE::MovieGraph::MakeImageOperations(Operators).Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphImageOperatorOutputsTest, "MovieRenderPipeline.Graph.ImageOperators.OutputsThatApplyOperations",
	(EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter));

bool FMovieGraphImageOperatorOutputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::ImageOperatorTests;
	UE::MovieGraph::FMovieGraphSampleState SampleState;
	SampleState.ImageOperations = UE::MovieGraph::MakeImageOperations(MakeDepthNormalization());
	constexpr bool bStoresFloats = true;

	TArray<FPixelPreProcessor> IntegerOutput;
	UE::MovieGraph::AddImageOperations(SampleState, !bStoresFloats, IntegerOutput);
	TArray<FPixelPreProcessor> FloatOutput;
	UE::MovieGraph::AddImageOperations(SampleState, bStoresFloats, FloatOutput);
	TestEqual(TEXT("By default, outputs that store integers apply every operation"), IntegerOutput.Num(), 3);
	TestEqual(TEXT("By default, outputs that store floats apply none"), FloatOutput.Num(), 0);

	SampleState.ImageOperatorOutputs = EMovieGraphImageOperatorOutputs::AllOutputs;
	UE::MovieGraph::AddImageOperations(SampleState, bStoresFloats, FloatOutput);
	TestEqual(TEXT("With All Outputs, outputs that store floats apply every operation"), FloatOutput.Num(), 3);

	TImagePixelData<FLinearColor> Row = MakeRow({ 100.f, 400.f });
	for (FPixelPreProcessor& Operation : FloatOutput)
	{
		Operation(&Row);
	}
	TestTrue(TEXT("The added operations run in order"), IsGray(Row.Pixels[0], 1.f) && IsGray(Row.Pixels[1], 0.f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
