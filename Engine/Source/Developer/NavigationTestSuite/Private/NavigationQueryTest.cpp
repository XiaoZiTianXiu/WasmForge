// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "NavigationSystemTypes.h"
#include "NavigationData.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "NavMesh/RecastQueryFilter.h"

#if WITH_RECAST

#define LOCTEXT_NAMESPACE "NavigationTest"

namespace FNavigationQueryTest
{

//----------------------------------------------------------------------//
// FPathFindingQuery: default construction has expected field values
//----------------------------------------------------------------------//
struct FQuery_Construction : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FPathFindingQuery Query;

		AITEST_TRUE("Default query should allow partial paths",
			Query.bAllowPartialPaths);
		AITEST_TRUE("Default query should require navigable end location",
			Query.bRequireNavigableEndLocation);
		AITEST_NULL("Default query should have no nav data",
			Query.NavData.Get());
		AITEST_NULL("Default query should have no owner",
			Query.Owner.Get());
		AITEST_FALSE("Default query filter should be null",
			Query.QueryFilter.IsValid());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_Construction, "System.Navigation.Query.Construction");

//----------------------------------------------------------------------//
// FPathFindingQuery: filter assignment via FPathFindingQueryData ctor
//----------------------------------------------------------------------//
struct FQuery_FilterAssignment : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FSharedNavQueryFilter Filter = MakeShareable(new FNavigationQueryFilter());
		Filter->SetFilterType<FRecastQueryFilter>();
		constexpr uint16 CustomInclude = 0x0B;
		Filter->SetIncludeFlags(CustomInclude);

		FPathFindingQueryData QueryData(
			/*InOwner=*/ nullptr,
			/*InStartLocation=*/ FVector(0.f, 0.f, 0.f),
			/*InEndLocation=*/ FVector(100.f, 0.f, 0.f),
			/*InQueryFilter=*/ Filter);

		AITEST_TRUE("Query filter should be valid after assignment",
			QueryData.QueryFilter.IsValid());

		AITEST_EQUAL("Query filter include flags should match",
			QueryData.QueryFilter->GetIncludeFlags(), CustomInclude);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_FilterAssignment, "System.Navigation.Query.FilterAssignment");

} // namespace FNavigationQueryTest

#undef LOCTEXT_NAMESPACE

#endif // WITH_RECAST
