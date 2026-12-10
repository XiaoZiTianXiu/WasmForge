// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshRandomPoint_WithinRadius,
	"System.Navigation.NavMesh.RandomPoint.WithinRadius",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshRandomPoint_WithinRadius::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	constexpr float Radius = 500.f;
	constexpr int32 NumSamples = 10;

	for (int32 i = 0; i < NumSamples; ++i)
	{
		FNavLocation RandomLoc;
		const bool bFound = Environment.NavMesh->GetRandomReachablePointInRadius(
			Environment.NavMeshOrigin, Radius, RandomLoc);

		TestTrue(*FString::Printf(TEXT("Sample %d should find a random point"), i),
			bFound);

		if (bFound)
		{
			const float Dist = static_cast<float>(
				FVector::Dist2D(RandomLoc.Location, Environment.NavMeshOrigin));
			TestTrue(*FString::Printf(TEXT("Sample %d (dist=%.1f) should be within radius %.1f"), i, Dist, Radius),
				Dist <= Radius * 1.1f); // small tolerance for navmesh cell snapping
		}
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshRandomPoint_AllOnNavMesh,
	"System.Navigation.NavMesh.RandomPoint.AllOnNavMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshRandomPoint_AllOnNavMesh::RunTest(const FString& Parameters)
{
	FNavMeshTestEnvironment Environment;
	if (!Environment.Setup(*this))
	{
		return false;
	}

	constexpr float Radius = 800.f;
	constexpr int32 NumSamples = 10;

	for (int32 i = 0; i < NumSamples; ++i)
	{
		FNavLocation RandomLoc;
		const bool bFound = Environment.NavMesh->GetRandomPointInNavigableRadius(
			Environment.NavMeshOrigin, Radius, RandomLoc);

		TestTrue(*FString::Printf(TEXT("Sample %d should find a random point"), i),
			bFound);

		if (bFound)
		{
			TestTrue(*FString::Printf(TEXT("Sample %d should be on navmesh"), i),
				Environment.IsPointOnNavMesh(RandomLoc.Location));
		}
	}

	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
