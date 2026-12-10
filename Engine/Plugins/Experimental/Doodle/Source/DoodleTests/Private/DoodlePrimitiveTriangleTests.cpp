// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleTriangle.h"

namespace UE::Doodle
{
namespace Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleTrianglesAddTest, "VirtualProduction.Doodle.Primitives.Triangles.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleTrianglesAddTest::RunTest(const FString& Parameters)
{
	bool bResult = true;

	FDoodleTriangles Triangles;
	bResult &= TestArrayCounts(this, Triangles, 0);

	Triangles.AddTriangle(MakeTriangle(0));
	Triangles.AddTriangles({ MakeTriangle(1), MakeTriangle(2) });

	bResult &= TestArrayCounts(this, Triangles, 3);
	bResult &= TestCompareWithKey(this, Triangles, Triangles.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleTrianglesRemoveTest, "VirtualProduction.Doodle.Primitives.Triangles.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleTrianglesRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleTriangles Triangles;
	bResult &= TestArrayCounts(this, Triangles, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Triangles.AddTriangle(MakeTriangle(Key));
	}

	const TArray<FGuid> OriginalIds(Triangles.GetPrimitiveIds());
	bResult &= TestArrayCounts(this, Triangles, GetInitialCount());
	bResult &= TestCompareWithKey(this, Triangles, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Triangles.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Triangles, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Triangles, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleTrianglesAppendTest, "VirtualProduction.Doodle.Primitives.Triangles.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleTrianglesAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleTriangles Triangles;
	Triangles.AddTriangle(MakeTriangle(0));
	Triangles.AddTriangle(MakeTriangle(1));

	FDoodleTriangles Other;
	Other.AddTriangle(MakeTriangle(2));
	Other.AddTriangle(MakeTriangle(3));

	bResult &= TestArrayCounts(this, Triangles, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Triangles.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Triangles, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	for (int32 Index = 0; Index < Triangles.Num(); ++Index)
	{
		const TConstArrayView<FVector2f> Points = Triangles.GetPoints(Index);
		const int32 Key = Points.Num() > 0 ? ToKey(Points[0]) : Index;
		const FTriangle Triangle = MakeTriangle(Key);

		bResult &= TestEqual(*FString::Printf(TEXT("Appended triangle at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Triangle at %d has 3 points"), Index), Points.Num(), 3);

		const int32 PointNum = FMath::Min(Points.Num(), 3);
		for (int32 PointIndex = 0; PointIndex < PointNum; ++PointIndex)
		{
			bResult &= TestEqual(*FString::Printf(TEXT("Point %d at %d matches key %d"), PointIndex, Index, Key), Points[PointIndex], Triangle.Points[PointIndex]);
		}

		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Triangles.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Triangles.GetDrawOrders()[Index], FromKey<uint32>(Key));
	}
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
