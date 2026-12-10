// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "NavMesh/RecastQueryFilter.h"
#include "NavAreas/NavArea.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"

#define LOCTEXT_NAMESPACE "NavigationTest"

#if WITH_RECAST

namespace FNavigationFilterTest
{

//----------------------------------------------------------------------//
// Recast query filter: area cost
//----------------------------------------------------------------------//
struct FFilter_SetAreaCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter Filter;

		constexpr uint8 TestAreaType = 1;
		constexpr float TestCost = 5.0f;

		Filter.SetAreaCost(TestAreaType, TestCost);

		float CostArray[DT_MAX_AREAS];
		float FixedCostArray[DT_MAX_AREAS];
		Filter.GetAllAreaCosts(CostArray, FixedCostArray, DT_MAX_AREAS);

		AITEST_EQUAL("Area cost should match the value we set",
			CostArray[TestAreaType], TestCost);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_SetAreaCost, "System.Navigation.Filter.SetAreaCost");

//----------------------------------------------------------------------//
// Recast query filter: fixed entering cost
//----------------------------------------------------------------------//
struct FFilter_SetFixedAreaEnteringCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter Filter;

		constexpr uint8 TestAreaType = 2;
		constexpr float EnteringCost = 10.0f;

		Filter.SetFixedAreaEnteringCost(TestAreaType, EnteringCost);

		float CostArray[DT_MAX_AREAS];
		float FixedCostArray[DT_MAX_AREAS];
		Filter.GetAllAreaCosts(CostArray, FixedCostArray, DT_MAX_AREAS);

		AITEST_EQUAL("Fixed entering cost should match the value we set",
			FixedCostArray[TestAreaType], EnteringCost);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_SetFixedAreaEnteringCost, "System.Navigation.Filter.SetFixedAreaEnteringCost");

//----------------------------------------------------------------------//
// Recast query filter: include/exclude flags
//----------------------------------------------------------------------//
struct FFilter_IncludeExcludeFlags : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter Filter;

		constexpr uint16 IncludeFlags = 0x0F;
		constexpr uint16 ExcludeFlags = 0xF0;

		Filter.SetIncludeFlags(IncludeFlags);
		Filter.SetExcludeFlags(ExcludeFlags);

		AITEST_EQUAL("Include flags should match",
			Filter.GetIncludeFlags(), IncludeFlags);
		AITEST_EQUAL("Exclude flags should match",
			Filter.GetExcludeFlags(), ExcludeFlags);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_IncludeExcludeFlags, "System.Navigation.Filter.IncludeExcludeFlags");

//----------------------------------------------------------------------//
// Recast query filter: reset restores defaults
//----------------------------------------------------------------------//
struct FFilter_Reset : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter Filter;

		// Modify the filter
		Filter.SetAreaCost(1, 99.0f);
		Filter.SetFixedAreaEnteringCost(1, 50.0f);
		Filter.SetIncludeFlags(0xFF);
		Filter.SetExcludeFlags(0xFF);

		// Reset
		Filter.Reset();

		// Verify defaults restored
		// Note: area 0 is RECAST_NULL_AREA, always excluded (cost = FLT_MAX)
		float CostArray[DT_MAX_AREAS];
		float FixedCostArray[DT_MAX_AREAS];
		Filter.GetAllAreaCosts(CostArray, FixedCostArray, DT_MAX_AREAS);

		AITEST_EQUAL("Area 1 cost should be 1.0 after reset", CostArray[1], 1.0f);
		AITEST_EQUAL("Area 2 cost should be 1.0 after reset", CostArray[2], 1.0f);
		AITEST_EQUAL("Fixed cost should be 0 after reset", FixedCostArray[1], 0.0f);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_Reset, "System.Navigation.Filter.Reset");

//----------------------------------------------------------------------//
// Recast query filter: backtracking flag
//----------------------------------------------------------------------//
struct FFilter_Backtracking : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter Filter;

		AITEST_FALSE("Backtracking should be disabled by default",
			Filter.IsBacktrackingEnabled());

		Filter.SetBacktrackingEnabled(true);
		AITEST_TRUE("Backtracking should be enabled after setting",
			Filter.IsBacktrackingEnabled());

		Filter.SetBacktrackingEnabled(false);
		AITEST_FALSE("Backtracking should be disabled after clearing",
			Filter.IsBacktrackingEnabled());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_Backtracking, "System.Navigation.Filter.Backtracking");

