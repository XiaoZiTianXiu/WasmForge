// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DoodlePrimitiveTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Primitives/DoodleEllipse.h"

namespace UE::Doodle
{
namespace Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleEllipsesAddTest, "VirtualProduction.Doodle.Primitives.Ellipses.Add", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleEllipsesAddTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleEllipses Ellipses;
	bResult &= TestArrayCounts(this, Ellipses, 0);

	Ellipses.AddEllipse(MakeEllipse(0));
	Ellipses.AddEllipses({ MakeEllipse(1), MakeEllipse(2) });

	bResult &= TestArrayCounts(this, Ellipses, 3);
	bResult &= TestCompareWithKey(this, Ellipses, Ellipses.GetPrimitiveIds(),
		[](int32 Index)
		{
			return Index;
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleEllipsesRemoveTest, "VirtualProduction.Doodle.Primitives.Ellipses.Remove", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleEllipsesRemoveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleEllipses Ellipses;
	bResult &= TestArrayCounts(this, Ellipses, 0);

	for (int32 Key = 0; Key < GetInitialCount(); ++Key)
	{
		Ellipses.AddEllipse(MakeEllipse(Key));
	}

	const TArray<FGuid> OriginalIds(Ellipses.GetPrimitiveIds());
	bResult &= TestArrayCounts(this, Ellipses, GetInitialCount());
	bResult &= TestCompareWithKey(this, Ellipses, OriginalIds,
		[](int32 Index)
		{
			return Index;
		});

	Ellipses.Remove(GetIndicesToRemove());

	bResult &= TestArrayCounts(this, Ellipses, GetRemoveSurvivingIndices().Num());
	bResult &= TestCompareWithKey(this, Ellipses, OriginalIds,
		[RemainingIndices=GetRemoveSurvivingIndices()](int32 Index)
		{
			return RemainingIndices[Index];
		});
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleEllipsesAppendTest, "VirtualProduction.Doodle.Primitives.Ellipses.Append", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleEllipsesAppendTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	FDoodleEllipses Ellipses;
	Ellipses.AddEllipse(MakeEllipse(0));
	Ellipses.AddEllipse(MakeEllipse(1));

	FDoodleEllipses Other;
	Other.AddEllipse(MakeEllipse(2));
	Other.AddEllipse(MakeEllipse(3));

	bResult &= TestArrayCounts(this, Ellipses, 2);
	bResult &= TestArrayCounts(this, Other, 2);

	Ellipses.Append(MoveTemp(Other));

	bResult &= TestArrayCounts(this, Ellipses, 4);
	bResult &= TestArrayCounts(this, Other, 0);

	for (int32 Index = 0; Index < Ellipses.Num(); ++Index)
	{
		const int32 Key = ToKey(Ellipses.GetCenters()[Index]);
		const FEllipse Ellipse = MakeEllipse(Key);

		bResult &= TestEqual(*FString::Printf(TEXT("Appended ellipse at %d keeps insertion order"), Index), Key, Index);
		bResult &= TestEqual(*FString::Printf(TEXT("Center at %d matches key %d"), Index, Key), Ellipses.GetCenters()[Index], Ellipse.Center);
		bResult &= TestEqual(*FString::Printf(TEXT("Radius at %d matches key %d"), Index, Key), Ellipses.GetRadii()[Index], Ellipse.Radius);
		bResult &= TestEqual(*FString::Printf(TEXT("BrushSize at %d matches key %d"), Index, Key), Ellipses.GetBrushSizes()[Index], FromKey<float>(Key));
		bResult &= TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches key %d"), Index, Key), Ellipses.GetDrawOrders()[Index], FromKey<uint32>(Key));
	}
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
