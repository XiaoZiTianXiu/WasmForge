// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"

namespace UE::Navigation::NavMeshTestUtils
{

// Creates a blank editor world with floor geometry, obstacles, and a built navmesh.
// Config changes are reverted when the struct goes out of scope.
struct FNavMeshTestEnvironment
{
	UWorld* World = nullptr;
	UNavigationSystemV1* NavSys = nullptr;
	ARecastNavMesh* NavMesh = nullptr;
	FVector NavMeshOrigin = FVector::ZeroVector;
	FVector FloorHalfExtent = FVector(2000.f, 2000.f, 10.f);

	struct FSavedConfigEntry
	{
		FString Section;
		FString Key;
		FString OldValue;
		bool bExisted;
	};
	TArray<FSavedConfigEntry> SavedConfigValues;

	~FNavMeshTestEnvironment();

	void SaveAndSetConfig(const FString& Section, const FString& Key, const FString& NewValue);
	bool SpawnTestGeometry(FAutomationTestBase& Test);
	bool Setup(FAutomationTestBase& Test);
	bool IsPointOnNavMesh(const FVector& Point) const;
};

} // namespace UE::Navigation::NavMeshTestUtils

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
