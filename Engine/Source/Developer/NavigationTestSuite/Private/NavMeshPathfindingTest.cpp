// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "NavMesh/RecastQueryFilter.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshPathfinding_SamePoint,
	"System.Navigation.NavMesh.Pathfinding.SamePoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshPathfinding_SamePoint::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	FPathFindingQuery Query(nullptr, *Environment.NavMesh, Environment.NavMeshOrigin, Environment.NavMeshOrigin);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Path from point to itself should succeed"), Result.IsSuccessful());

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshPathfinding_Unreachable,
	"System.Navigation.NavMesh.Pathfinding.Unreachable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshPathfinding_Unreachable::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector FarPoint(1e7f, 1e7f, 1e7f);
	FPathFindingQuery Query(nullptr, *Environment.NavMesh, Environment.NavMeshOrigin, FarPoint);
	Query.SetRequireNavigableEndLocation(false);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Path query should return a result"), Result.Path.IsValid());
	if (Result.Path.IsValid())
	{
		TestTrue(TEXT("Path to unreachable point should be partial"), Result.Path->IsPartial());
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshPathfinding_StraightLine,
	"System.Navigation.NavMesh.Pathfinding.StraightLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshPathfinding_StraightLine::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(200.f, 0.f, 0.f);
	const float ExpectedDistance = static_cast<float>(FVector::Dist(PointA, PointB));

	FPathFindingQuery Query(nullptr, *Environment.NavMesh, PointA, PointB);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Straight-line path should succeed"), Result.IsSuccessful());
	if (Result.Path.IsValid())
	{
		const float PathLength = static_cast<float>(Result.Path->GetLength());

		// Path length should be close to Euclidean distance on flat floor.
		// Allow some tolerance for navmesh discretization.
		TestTrue(TEXT("Path length should be >= Euclidean distance"),
			PathLength >= ExpectedDistance * 1.f);

		TestTrue(TEXT("Path length should not vastly exceed Euclidean distance"),
			PathLength <= ExpectedDistance * 1.5f);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshPathfinding_PathHasPoints,
	"System.Navigation.NavMesh.Pathfinding.PathHasPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshPathfinding_PathHasPoints::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(300.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(300.f, 0.f, 0.f);

	FPathFindingQuery Query(nullptr, *Environment.NavMesh, PointA, PointB);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Path should succeed"), Result.IsSuccessful());
	if (Result.Path.IsValid())
	{
		const int32 NumPoints = Result.Path->GetPathPoints().Num();
		TestTrue(TEXT("Path should have at least 2 points (start + end)"),
			NumPoints >= 2);

		// First point should be near start, last near end
		const FVector& FirstPoint = Result.Path->GetPathPoints()[0].Location;
		const FVector& LastPoint = Result.Path->GetPathPoints().Last().Location;
		TestTrue(TEXT("First path point should be near start"),
			FVector::Dist(FirstPoint, PointA) < 10.f);

		TestTrue(TEXT("Last path point should be near end"),
			FVector::Dist(LastPoint, PointB) < 10.f);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshPathfinding_WithFilter,
	"System.Navigation.NavMesh.Pathfinding.WithFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshPathfinding_WithFilter::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	// Create a filter with default area cost, verify pathfinding still works
	FSharedNavQueryFilter Filter = MakeShareable(new FNavigationQueryFilter());
	Filter->SetFilterType<FRecastQueryFilter>();
	Filter->SetMaxSearchNodes(2048);

	const FVector PointA = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(200.f, 0.f, 0.f);

	FPathFindingQuery Query(nullptr, *Environment.NavMesh, PointA, PointB, Filter);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Path with custom filter should succeed"), Result.IsSuccessful());
	if (Result.Path.IsValid())
	{
		TestTrue(TEXT("Path should have points"),
			Result.Path->GetPathPoints().Num() >= 2);
	}

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
