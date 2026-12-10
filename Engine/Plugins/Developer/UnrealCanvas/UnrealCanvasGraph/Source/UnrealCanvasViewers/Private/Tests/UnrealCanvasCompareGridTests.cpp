// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasCompareGrid.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"

/**
 * The grid's column count, which is a function of the SPACE and not of the cell count alone.
 *
 * The first version of this grid fixed columns at the ceiling of the square root, at construction, before
 * any area was known. It passed every structural check -- three cells mounted, one leader, all cells the
 * same size -- and looked wrong on screen for a reason none of those could express: three portraits in a
 * 2444x1142 area came out as a 2x2 with cells 1216x565, each picture letterboxed into about a third of its
 * cell, with an entire empty quadrant. Three columns of 815x1142 draw the same three pictures at more than
 * twice the size.
 *
 * That failure was found by MEASURING the arranged cells and then looking at the picture; the cells being
 * uniform, which is what a tree walk can see, was true the whole time and was not the question. This test
 * is the cheap half of that instrument: the rule is a pure function, so it can be asserted directly rather
 * than through a mounted widget and a window.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasCompareGridColumnsTest, "UnrealCanvas.CompareGrid.Columns", UnrealCanvasTest::Flags)

bool FUnrealCanvasCompareGridColumnsTest::RunTest(const FString&)
{
	// The real numbers off the maximized surface, so this test fails if the case that prompted it regresses.
	const FVector2D Wide(2444.0, 1142.0);

	TestEqual(TEXT("three cells in a wide area go in one row"),
		SUnrealCanvasCompareGrid::ColumnsFor(3, Wide), 3);

	TestEqual(TEXT("two cells side by side"),
		SUnrealCanvasCompareGrid::ColumnsFor(2, Wide), 2);

	/**
	 * Six in a 2.14:1 area go FOUR wide, not three -- and this assertion originally said three, which is
	 * the arithmetic being wrong rather than the rule.
	 *
	 * Four columns over two rows gives 611x571 cells, an aspect of 1.07; the conventional 3x2 gives
	 * 815x571, which is 1.43. The four-wide layout leaves a ragged last row of two, and it is still the
	 * right answer: its cells are nearly square, so whatever the results' own aspects are they lose less
	 * to letterboxing. Worth stating because "3x2 for six" is the layout a person expects, and someone
	 * reading a ragged row later will otherwise take it for a bug.
	 */
	TestEqual(TEXT("six cells go four wide, because those cells are squarer than a 3x2's"),
		SUnrealCanvasCompareGrid::ColumnsFor(6, Wide), 4);

	// A square area is the case the old square-root rule got right, so it must still be right.
	const FVector2D Square(1000.0, 1000.0);
	TestEqual(TEXT("four cells in a square area go 2x2"),
		SUnrealCanvasCompareGrid::ColumnsFor(4, Square), 2);
	TestEqual(TEXT("nine cells in a square area go 3x3"),
		SUnrealCanvasCompareGrid::ColumnsFor(9, Square), 3);

	// A TALL area must not keep the wide answer -- the whole point is that the rule reads the shape.
	const FVector2D Tall(600.0, 2000.0);
	TestTrue(TEXT("three cells in a tall area do not go in one row"),
		SUnrealCanvasCompareGrid::ColumnsFor(3, Tall) < 3);

	// ── Degenerate inputs: a layout pass happens before the panel has a size ──
	TestEqual(TEXT("one cell is one column"), SUnrealCanvasCompareGrid::ColumnsFor(1, Wide), 1);
	TestEqual(TEXT("a zero area still answers at least one"),
		SUnrealCanvasCompareGrid::ColumnsFor(4, FVector2D::ZeroVector), 4);
	TestEqual(TEXT("and no cells does not divide by zero"),
		SUnrealCanvasCompareGrid::ColumnsFor(0, Wide), 1);

	/**
	 * Able to fail: the answer must actually depend on the area.
	 *
	 * Without this, a `ColumnsFor` that ignored its second argument and returned the square-root answer
	 * would satisfy the square cases above and half the wide ones. The comparison is between two shapes
	 * with the same cell count, which is the one thing the old rule could not tell apart.
	 */
	TestNotEqual(TEXT("the same count in two shapes gives two answers"),
		SUnrealCanvasCompareGrid::ColumnsFor(4, Wide), SUnrealCanvasCompareGrid::ColumnsFor(4, Tall));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
