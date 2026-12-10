// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Geometry/DoodleGeoSmoothing.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/NotNull.h"

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{
/** A fixed scatter of random points to test */
TConstArrayView<FVector2f> GetSmoothingTestPoints(int32 InPointCount)
{
	static const FVector2f Points[] =
		{
			FVector2f(12.4f, 71.2f),
			FVector2f(38.9f, 05.7f),
			FVector2f(63.1f, 88.4f),
			FVector2f(04.6f, 42.3f),
			FVector2f(91.7f, 19.8f),
			FVector2f(27.3f, 66.5f),
			FVector2f(55.8f, 33.1f),
			FVector2f(80.2f, 77.9f),
			FVector2f(16.9f, 09.4f),
			FVector2f(48.5f, 95.6f),
			FVector2f(72.6f, 24.7f),
			FVector2f(02.1f, 58.3f),
			FVector2f(86.4f, 46.9f),
			FVector2f(33.7f, 81.5f),
			FVector2f(59.2f, 12.6f),
			FVector2f(95.3f, 63.8f),
			FVector2f(21.5f, 37.4f),
			FVector2f(44.8f, 74.1f),
			FVector2f(68.3f, 02.9f),
			FVector2f(09.7f, 89.2f),
			FVector2f(51.4f, 55.3f),
			FVector2f(77.1f, 30.6f),
			FVector2f(25.6f, 97.8f),
			FVector2f(40.3f, 17.2f),
		};
	check(InPointCount <= UE_ARRAY_COUNT(Points));
	return TConstArrayView<FVector2f>(Points, InPointCount);
}

/** Runs one smoothing pass, keeping the output for the unchanged points */
void SmoothPointsOnce(TConstArrayView<FVector2f> InPoints, int32 InCachedPointCount, TArray<FVector2f>& InOutPoints)
{
	SmoothPoints(InPoints, InCachedPointCount, MakeArrayView(&InOutPoints, 1));
}

bool TestPointsEqual(TNotNull<FAutomationTestBase*> InTest, const FString& InWhat, TConstArrayView<FVector2f> InActual, TConstArrayView<FVector2f> InExpected)
{
	if (InActual.Num() != InExpected.Num())
	{
		InTest->AddError(FString::Printf(TEXT("%s: expected %d points, got %d"), *InWhat, InExpected.Num(), InActual.Num()));
		return false;
	}

	// Point tests here need to be exact to the bit.
	constexpr float Tolerance = 0.f;

	for (int32 PointIndex = 0; PointIndex < InExpected.Num(); ++PointIndex)
	{
		if (!InActual[PointIndex].Equals(InExpected[PointIndex], Tolerance))
		{
			InTest->AddError(FString::Printf(TEXT("%s: point at index %d expected (%f, %f), got (%f, %f)")
				, *InWhat
				, PointIndex
				, InExpected[PointIndex].X, InExpected[PointIndex].Y
				, InActual[PointIndex].X, InActual[PointIndex].Y));
			return false;
		}
	}
	return true;
}

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleSmoothPointsBasicTest, "VirtualProduction.Doodle.SmoothPoints.Basic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleSmoothPointsBasicTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	// Too few points to cut a corner
	{
		const FVector2f Points[] =
			{
				FVector2f(3.f, 7.f)
			};

		TArray<FVector2f> Out;
		Private::SmoothPointsOnce(Points, 0, Out);
		bResult &= Private::TestPointsEqual(this, TEXT("One point"), Out, Points);

		// Point from previous pass has to go
		Private::SmoothPointsOnce(TConstArrayView<FVector2f>(), 0, Out);
		bResult &= TestEqual(TEXT("No points"), Out.Num(), 0);
	}

	// A single segment has no corner to cut, so both of its points come out untouched
	{
		const FVector2f Points[] =
			{
				FVector2f(0.f, 0.f),
				FVector2f(4.f, 0.f)
			};

		TArray<FVector2f> Out;
		Private::SmoothPointsOnce(Points, 0, Out);
		bResult &= Private::TestPointsEqual(this, TEXT("Two points"), Out, Points);

		// Resuming with every point unchanged passes both through as well
		Private::SmoothPointsOnce(Points, UE_ARRAY_COUNT(Points), Out);
		bResult &= Private::TestPointsEqual(this, TEXT("Two points resumed"), Out, Points);
	}

	// The one corner becomes two points and the end points are kept
	{
		const FVector2f Points[] = 
			{ 
				FVector2f(0.f, 0.f),
				FVector2f(4.f, 0.f),
				FVector2f(4.f, 4.f) 
			};

		TArray<FVector2f> Out;
		Private::SmoothPointsOnce(Points, 0, Out);

		const FVector2f Expected[] =
			{
				Points[0],
				FMath::Lerp(Points[1], Points[0], 0.25f),
				FMath::Lerp(Points[1], Points[2], 0.25f),
				Points[2],
			};

		bResult &= Private::TestPointsEqual(this, TEXT("Three points"), Out, Expected);
	}

	// Too many unchanged points falls back to a full pass
	{
		const TConstArrayView<FVector2f> Points = Private::GetSmoothingTestPoints(5);

		TArray<FVector2f> Full;
		Private::SmoothPointsOnce(Points, 0, Full);

		TArray<FVector2f> Out;
		Private::SmoothPointsOnce(Points, 99, Out);
		bResult &= Private::TestPointsEqual(this, TEXT("Unchanged points past an empty output"), Out, Full);

		// The output is shorter than the unchanged count claims
		TArray<FVector2f> Stale;
		Private::SmoothPointsOnce(Points.Left(3), 0, Stale);
		Private::SmoothPointsOnce(Points, 99, Stale);
		bResult &= Private::TestPointsEqual(this, TEXT("Unchanged points past a stale output"), Stale, Full);

		// The same over two passes
		TArray<TArray<FVector2f>> StalePasses;
		StalePasses.SetNum(2);
		SmoothPoints(Points.Left(3), 0, StalePasses);
		SmoothPoints(Points, 99, StalePasses);

		TArray<TArray<FVector2f>> FullPasses;
		FullPasses.SetNum(2);
		SmoothPoints(Points, 0, FullPasses);
		bResult &= Private::TestPointsEqual(this, TEXT("Unchanged points past a stale output, over two passes"), StalePasses.Last(), FullPasses.Last());
	}

	// Two points per interior point, plus the two that are kept
	for (int32 PointCount = 2; PointCount <= 12; ++PointCount)
	{
		const TConstArrayView<FVector2f> Points = Private::GetSmoothingTestPoints(PointCount);

		TArray<FVector2f> Out;
		Private::SmoothPointsOnce(Points, 0, Out);

		bResult &= TestEqual(*FString::Printf(TEXT("Output count for %d points"), PointCount), Out.Num(), 2 * (PointCount - 1));
	}

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleSmoothPointsIncrementalTest, "VirtualProduction.Doodle.SmoothPoints.Incremental", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleSmoothPointsIncrementalTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	const TConstArrayView<FVector2f> AllPoints = Private::GetSmoothingTestPoints(24);

	// A mouse move appends one point, but nothing stops a caller from batching several before a rebuild
	for (int32 AppendCount = 1; AppendCount <= 3; ++AppendCount)
	{
		for (int32 PassCount = 1; PassCount <= 3; ++PassCount)
		{
			// Kept across the whole sweep, so every step resumes from what the step before it left behind
			TArray<TArray<FVector2f>> Incremental;
			Incremental.SetNum(PassCount);

			for (int32 PointCount = 2; PointCount <= AllPoints.Num(); PointCount += AppendCount)
			{
				const TConstArrayView<FVector2f> Points = AllPoints.Left(PointCount);

				SmoothPoints(Points, PointCount - AppendCount, Incremental);

				TArray<TArray<FVector2f>> Full;
				Full.SetNum(PassCount);
				SmoothPoints(Points, 0, Full);

				bResult &= Private::TestPointsEqual(this
					, *FString::Printf(TEXT("%d passes over %d points, %d appended"), PassCount, PointCount, AppendCount)
					, Incremental.Last()
					, Full.Last());
			}
		}
	}

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleSmoothPointsReuseTest, "VirtualProduction.Doodle.SmoothPoints.Reuse", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleSmoothPointsReuseTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	constexpr int32 PassCount = 2;

	// The second stroke shares no leading point with the first and is shorter, so anything left over shows up
	const TConstArrayView<FVector2f> FirstStroke = Private::GetSmoothingTestPoints(16);
	const TConstArrayView<FVector2f> SecondStroke = Private::GetSmoothingTestPoints(24).Right(6);

	auto SweepStroke = [](TConstArrayView<FVector2f> InStroke, TArrayView<TArray<FVector2f>> InOutResults)
		{
			for (int32 PointCount = 2; PointCount <= InStroke.Num(); ++PointCount)
			{
				SmoothPoints(InStroke.Left(PointCount), PointCount - 1, InOutResults);
			}
		};

	TArray<TArray<FVector2f>> Expected;
	Expected.SetNum(PassCount);
	SmoothPoints(SecondStroke, 0, Expected);

	constexpr bool ResetOptions[] = { false, true };
	for (bool bResetBetweenStrokes : ResetOptions)
	{
		TArray<TArray<FVector2f>> Reused;
		Reused.SetNum(PassCount);

		SweepStroke(FirstStroke, Reused);

		if (bResetBetweenStrokes)
		{
			for (TArray<FVector2f>& PassOutput : Reused)
			{
				PassOutput.Reset();
			}
		}

		SweepStroke(SecondStroke, Reused);

		bResult &= Private::TestPointsEqual(this
			, bResetBetweenStrokes ? TEXT("Second stroke after reset") : TEXT("Second stroke without reset")
			, Reused.Last()
			, Expected.Last());
	}

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleSmoothPointsValuesTest, "VirtualProduction.Doodle.SmoothPoints.Values", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleSmoothPointsValuesTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	const TConstArrayView<FVector2f> AllPoints = Private::GetSmoothingTestPoints(24);

	TArray<float> AllValues;
	for (const FVector2f& Point : AllPoints)
	{
		AllValues.Add(Point.X);
	}

	// Values smoothed incrementally match the points smoothed in full
	for (int32 PassCount = 1; PassCount <= 3; ++PassCount)
	{
		TArray<TArray<float>> IncrementalValues;
		IncrementalValues.SetNum(PassCount);

		for (int32 PointCount = 2; PointCount <= AllPoints.Num(); ++PointCount)
		{
			TArray<TArray<FVector2f>> SmoothedPoints;
			SmoothedPoints.SetNum(PassCount);
			SmoothPoints(AllPoints.Left(PointCount), 0, SmoothedPoints);

			SmoothPointScalars(TConstArrayView<float>(AllValues).Left(PointCount), PointCount - 1, IncrementalValues);

			const TArray<FVector2f>& Points = SmoothedPoints.Last();
			const TArray<float>& Values = IncrementalValues.Last();

			bool bValuesFollowPoints = Points.Num() == Values.Num();
			for (int32 Index = 0; bValuesFollowPoints && Index < Points.Num(); ++Index)
			{
				bValuesFollowPoints = FMath::IsNearlyEqual(Points[Index].X, Values[Index], 1e-4f);
			}

			bResult &= TestTrue(*FString::Printf(TEXT("%d passes over %d values follow their points"), PassCount, PointCount), bValuesFollowPoints);
		}
	}

	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
