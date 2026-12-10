// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Layout/MarkingMenuGeometry.h"
#include "MarkingMenuTypes.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Widgets/MarkingMenuItemBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometrySlotForOffsetTest, "Editor.MarkingMenus.Geometry.SlotForOffset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometrySlotForOffsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	constexpr float Radius = 24.0f;

	auto ExpectSlot = [this](const TCHAR* InLabel, const FVector2f& InOffset, EMarkingMenuSlot InExpected)
	{
		const TOptional<EMarkingMenuSlot> Result = GetSlotForOffset(InOffset, Radius);
		TestTrue(InLabel, Result.IsSet() && Result.GetValue() == InExpected);
	};
	auto ExpectUnset = [this](const TCHAR* InLabel, const FVector2f& InOffset)
	{
		TestFalse(InLabel, GetSlotForOffset(InOffset, Radius).IsSet());
	};

	ExpectSlot(TEXT("(0,-30) is N"), FVector2f(0.0f, -30.0f), EMarkingMenuSlot::N);
	ExpectSlot(TEXT("(30,0) is E"), FVector2f(30.0f, 0.0f), EMarkingMenuSlot::E);
	ExpectSlot(TEXT("(0,30) is S"), FVector2f(0.0f, 30.0f), EMarkingMenuSlot::S);
	ExpectSlot(TEXT("(-30,0) is W"), FVector2f(-30.0f, 0.0f), EMarkingMenuSlot::W);
	ExpectSlot(TEXT("(30,-30) is NE"), FVector2f(30.0f, -30.0f), EMarkingMenuSlot::NE);
	ExpectSlot(TEXT("(-30,-30) is NW"), FVector2f(-30.0f, -30.0f), EMarkingMenuSlot::NW);
	ExpectSlot(TEXT("(30,30) is SE"), FVector2f(30.0f, 30.0f), EMarkingMenuSlot::SE);
	ExpectSlot(TEXT("(-30,30) is SW"), FVector2f(-30.0f, 30.0f), EMarkingMenuSlot::SW);

	ExpectUnset(TEXT("(10,0) is inside the radius"), FVector2f(10.0f, 0.0f));
	ExpectUnset(TEXT("(0,0) is inside the radius"), FVector2f::ZeroVector);

	const float BelowBoundaryRad = FMath::DegreesToRadians(22.4f);
	const float AboveBoundaryRad = FMath::DegreesToRadians(22.6f);
	ExpectSlot(TEXT("22.4 degrees is E"), FVector2f(30.0f * FMath::Cos(BelowBoundaryRad), -30.0f * FMath::Sin(BelowBoundaryRad)), EMarkingMenuSlot::E);
	ExpectSlot(TEXT("22.6 degrees is NE"), FVector2f(30.0f * FMath::Cos(AboveBoundaryRad), -30.0f * FMath::Sin(AboveBoundaryRad)), EMarkingMenuSlot::NE);

	ExpectSlot(TEXT("exactly on the radius is E"), FVector2f(24.0f, 0.0f), EMarkingMenuSlot::E);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometrySlotDirectionTest, "Editor.MarkingMenus.Geometry.SlotDirection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometrySlotDirectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	constexpr float Tolerance = 1.0e-4f;

	auto ExpectDirection = [this](const TCHAR* InLabel, EMarkingMenuSlot InSlot, const FVector2f& InExpected)
	{
		const FVector2f Direction = GetSlotDirection(InSlot);
		TestTrue(InLabel, Direction.Equals(InExpected, Tolerance));
	};

	ExpectDirection(TEXT("N is (0,-1)"), EMarkingMenuSlot::N, FVector2f(0.0f, -1.0f));
	ExpectDirection(TEXT("S is (0,1)"), EMarkingMenuSlot::S, FVector2f(0.0f, 1.0f));
	ExpectDirection(TEXT("E is (1,0)"), EMarkingMenuSlot::E, FVector2f(1.0f, 0.0f));
	ExpectDirection(TEXT("W is (-1,0)"), EMarkingMenuSlot::W, FVector2f(-1.0f, 0.0f));
	ExpectDirection(TEXT("NE is (0.7071,-0.7071)"), EMarkingMenuSlot::NE, FVector2f(0.7071f, -0.7071f));
	ExpectDirection(TEXT("Overflow is zero"), EMarkingMenuSlot::Overflow, FVector2f::ZeroVector);

	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		const EMarkingMenuSlot Slot = static_cast<EMarkingMenuSlot>(SlotIndex);
		const FVector2f Direction = GetSlotDirection(Slot);
		TestTrue(FString::Printf(TEXT("%s direction has unit length"), LexToString(Slot)), FMath::IsNearlyEqual(Direction.Size(), 1.0f, Tolerance));

		const TOptional<EMarkingMenuSlot> RoundTrip = GetSlotForOffset(Direction * 50.0f, 24.0f);
		TestTrue(FString::Printf(TEXT("%s direction maps back to its slot"), LexToString(Slot)), RoundTrip.IsSet() && RoundTrip.GetValue() == Slot);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometryAutoLayoutOrderTest, "Editor.MarkingMenus.Geometry.AutoLayoutOrder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometryAutoLayoutOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	const EMarkingMenuSlot Expected[] =
	{
		EMarkingMenuSlot::N, EMarkingMenuSlot::E, EMarkingMenuSlot::S, EMarkingMenuSlot::W,
		EMarkingMenuSlot::NE, EMarkingMenuSlot::SE, EMarkingMenuSlot::SW, EMarkingMenuSlot::NW
	};

	const TConstArrayView<EMarkingMenuSlot> Order = GetAutoLayoutOrder();
	if (!TestEqual(TEXT("auto layout has 8 entries"), Order.Num(), static_cast<int32>(UE_ARRAY_COUNT(Expected))))
	{
		return false;
	}

	for (int32 Index = 0; Index < Order.Num(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("auto layout entry %d"), Index), Order[Index] == Expected[Index]);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometryOverflowRowHitTest, "Editor.MarkingMenus.Geometry.OverflowRowHitTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometryOverflowRowHitTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	const float FirstY = MarkingMenuOverflowFirstRowY;
	const float RowHeight = MarkingMenuOverflowRowHeight;
	const float FirstBandTop = FirstY - RowHeight * 0.5f;
	const float PastLastRowY = FirstY + RowHeight * 2.5f;

	TestEqual(TEXT("First Overflow row"), MarkingMenuOverflowFirstRowY, 88.0f);
	TestEqual(TEXT("First band top edge"), GetOverflowRowForOffset(FVector2f(0.0f, FirstBandTop), 3), TOptional<int32>(0));
	TestFalse(TEXT("Above the first band"), GetOverflowRowForOffset(FVector2f(0.0f, FirstBandTop - 0.1f), 3).IsSet());
	TestEqual(TEXT("Second row center"), GetOverflowRowForOffset(FVector2f(0.0f, FirstY + RowHeight), 3), TOptional<int32>(1));
	TestEqual(TEXT("Third row, left edge"), GetOverflowRowForOffset(FVector2f(-MarkingMenuOverflowHalfWidth, FirstY + 2.0f * RowHeight), 3), TOptional<int32>(2));
	TestFalse(TEXT("Past the last row"), GetOverflowRowForOffset(FVector2f(0.0f, PastLastRowY), 3).IsSet());
	TestFalse(TEXT("Too far right"), GetOverflowRowForOffset(FVector2f(MarkingMenuOverflowHalfWidth + 0.1f, FirstY), 3).IsSet());
	TestEqual(TEXT("Row center"), GetOverflowRowCenter(2), FVector2f(0.0f, FirstY + 2.0f * RowHeight));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometrySlotBoxesAreEdgeJustifiedTest, "Editor.MarkingMenus.Geometry.SlotBoxesAreEdgeJustified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometrySlotBoxesAreEdgeJustifiedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	auto ExpectTopLeft = [this](const TCHAR* InLabel, EMarkingMenuSlot InSlot, const FVector2f& InSize, const FVector2f& InExpected)
	{
		TestEqual(InLabel, GetSlotBoxTopLeft(InSlot, InSize), InExpected);
	};

	const FVector2f Size(100.0f, 24.0f);
	ExpectTopLeft(TEXT("N"), EMarkingMenuSlot::N, Size, FVector2f(-50.0f, -68.0f));
	ExpectTopLeft(TEXT("NE"), EMarkingMenuSlot::NE, Size, FVector2f(40.0f, -40.0f));
	ExpectTopLeft(TEXT("E"), EMarkingMenuSlot::E, Size, FVector2f(56.0f, -12.0f));
	ExpectTopLeft(TEXT("SE"), EMarkingMenuSlot::SE, Size, FVector2f(40.0f, 16.0f));
	ExpectTopLeft(TEXT("S"), EMarkingMenuSlot::S, Size, FVector2f(-50.0f, 44.0f));
	ExpectTopLeft(TEXT("SW"), EMarkingMenuSlot::SW, Size, FVector2f(-140.0f, 16.0f));
	ExpectTopLeft(TEXT("W"), EMarkingMenuSlot::W, Size, FVector2f(-156.0f, -12.0f));
	ExpectTopLeft(TEXT("NW"), EMarkingMenuSlot::NW, Size, FVector2f(-140.0f, -40.0f));

	// The inner edge does not move when the box grows, so the right column grows right and the left column grows left.
	const FVector2f WideSize(160.0f, 24.0f);
	ExpectTopLeft(TEXT("Wide NE keeps its inner edge"), EMarkingMenuSlot::NE, WideSize, FVector2f(40.0f, -40.0f));
	ExpectTopLeft(TEXT("Wide W keeps its inner edge"), EMarkingMenuSlot::W, WideSize, FVector2f(-216.0f, -12.0f));

	ExpectTopLeft(TEXT("Overflow"), EMarkingMenuSlot::Overflow, Size, FVector2f::ZeroVector);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometrySlotBoxForOffsetTest, "Editor.MarkingMenus.Geometry.SlotBoxForOffset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometrySlotBoxForOffsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus;

	TArray<FVector2f> Sizes;
	Sizes.Init(FVector2f(100.0f, 24.0f), MarkingMenuRadialSlotCount);
	Sizes[static_cast<int32>(EMarkingMenuSlot::S)] = FVector2f::ZeroVector;

	auto ExpectBox = [this, &Sizes](const TCHAR* InLabel, const FVector2f& InOffset, EMarkingMenuSlot InExpected)
	{
		const TOptional<EMarkingMenuSlot> Result = GetSlotBoxForOffset(InOffset, Sizes);
		TestTrue(InLabel, Result.IsSet() && Result.GetValue() == InExpected);
	};
	auto ExpectNoBox = [this, &Sizes](const TCHAR* InLabel, const FVector2f& InOffset)
	{
		TestFalse(InLabel, GetSlotBoxForOffset(InOffset, Sizes).IsSet());
	};

	ExpectBox(TEXT("(90,-28) is in the NE box"), FVector2f(90.0f, -28.0f), EMarkingMenuSlot::NE);

	// The direction of that offset is E, which is why the box test exists.
	const TOptional<EMarkingMenuSlot> Direction = GetSlotForOffset(FVector2f(90.0f, -28.0f), 24.0f);
	TestTrue(TEXT("(90,-28) points E"), Direction.IsSet() && Direction.GetValue() == EMarkingMenuSlot::E);

	ExpectBox(TEXT("Left edge is inclusive"), FVector2f(56.0f, 0.0f), EMarkingMenuSlot::E);
	ExpectNoBox(TEXT("Just left of the column"), FVector2f(55.9f, 0.0f));
	ExpectNoBox(TEXT("Right edge is exclusive"), FVector2f(156.0f, 0.0f));
	ExpectNoBox(TEXT("Empty S has no box"), FVector2f(0.0f, 56.0f));
	ExpectBox(TEXT("(-90,28) is in the SW box"), FVector2f(-90.0f, 28.0f), EMarkingMenuSlot::SW);

	TArray<FVector2f> EmptySizes;
	EmptySizes.Init(FVector2f::ZeroVector, MarkingMenuRadialSlotCount);
	TestFalse(TEXT("All-zero sizes have no box"), GetSlotBoxForOffset(FVector2f(90.0f, -28.0f), EmptySizes).IsSet());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGeometryItemContentIsCenteredTest, "Editor.MarkingMenus.Geometry.ItemContentIsCentered", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGeometryItemContentIsCenteredTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;

	TestEqual(TEXT("Centered"), GetMarkingMenuItemContentLeft(100.0f, 40.0f, 0.0f), 30.0f);
	TestEqual(TEXT("Centered with room before the arrow"), GetMarkingMenuItemContentLeft(100.0f, 40.0f, 20.0f), 30.0f);
	TestEqual(TEXT("Shifted left to clear the arrow"), GetMarkingMenuItemContentLeft(96.0f, 60.0f, 20.0f), 8.0f);
	TestEqual(TEXT("Centering equals the padding"), GetMarkingMenuItemContentLeft(80.0f, 64.0f, 0.0f), 8.0f);
	TestEqual(TEXT("Narrower than its content, the padding wins"), GetMarkingMenuItemContentLeft(60.0f, 60.0f, 0.0f), 8.0f);
	TestEqual(TEXT("Shifted left just enough to clear the arrow"), GetMarkingMenuItemContentLeft(80.0f, 40.0f, 20.0f), 12.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

