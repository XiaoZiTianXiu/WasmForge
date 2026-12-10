// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "NavigationPath.h"
#include "NavigationData.h"

#define LOCTEXT_NAMESPACE "NavigationTest"

namespace FNavigationPathTest
{

//----------------------------------------------------------------------//
// FNavigationPath: IsValid requires bIsReady, >1 points, and bUpToDate
//----------------------------------------------------------------------//
struct FPath_ValidityContract : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		// New path: bUpToDate=true, bIsReady=false, no points -> not valid
		AITEST_FALSE("Empty path should not be valid", Path.IsValid());
		AITEST_TRUE("New path should be up to date", Path.IsUpToDate());
		AITEST_FALSE("New path should not be ready", Path.IsReady());

		// Add points but still not ready
		Path.GetPathPoints().Add(FNavPathPoint(FVector(0.0, 0.0, 0.0)));
		Path.GetPathPoints().Add(FNavPathPoint(FVector(100.0, 0.0, 0.0)));
		AITEST_FALSE("Path with points but not marked ready should not be valid",
			Path.IsValid());

		// Mark ready -> now valid
		Path.MarkReady();
		AITEST_TRUE("Path with points and marked ready should be valid",
			Path.IsValid());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_ValidityContract, "System.Navigation.Path.ValidityContract");

//----------------------------------------------------------------------//
// FNavigationPath: invalidation clears bUpToDate
//----------------------------------------------------------------------//
struct FPath_Invalidation : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;
		Path.GetPathPoints().Add(FNavPathPoint(FVector(0.0, 0.0, 0.0)));
		Path.GetPathPoints().Add(FNavPathPoint(FVector(100.0, 0.0, 0.0)));
		Path.MarkReady();
		AITEST_TRUE("Path should be valid before invalidation", Path.IsValid());

		Path.Invalidate();
		AITEST_FALSE("Path should not be valid after Invalidate()",
			Path.IsValid());
		AITEST_FALSE("Path should not be up to date after Invalidate()",
			Path.IsUpToDate());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_Invalidation, "System.Navigation.Path.Invalidation");

//----------------------------------------------------------------------//
// FNavigationPath: path points
//----------------------------------------------------------------------//
struct FPath_AddPoints : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		TArray<FNavPathPoint>& Points = Path.GetPathPoints();
		Points.Add(FNavPathPoint(FVector(0.0, 0.0, 0.0)));
		Points.Add(FNavPathPoint(FVector(100.0, 0.0, 0.0)));
		Points.Add(FNavPathPoint(FVector(100.0, 100.0, 0.0)));

		AITEST_EQUAL("Path should have 3 points",
			Path.GetPathPoints().Num(), 3);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_AddPoints, "System.Navigation.Path.AddPoints");

//----------------------------------------------------------------------//
// FNavigationPath: GetLength on straight line
//----------------------------------------------------------------------//
struct FPath_LengthStraightLine : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		TArray<FNavPathPoint>& Points = Path.GetPathPoints();
		Points.Add(FNavPathPoint(FVector(0.0, 0.0, 0.0)));
		Points.Add(FNavPathPoint(FVector(100.0, 0.0, 0.0)));

		const double Length = Path.GetLength();

		AITEST_TRUE("Straight-line path length should be ~100",
			FMath::IsNearlyEqual(Length, 100.0, 0.1));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_LengthStraightLine, "System.Navigation.Path.LengthStraightLine");

//----------------------------------------------------------------------//
// FNavigationPath: GetLength with multiple segments
//----------------------------------------------------------------------//
struct FPath_LengthMultiSegment : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		TArray<FNavPathPoint>& Points = Path.GetPathPoints();
		Points.Add(FNavPathPoint(FVector(0.0, 0.0, 0.0)));
		Points.Add(FNavPathPoint(FVector(100.0, 0.0, 0.0)));
		Points.Add(FNavPathPoint(FVector(100.0, 100.0, 0.0)));

		const double Length = Path.GetLength();
		// Two segments of 100 each = 200
		AITEST_TRUE("Two-segment path length should be ~200",
			FMath::IsNearlyEqual(Length, 200.0, 0.1));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_LengthMultiSegment, "System.Navigation.Path.LengthMultiSegment");

//----------------------------------------------------------------------//
// FNavigationPath: empty path has zero length
//----------------------------------------------------------------------//
struct FPath_EmptyLength : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		const double Length = Path.GetLength();
		AITEST_TRUE("Empty path should have zero length",
			FMath::IsNearlyEqual(Length, 0.0, 0.01));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_EmptyLength, "System.Navigation.Path.EmptyLength");

//----------------------------------------------------------------------//
// FNavigationPath: single-point path has zero length
//----------------------------------------------------------------------//
struct FPath_SinglePointLength : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;
		Path.GetPathPoints().Add(FNavPathPoint(FVector(50.0, 50.0, 0.0)));

		const double Length = Path.GetLength();
		AITEST_TRUE("Single-point path should have zero length",
			FMath::IsNearlyEqual(Length, 0.0, 0.01));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_SinglePointLength, "System.Navigation.Path.SinglePointLength");

//----------------------------------------------------------------------//
// FNavigationPath: path up/ready/partial status
//----------------------------------------------------------------------//
struct FPath_IsUpToDate : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		AITEST_TRUE("New path should be up to date",
			Path.IsUpToDate());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_IsUpToDate, "System.Navigation.Path.IsUpToDate");

//----------------------------------------------------------------------//
// FNavigationPath: IsPartial flag
//----------------------------------------------------------------------//
struct FPath_IsPartial : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;

		AITEST_FALSE("New path should not be partial by default",
			Path.IsPartial());

		Path.SetIsPartial(true);
		AITEST_TRUE("Path should be partial after SetIsPartial(true)",
			Path.IsPartial());

		Path.SetIsPartial(false);
		AITEST_FALSE("Path should not be partial after SetIsPartial(false)",
			Path.IsPartial());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_IsPartial, "System.Navigation.Path.IsPartial");

} // namespace FNavigationPathTest

#undef LOCTEXT_NAMESPACE
