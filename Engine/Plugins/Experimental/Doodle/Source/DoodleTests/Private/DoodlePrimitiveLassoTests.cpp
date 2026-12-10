// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleLasso.h"

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{

/** Whether the lasso at the given index has no stroke scales */
bool IsAtBrushSize(const FDoodleLassos& InLassos, int32 InIndex)
{
	return InLassos.GetStrokeScales(InIndex).IsEmpty();
}

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLassosAddTest, "VirtualProduction.Doodle.Primitives.Lassos.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLassosAddTest::RunTest(const FString& Parameters)
{
	bool bResult = true;

	FDoodleLassos Lassos;
	bResult &= TestArrayCounts(this, Lassos, 0);

	Lassos.AddLasso(MakeLasso(0));
	Lassos.AddLassos({ MakeLasso(1), MakeLasso(2) });

	bResult &= TestArrayCounts(this, Lassos, 3);
	bResult &= TestCompareWithKey(this, Lassos, Lassos.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});

	// Points added without stroke scales are at the brush size
	FLasso LassoWithoutStrokeScales = MakeLasso(4);
	LassoWithoutStrokeScales.Stroke.Scales.Empty();
	const int32 IndexWithoutStrokeScales = Lassos.AddLasso(MoveTemp(LassoWithoutStrokeScales));

	bResult &= TestArrayCounts(this, Lassos, 4);
	bResult &= TestTrue(TEXT("Lasso added without stroke scales is at its brush size"), Private::IsAtBrushSize(Lassos, IndexWithoutStrokeScales));
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLassosRemoveTest, "VirtualProduction.Doodle.Primitives.Lassos.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLassosRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleLassos Lassos;
	bResult &= TestArrayCounts(this, Lassos, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Lassos.AddLasso(MakeLasso(Key));
	}

	const TArray<FGuid> OriginalIds(Lassos.GetPrimitiveIds());
	bResult &= TestArrayCounts(this, Lassos, GetInitialCount());
	bResult &= TestCompareWithKey(this, Lassos, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Lassos.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Lassos, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Lassos, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLassosAppendTest, "VirtualProduction.Doodle.Primitives.Lassos.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLassosAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleLassos Lassos;
	Lassos.AddLasso(MakeLasso(0));
	Lassos.AddLasso(MakeLasso(1));

	FDoodleLassos Other;
	Other.AddLasso(MakeLasso(2));
	Other.AddLasso(MakeLasso(3));

	bResult &= TestArrayCounts(this, Lassos, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Lassos.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Lassos, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	int32 RunningStart = 0;
	for (int32 Index = 0; Index < Lassos.Num(); ++Index)
	{
		const TConstArrayView<FVector2f> Points = Lassos.GetPoints(Index);
		const int32 Key = Points.Num() > 0 ? ToKey(Points[0]) : Index;
		const FLasso Lasso = MakeLasso(Key);

		bResult &= TestEqual(*FString::Printf(TEXT("Appended lasso at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Rebased point range start at %d"), Index), Lassos.GetPointRanges()[Index], RunningStart);
		bResult &= TestEqual(*FString::Printf(TEXT("Point count at %d matches key %d"), Index, Key), Points.Num(), Lasso.Stroke.Points.Num());

		const int32 PointNum = FMath::Min(Points.Num(), Lasso.Stroke.Points.Num());
		for (int32 PointIndex = 0; PointIndex < PointNum; ++PointIndex)
		{
			bResult &= TestEqual(*FString::Printf(TEXT("Point %d at %d matches key %d"), PointIndex, Index, Key), Points[PointIndex], Lasso.Stroke.Points[PointIndex]);
		}

		const TConstArrayView<float> StrokeScales = Lassos.GetStrokeScales(Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Stroke scale count at %d matches key %d"), Index, Key), StrokeScales.Num(), Lasso.Stroke.Scales.Num());

		const int32 StrokeScaleNum = FMath::Min(StrokeScales.Num(), Lasso.Stroke.Scales.Num());
		for (int32 StrokeScaleIndex = 0; StrokeScaleIndex < StrokeScaleNum; ++StrokeScaleIndex)
		{
			bResult &= TestEqual(*FString::Printf(TEXT("Stroke scale %d at %d matches key %d"), StrokeScaleIndex, Index, Key), StrokeScales[StrokeScaleIndex], Lasso.Stroke.Scales[StrokeScaleIndex]);
		}

		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Lassos.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Lassos.GetDrawOrders()[Index], FromKey<uint32>(Key));

		RunningStart += Points.Num();
	}
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLassosSetPointsTest, "VirtualProduction.Doodle.Primitives.Lassos.SetPoints", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLassosSetPointsTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleLassos Lassos;
	Lassos.AddLassos({ MakeLasso(0), MakeLasso(1), MakeLasso(2) });

	// The lasso in the middle starts at its brush size throughout, between two with stroke scales
	const TArray<FVector2f> NewPoints = { FVector2f(1.f, 2.f), FVector2f(3.f, 4.f), FVector2f(5.f, 6.f) };
	const TArray<float> NewStrokeScales = { 0.25f, 0.5f, 0.75f };

	Lassos.SetPoints(1, NewPoints, NewStrokeScales);
	bResult &= TestArrayCounts(this, Lassos, 3);
	bResult &= TestTrue(TEXT("Set points replace the points of the lasso"), TArray<FVector2f>(Lassos.GetPoints(1)) == NewPoints);
	bResult &= TestTrue(TEXT("Set stroke scales replace the stroke scales of the lasso"), TArray<float>(Lassos.GetStrokeScales(1)) == NewStrokeScales);

	Lassos.SetPoints(1, NewPoints);
	bResult &= TestArrayCounts(this, Lassos, 3);
	bResult &= TestTrue(TEXT("Points set without stroke scales are at the brush size"), Private::IsAtBrushSize(Lassos, 1));

	// Setting the original back restores every lasso
	const FLasso OriginalLasso = MakeLasso(1);
	Lassos.SetPoints(1, OriginalLasso.Stroke.Points, OriginalLasso.Stroke.Scales);
	bResult &= TestCompareWithKey(this, Lassos, Lassos.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});

	// Setting a lasso's own points and scales leaves it unchanged
	Lassos.SetPoints(0, Lassos.GetPoints(0), Lassos.GetStrokeScales(0));
	bResult &= TestCompareWithKey(this, Lassos, Lassos.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLassosAddPointTest, "VirtualProduction.Doodle.Primitives.Lassos.AddPoint", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLassosAddPointTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	// The lasso in the middle is at its brush size throughout, between two with stroke scales
	FDoodleLassos Lassos;
	Lassos.AddLassos({ MakeLasso(0), MakeLasso(1), MakeLasso(2) });
	const int32 PointCount = Lassos.GetPoints(1).Num();

	Lassos.AddPoint(1, FVector2f(7.f, 8.f));
	Lassos.AddPoint(1, FVector2f(9.f, 10.f), 1.f);
	bResult &= TestEqual(TEXT("Added points append to the lasso"), Lassos.GetPoints(1).Num(), PointCount + 2);
	bResult &= TestTrue(TEXT("Points added at the brush size keep the lasso without stroke scales"), Private::IsAtBrushSize(Lassos, 1));

	Lassos.AddPoint(1, FVector2f(11.f, 12.f), 2.f);
	const TConstArrayView<float> StrokeScales = Lassos.GetStrokeScales(1);
	if (TestEqual(TEXT("A point at another scale gives the lasso a stroke scale per point"), StrokeScales.Num(), PointCount + 3))
	{
		bool bEarlierPointsAtBrushSize = true;
		for (int32 PointIndex = 0; PointIndex < PointCount + 2; ++PointIndex)
		{
			bEarlierPointsAtBrushSize &= StrokeScales[PointIndex] == 1.f;
		}
		bResult &= TestTrue(TEXT("The points before it stay at the brush size"), bEarlierPointsAtBrushSize);
		bResult &= TestEqual(TEXT("The point keeps its stroke scale"), StrokeScales.Last(), 2.f);
	}
	else
	{
		bResult = false;
	}

	Lassos.AddPoint(0, FVector2f(13.f, 14.f));
	const TConstArrayView<float> FirstStrokeScales = Lassos.GetStrokeScales(0);
	if (TestFalse(TEXT("A lasso with stroke scales keeps them as a point is added"), FirstStrokeScales.IsEmpty()))
	{
		bResult &= TestEqual(TEXT("A point added to a lasso with stroke scales without one is at the brush size"), FirstStrokeScales.Last(), 1.f);
	}
	else
	{
		bResult = false;
	}

	// The lasso past both kept its points and stroke scales
	const FLasso LastLasso = MakeLasso(2);
	bResult &= TestArrayCounts(this, Lassos, 3);
	bResult &= TestTrue(TEXT("The lasso past both keeps its points"), TArray<FVector2f>(Lassos.GetPoints(2)) == LastLasso.Stroke.Points);
	bResult &= TestTrue(TEXT("The lasso past both keeps its stroke scales"), TArray<float>(Lassos.GetStrokeScales(2)) == LastLasso.Stroke.Scales);
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
