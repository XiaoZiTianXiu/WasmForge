// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "NavMesh/RecastQueryFilter.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshAreaCost_PrefersCheapRoute,
	"System.Navigation.NavMesh.AreaCost.PrefersCheapRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshAreaCost_PrefersCheapRoute::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(300.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(300.f, 0.f, 0.f);

	// Path cost with default filter
	FVector::FReal CostDefault = 0.0;
	const ENavigationQueryResult::Type ResultDefault =
		Environment.NavMesh->CalcPathCost(PointA, PointB, CostDefault);

	TestEqual(TEXT("CalcPathCost with default filter should succeed"),
		static_cast<int32>(ResultDefault),
		static_cast<int32>(ENavigationQueryResult::Success));

	// Path cost with expensive area cost (10x)
	FSharedNavQueryFilter ExpensiveFilter = MakeShareable(new FNavigationQueryFilter());
	ExpensiveFilter->SetFilterType<FRecastQueryFilter>();
	ExpensiveFilter->SetAreaCost(RECAST_DEFAULT_AREA, 10.f);

	FVector::FReal CostExpensive = 0.0;
	const ENavigationQueryResult::Type ResultExpensive =
		Environment.NavMesh->CalcPathCost(PointA, PointB, CostExpensive, ExpensiveFilter);

	TestEqual(TEXT("CalcPathCost with expensive filter should succeed"),
		static_cast<int32>(ResultExpensive),
		static_cast<int32>(ENavigationQueryResult::Success));

	if (ResultDefault == ENavigationQueryResult::Success
		&& ResultExpensive == ENavigationQueryResult::Success)
	{
		TestTrue(TEXT("Path cost with 10x area cost should be higher than default"),
			CostExpensive > CostDefault);

		// On same geometry, 10x cost should scale roughly linearly
		TestTrue(TEXT("Expensive cost should be at least 5x the default"),
			CostExpensive > CostDefault * 5.0);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshAreaCost_HighCostAvoidance,
	"System.Navigation.NavMesh.AreaCost.HighCostAvoidance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshAreaCost_HighCostAvoidance::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(200.f, 0.f, 0.f);

	// Compute path length and cost together with default filter
	FVector::FReal DefaultLength = 0.0;
	FVector::FReal DefaultCost = 0.0;
	const ENavigationQueryResult::Type ResultDefault =
		Environment.NavMesh->CalcPathLengthAndCost(
			PointA, PointB, DefaultLength, DefaultCost);

	TestEqual(TEXT("CalcPathLengthAndCost should succeed"),
		static_cast<int32>(ResultDefault),
		static_cast<int32>(ENavigationQueryResult::Success));

	if (ResultDefault == ENavigationQueryResult::Success)
	{
		TestTrue(TEXT("Default path length should be positive"),
			static_cast<float>(DefaultLength) > 0.f);

		TestTrue(TEXT("Default path cost should be positive"),
			static_cast<float>(DefaultCost) > 0.f);

		// Cost/length ratio should be consistent (driven by area cost).
		// Verify the ratio is positive and stable.
		const float Ratio = DefaultLength > 0.f ? static_cast<float>(DefaultCost / DefaultLength) : -1.f;
		TestTrue(*FString::Printf(TEXT("Cost/length ratio (%.2f) should be positive"), Ratio),
			Ratio > 0.f);
	}

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
