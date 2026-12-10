// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshRaycast_SamePoint,
	"System.Navigation.NavMesh.Raycast.SamePoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshRaycast_SamePoint::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	FVector HitLocation;
	const bool bHit = ARecastNavMesh::NavMeshRaycast(
		Environment.NavMesh, Environment.NavMeshOrigin, Environment.NavMeshOrigin,
		HitLocation, Environment.NavMesh->GetDefaultQueryFilter());

	TestFalse(TEXT("Raycast from point to itself should not hit"), bHit);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshRaycast_OffNavMesh,
	"System.Navigation.NavMesh.Raycast.OffNavMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshRaycast_OffNavMesh::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector FarPoint = Environment.NavMeshOrigin + FVector(1e6f, 0.f, 0.f);
	FVector HitLocation;
	const bool bHit = ARecastNavMesh::NavMeshRaycast(
		Environment.NavMesh, Environment.NavMeshOrigin, FarPoint,
		HitLocation, Environment.NavMesh->GetDefaultQueryFilter());

	TestTrue(TEXT("Raycast leaving navmesh should hit at edge"), bHit);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshRaycast_ClearPath,
	"System.Navigation.NavMesh.Raycast.ClearPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshRaycast_ClearPath::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	// Short raycast near the center of the flat floor - should be clear
	const FVector PointA = Environment.NavMeshOrigin + FVector(50.f, 0.f, 0.f);
	const FVector PointB = Environment.NavMeshOrigin - FVector(50.f, 0.f, 0.f);

	FVector HitLocation;
	const bool bHit = ARecastNavMesh::NavMeshRaycast(
		Environment.NavMesh, PointA, PointB,
		HitLocation, Environment.NavMesh->GetDefaultQueryFilter());

	TestFalse(TEXT("Short raycast on open navmesh should not hit"), bHit);

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
