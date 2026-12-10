// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleRectangle.h"

namespace UE::Doodle
{
namespace Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleRectanglesAddTest, "VirtualProduction.Doodle.Primitives.Rectangles.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleRectanglesAddTest::RunTest(const FString& Parameters)
{
	bool bResult = true;

	FDoodleRectangles Rectangles;
	bResult &= TestArrayCounts(this, Rectangles, 0);

	Rectangles.AddRectangle(MakeRectangle(0));
	Rectangles.AddRectangles({ MakeRectangle(1), MakeRectangle(2) });

	bResult &= TestArrayCounts(this, Rectangles, 3);
	bResult &= TestCompareWithKey(this, Rectangles, Rectangles.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleRectanglesRemoveTest, "VirtualProduction.Doodle.Primitives.Rectangles.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleRectanglesRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleRectangles Rectangles;
	bResult &= TestArrayCounts(this, Rectangles, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Rectangles.AddRectangle(MakeRectangle(Key));
	}

	const TArray<FGuid> OriginalIds(Rectangles.GetPrimitiveIds());
	bResult &= TestArrayCounts(this, Rectangles, GetInitialCount());
	bResult &= TestCompareWithKey(this, Rectangles, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Rectangles.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Rectangles, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Rectangles, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleRectanglesAppendTest, "VirtualProduction.Doodle.Primitives.Rectangles.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleRectanglesAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleRectangles Rectangles;
	Rectangles.AddRectangle(MakeRectangle(0));
	Rectangles.AddRectangle(MakeRectangle(1));

	FDoodleRectangles Other;
	Other.AddRectangle(MakeRectangle(2));
	Other.AddRectangle(MakeRectangle(3));

	bResult &= TestArrayCounts(this, Rectangles, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Rectangles.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Rectangles, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	for (int32 Index = 0; Index < Rectangles.Num(); ++Index)
	{
		const int32 Key = ToKey(Rectangles.GetPoints()[Index]);
		const FRectangle Rectangle = MakeRectangle(Key);

		bResult &= TestEqual(*FString::Printf(TEXT("Appended rectangle at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Point at %d matches key %d"), Index, Key), Rectangles.GetPoints()[Index], Rectangle.Point);
		bResult &= TestEqual(*FString::Printf(TEXT("Size at %d matches key %d"), Index, Key), Rectangles.GetSizes()[Index], Rectangle.Size);
		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Rectangles.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Rectangles.GetDrawOrders()[Index], FromKey<uint32>(Key));
	}
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
