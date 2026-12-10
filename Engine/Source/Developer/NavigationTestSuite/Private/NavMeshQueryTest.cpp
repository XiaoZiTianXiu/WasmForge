// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshQuery_MoveAlongSurface,
	"System.Navigation.NavMesh.Query.MoveAlongSurface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshQuery_MoveAlongSurface::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	// Project start point to get a valid FNavLocation with NodeRef
	FNavLocation StartLoc;
	const FVector Extent(100.f, 100.f, 500.f);
	const bool bProjected = Environment.NavMesh->ProjectPoint(
		Environment.NavMeshOrigin, StartLoc, Extent);
	
	TestTrue(TEXT("Start point should project"), bProjected);
	
	if (!bProjected)
	{
		return false;
	}

	const FVector Target = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	FNavLocation OutLoc;
	const bool bMoved = Environment.NavMesh->FindMoveAlongSurface(
		StartLoc, Target, OutLoc);

	TestTrue(TEXT("MoveAlongSurface should succeed"), bMoved);
	
	if (bMoved)
	{
		TestTrue(TEXT("Result should be on navmesh"),
			Environment.IsPointOnNavMesh(OutLoc.Location));

		// Result should be close to target on flat open floor
		const float Dist = static_cast<float>(
			FVector::Dist2D(OutLoc.Location, Target));

		TestTrue(*FString::Printf(TEXT("Result (dist=%.1f) should be near target"), Dist),
			Dist < 50.f);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshQuery_CalcPathLength,
	"System.Navigation.NavMesh.Query.CalcPathLength",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshQuery_CalcPathLength::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(200.f, 0.f, 0.f);
	const float ExpectedDist = static_cast<float>(FVector::Dist(PointA, PointB));

	FVector::FReal PathLength = 0.0;
	const ENavigationQueryResult::Type Result =
		Environment.NavMesh->CalcPathLength(PointA, PointB, PathLength);

	TestEqual(TEXT("CalcPathLength should return Success"),
		static_cast<int32>(Result),
		static_cast<int32>(ENavigationQueryResult::Success));

	if (Result == ENavigationQueryResult::Success)
	{
		const float Length = static_cast<float>(PathLength);
		TestTrue(TEXT("Path length should be positive"), Length > 0.f);
		
		// CalcPathLength uses node-center distances (not string-pulled),
		// so the result may be shorter or longer than Euclidean.
		// Just verify it's in a reasonable range.
		TestTrue(*FString::Printf(TEXT("Path length (%.1f) should be within 50%% of Euclidean (%.1f)"), Length, ExpectedDist),
			Length >= ExpectedDist * 0.5f && Length <= ExpectedDist * 2.f);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshQuery_CalcPathCost,
	"System.Navigation.NavMesh.Query.CalcPathCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshQuery_CalcPathCost::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(200.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(200.f, 0.f, 0.f);

	FVector::FReal PathCost = 0.0;
	const ENavigationQueryResult::Type Result =
		Environment.NavMesh->CalcPathCost(PointA, PointB, PathCost);

	TestEqual(TEXT("CalcPathCost should return Success"),
		static_cast<int32>(Result),
		static_cast<int32>(ENavigationQueryResult::Success));

	if (Result == ENavigationQueryResult::Success)
	{
		TestTrue(TEXT("Path cost should be positive"),
			static_cast<float>(PathCost) > 0.f);
	}

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
