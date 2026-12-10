// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshProjection_OutsideBounds,
	"System.Navigation.NavMesh.Projection.OutsideBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshProjection_OutsideBounds::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	FNavLocation OutLocation;
	const FVector FarPoint(1e7f, 1e7f, 1e7f);
	const FVector Extent(10.f, 10.f, 100.f);
	TestFalse(TEXT("Point far outside navmesh should not project"),
		Environment.NavMesh->ProjectPoint(FarPoint, OutLocation, Extent));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshProjection_TinyExtent,
	"System.Navigation.NavMesh.Projection.TinyExtent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshProjection_TinyExtent::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	FNavLocation OutLocation;
	const FVector HighPoint = Environment.NavMeshOrigin + FVector(0.f, 0.f, 5000.f);
	const FVector TinyExtent(1.f, 1.f, 1.f);
	TestFalse(TEXT("Point 5000 above navmesh with tiny extent should fail"),
		Environment.NavMesh->ProjectPoint(HighPoint, OutLocation, TinyExtent));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshProjection_MultiplePoints,
	"System.Navigation.NavMesh.Projection.MultiplePoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshProjection_MultiplePoints::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	const FVector Extent(100.f, 100.f, 500.f);
	const FVector Points[] =
	{
		FVector(0.f, 0.f, 50.f),
		FVector(500.f, 0.f, 50.f),
		FVector(-500.f, 0.f, 50.f),
		FVector(0.f, 500.f, 50.f),
		FVector(0.f, -500.f, 50.f),
	};

	for (int32 i = 0; i < UE_ARRAY_COUNT(Points); ++i)
	{
		FNavLocation OutLocation;
		TestTrue(*FString::Printf(TEXT("Point %d (%.0f, %.0f, %.0f) should project onto navmesh"),
			i, Points[i].X, Points[i].Y, Points[i].Z),
			Environment.NavMesh->ProjectPoint(Points[i], OutLocation, Extent));
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshProjection_WithExtent,
	"System.Navigation.NavMesh.Projection.WithExtent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshProjection_WithExtent::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	// Point above the floor - should succeed with large Z extent, fail with tiny
	const FVector HighPoint = Environment.NavMeshOrigin + FVector(0.f, 0.f, 300.f);

	FNavLocation OutLoc;
	const FVector LargeExtent(100.f, 100.f, 500.f);
	TestTrue(TEXT("Projection with large extent should succeed"),
		Environment.NavMesh->ProjectPoint(HighPoint, OutLoc, LargeExtent));

	FNavLocation OutLoc2;
	const FVector SmallExtent(100.f, 100.f, 50.f);
	TestFalse(TEXT("Projection with small Z extent should fail for high point"),
		Environment.NavMesh->ProjectPoint(HighPoint, OutLoc2, SmallExtent));

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
