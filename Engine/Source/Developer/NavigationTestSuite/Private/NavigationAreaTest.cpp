// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "NavAreas/NavArea.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"
#include "NavAreas/NavArea_Obstacle.h"
#include "NavAreas/NavArea_LowHeight.h"

#define LOCTEXT_NAMESPACE "NavigationTest"

namespace FNavigationAreaTest
{

//----------------------------------------------------------------------//
// UNavArea_Default: default cost should be 1.0
//----------------------------------------------------------------------//
struct FArea_DefaultCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_Default* DefaultArea = GetDefault<UNavArea_Default>();
		AITEST_NOT_NULL("Default nav area CDO should exist", DefaultArea);
		AITEST_EQUAL("Default area cost should be 1.0",
			DefaultArea->DefaultCost, 1.0f);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_DefaultCost, "System.Navigation.Area.DefaultCost");

//----------------------------------------------------------------------//
// UNavArea_Null: should be non-traversable
//----------------------------------------------------------------------//
struct FArea_NullCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_Null* NullArea = GetDefault<UNavArea_Null>();
		AITEST_NOT_NULL("Null nav area CDO should exist", NullArea);

		// Null area is non-traversable: FLT_MAX cost, zero flags
		AITEST_EQUAL("Null area cost should be FLT_MAX",
			NullArea->DefaultCost, FLT_MAX);
		AITEST_EQUAL("Null area flags should be 0",
			NullArea->GetAreaFlags(), (uint16)0);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_NullCost, "System.Navigation.Area.NullCost");

//----------------------------------------------------------------------//
// UNavArea_Obstacle: default cost should be > 1.0
//----------------------------------------------------------------------//
struct FArea_ObstacleCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_Obstacle* ObstacleArea = GetDefault<UNavArea_Obstacle>();
		AITEST_NOT_NULL("Obstacle nav area CDO should exist", ObstacleArea);

		// Obstacle area should have a higher cost than default to discourage traversal
		AITEST_TRUE("Obstacle area cost should be greater than default (1.0)",
			ObstacleArea->DefaultCost > 1.0f);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_ObstacleCost, "System.Navigation.Area.ObstacleCost");

//----------------------------------------------------------------------//
// UNavArea_LowHeight: should report as low area
//----------------------------------------------------------------------//
struct FArea_LowHeightIsLowArea : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_LowHeight* LowArea = GetDefault<UNavArea_LowHeight>();
		AITEST_NOT_NULL("LowHeight nav area CDO should exist", LowArea);
		AITEST_TRUE("LowHeight area should report as low area",
			LowArea->IsLowArea());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_LowHeightIsLowArea, "System.Navigation.Area.LowHeightIsLowArea");

//----------------------------------------------------------------------//
// UNavArea_Default: should NOT report as low area
//----------------------------------------------------------------------//
struct FArea_DefaultIsNotLowArea : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_Default* DefaultArea = GetDefault<UNavArea_Default>();
		AITEST_NOT_NULL("Default nav area CDO should exist", DefaultArea);
		AITEST_FALSE("Default area should not report as low area",
			DefaultArea->IsLowArea());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_DefaultIsNotLowArea, "System.Navigation.Area.DefaultIsNotLowArea");

//----------------------------------------------------------------------//
// Nav areas: area flags are non-zero for traversable areas
//----------------------------------------------------------------------//
struct FArea_DefaultHasFlags : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		const UNavArea_Default* DefaultArea = GetDefault<UNavArea_Default>();
		AITEST_NOT_NULL("Default nav area CDO should exist", DefaultArea);

		// Default area should have at least some flags set
		AITEST_TRUE("Default area should have non-zero flags",
			DefaultArea->GetAreaFlags() != 0);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FArea_DefaultHasFlags, "System.Navigation.Area.DefaultHasFlags");

} // namespace FNavigationAreaTest

#undef LOCTEXT_NAMESPACE
