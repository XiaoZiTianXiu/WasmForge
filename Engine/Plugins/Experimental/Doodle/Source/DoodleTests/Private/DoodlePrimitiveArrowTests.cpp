// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleArrow.h"

namespace UE::Doodle
{
namespace Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleArrowsAddTest, "VirtualProduction.Doodle.Primitives.Arrows.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleArrowsAddTest::RunTest(const FString& Parameters)
{
	bool bResult = true;

	FDoodleArrows Arrows;
	bResult &= TestArrayCounts(this, Arrows, 0);

	Arrows.AddArrow(MakeArrow(0));
	Arrows.AddArrows({ MakeArrow(1), MakeArrow(2) });

	bResult &= TestArrayCounts(this, Arrows, 3);
	bResult &= TestCompareWithKey(this, Arrows, Arrows.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleArrowsRemoveTest, "VirtualProduction.Doodle.Primitives.Arrows.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleArrowsRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleArrows Arrows;
	bResult &= TestArrayCounts(this, Arrows, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Arrows.AddArrow(MakeArrow(Key));
	}

	const TArray<FGuid> OriginalIds(Arrows.GetPrimitiveIds());

	bResult &= TestArrayCounts(this, Arrows, GetInitialCount());
	bResult &= TestCompareWithKey(this, Arrows, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Arrows.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Arrows, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Arrows, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleArrowsAppendTest, "VirtualProduction.Doodle.Primitives.Arrows.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleArrowsAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleArrows Arrows;
	Arrows.AddArrow(MakeArrow(0));
	Arrows.AddArrow(MakeArrow(1));

	FDoodleArrows Other;
	Other.AddArrow(MakeArrow(2));
	Other.AddArrow(MakeArrow(3));

	bResult &= TestArrayCounts(this, Arrows, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Arrows.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Arrows, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	for (int32 Index = 0; Index < Arrows.Num(); ++Index)
	{
		const TConstArrayView<FVector2f> Points = Arrows.GetPoints(Index);
		const int32 Key = ToKey(Points[0]);
		const FArrow Arrow = MakeArrow(Key);

		bResult &= TestEqual(*FString::Printf(TEXT("Appended arrow at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Start at %d matches key %d"), Index, Key), Points[0], Arrow.Start);
		bResult &= TestEqual(*FString::Printf(TEXT("End at %d matches key %d"), Index, Key), Points[1], Arrow.End);
		bResult &= TestEqual(*FString::Printf(TEXT("Properties at %d match key %d"), Index, Key), Arrows.GetProperties()[Index], Arrow.Properties);
		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Arrows.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Arrows.GetDrawOrders()[Index], FromKey<uint32>(Key));
	}
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
