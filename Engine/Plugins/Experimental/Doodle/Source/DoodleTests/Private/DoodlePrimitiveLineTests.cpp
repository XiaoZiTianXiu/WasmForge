// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleLine.h"

namespace UE::Doodle
{
namespace Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLinesAddTest, "VirtualProduction.Doodle.Primitives.Lines.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLinesAddTest::RunTest(const FString& Parameters)
{
	bool bResult = true;

	FDoodleLines Lines;
	bResult &= TestArrayCounts(this, Lines, 0);

	Lines.AddLine(MakeLine(0));
	Lines.AddLines({ MakeLine(1), MakeLine(2) });

	bResult &= TestArrayCounts(this, Lines, 3);
	bResult &= TestCompareWithKey(this, Lines, Lines.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLinesRemoveTest, "VirtualProduction.Doodle.Primitives.Lines.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLinesRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleLines Lines;
	bResult &= TestArrayCounts(this, Lines, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Lines.AddLine(MakeLine(Key));
	}

	const TArray<FGuid> OriginalIds(Lines.GetPrimitiveIds());
	bResult &= TestArrayCounts(this, Lines, GetInitialCount());
	bResult &= TestCompareWithKey(this, Lines, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Lines.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Lines, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Lines, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleLinesAppendTest, "VirtualProduction.Doodle.Primitives.Lines.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleLinesAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleLines Lines;
	Lines.AddLine(MakeLine(0));
	Lines.AddLine(MakeLine(1));

	FDoodleLines Other;
	Other.AddLine(MakeLine(2));
	Other.AddLine(MakeLine(3));

	bResult &= TestArrayCounts(this, Lines, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Lines.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Lines, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		const TConstArrayView<FVector2f> Points = Lines.GetPoints(Index);
		const int32 Key = ToKey(Points[0]);
		bResult &= TestEqual(*FString::Printf(TEXT("Appended line at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("End at %d matches key %d"), Index, Key), Points[1], FromKey<FVector2f>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Lines.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Lines.GetDrawOrders()[Index], FromKey<uint32>(Key));
	}

	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
