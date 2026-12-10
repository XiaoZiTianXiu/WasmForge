// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

#include "NavMeshTestWorld.h"

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshWorldCreation_Exists,
	"System.Navigation.NavMesh.Setup.TilesExist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshWorldCreation_Exists::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	TestTrue(TEXT("NavMesh should have tiles"), Environment.NavMesh->GetNumActiveTiles() > 0);
	TestTrue(TEXT("Origin should be on navmesh"), Environment.IsPointOnNavMesh(Environment.NavMeshOrigin));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshWorldCreation_Pathfinding,
	"System.Navigation.NavMesh.Pathfinding.TwoPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshWorldCreation_Pathfinding::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector PointA = Environment.NavMeshOrigin + FVector(500.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(500.f, 0.f, 0.f);

	TestTrue(TEXT("PointA should be on navmesh"), Environment.IsPointOnNavMesh(PointA));
	TestTrue(TEXT("PointB should be on navmesh"), Environment.IsPointOnNavMesh(PointB));

	FPathFindingQuery Query(nullptr, *Environment.NavMesh, PointA, PointB);
	FPathFindingResult Result = Environment.NavSys->FindPathSync(Query);

	TestTrue(TEXT("Path should succeed"), Result.IsSuccessful());
	if (Result.Path.IsValid())
	{
		TestTrue(TEXT("Path should have at least 2 points"), Result.Path->GetPathPoints().Num() >= 2);
		TestTrue(TEXT("Path length should be positive"), static_cast<float>(Result.Path->GetLength()) > 0.f);
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshWorldCreation_Projection,
	"System.Navigation.NavMesh.Projection.CenterZAccuracy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshWorldCreation_Projection::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	FNavLocation ProjectedLoc;
	const FVector TestPoint(0.f, 0.f, 50.f);
	const FVector Extent(100.f, 100.f, 500.f);
	const bool bProjected = Environment.NavMesh->ProjectPoint(TestPoint, ProjectedLoc, Extent);

	TestTrue(TEXT("Center should project onto navmesh"), bProjected);
	if (bProjected)
	{
		const float Dz = static_cast<float>(FMath::Abs(ProjectedLoc.Location.Z));
		const float Tolerance = Environment.NavMesh->GetCellHeight(ENavigationDataResolution::Default) * 2.f
			+ static_cast<float>(Environment.FloorHalfExtent.Z);
		TestTrue(TEXT("Projected Z should be near floor"), Dz < Tolerance);
	}

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