//----------------------------------------------------------------------//
// FNavigationQueryFilter: wrapper delegates to implementation
//----------------------------------------------------------------------//
struct FFilter_WrapperSetAreaCost : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationQueryFilter Filter;
		Filter.SetFilterType<FRecastQueryFilter>();

		constexpr uint8 TestAreaType = 3;
		constexpr float TestCost = 7.5f;

		Filter.SetAreaCost(TestAreaType, TestCost);

		float CostArray[DT_MAX_AREAS];
		float FixedCostArray[DT_MAX_AREAS];
		Filter.GetAllAreaCosts(CostArray, FixedCostArray, DT_MAX_AREAS);

		AITEST_EQUAL("Wrapper should delegate area cost to implementation",
			CostArray[TestAreaType], TestCost);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_WrapperSetAreaCost, "System.Navigation.Filter.WrapperSetAreaCost");

//----------------------------------------------------------------------//
// FNavigationQueryFilter: max search nodes
//----------------------------------------------------------------------//
struct FFilter_MaxSearchNodes : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationQueryFilter Filter;
		Filter.SetFilterType<FRecastQueryFilter>();

		AITEST_TRUE("Default max search nodes should be > 0",
			Filter.GetMaxSearchNodes() > 0u);

		constexpr uint32 CustomMax = 512;
		Filter.SetMaxSearchNodes(CustomMax);
		AITEST_EQUAL("Max search nodes should match custom value",
			Filter.GetMaxSearchNodes(), CustomMax);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_MaxSearchNodes, "System.Navigation.Filter.MaxSearchNodes");

//----------------------------------------------------------------------//
// FNavigationQueryFilter: include/exclude flags through wrapper
//----------------------------------------------------------------------//
struct FFilter_WrapperFlags : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationQueryFilter Filter;
		Filter.SetFilterType<FRecastQueryFilter>();

		constexpr uint16 TestInclude = 0x0A;
		constexpr uint16 TestExclude = 0x50;

		Filter.SetIncludeFlags(TestInclude);
		Filter.SetExcludeFlags(TestExclude);

		AITEST_EQUAL("Include flags through wrapper should match",
			Filter.GetIncludeFlags(), TestInclude);
		AITEST_EQUAL("Exclude flags through wrapper should match",
			Filter.GetExcludeFlags(), TestExclude);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_WrapperFlags, "System.Navigation.Filter.WrapperFlags");

//----------------------------------------------------------------------//
// FRecastQueryFilter: equality check
//----------------------------------------------------------------------//
struct FFilter_Equality : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FRecastQueryFilter FilterA;
		FRecastQueryFilter FilterB;

		// Verify two default filters have matching area costs
		float CostsA[DT_MAX_AREAS], FixedA[DT_MAX_AREAS];
		float CostsB[DT_MAX_AREAS], FixedB[DT_MAX_AREAS];
		FilterA.GetAllAreaCosts(CostsA, FixedA, DT_MAX_AREAS);
		FilterB.GetAllAreaCosts(CostsB, FixedB, DT_MAX_AREAS);

		bool bCostsMatch = (FMemory::Memcmp(CostsA, CostsB, sizeof(CostsA)) == 0);
		AITEST_TRUE("Two default filters should have matching area costs", bCostsMatch);

		AITEST_EQUAL("Default filters should have same include flags",
			FilterA.GetIncludeFlags(), FilterB.GetIncludeFlags());
		AITEST_EQUAL("Default filters should have same exclude flags",
			FilterA.GetExcludeFlags(), FilterB.GetExcludeFlags());

		// Modify one, costs should diverge
		FilterA.SetAreaCost(1, 99.0f);
		FilterA.GetAllAreaCosts(CostsA, FixedA, DT_MAX_AREAS);
		bCostsMatch = (FMemory::Memcmp(CostsA, CostsB, sizeof(CostsA)) == 0);
		AITEST_FALSE("Filters with different area costs should not match", bCostsMatch);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFilter_Equality, "System.Navigation.Filter.Equality");

} // namespace FNavigationFilterTest

#endif // WITH_RECAST

#undef LOCTEXT_NAMESPACE
