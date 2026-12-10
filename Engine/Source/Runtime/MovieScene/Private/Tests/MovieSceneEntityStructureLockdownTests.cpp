// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "EntitySystem/MovieSceneComponentPtr.h"
#include "EntitySystem/MovieSceneEntityBuilder.h"
#include "EntitySystem/MovieSceneEntityFactoryTemplates.h"
#include "EntitySystem/MovieSceneEntityManager.h"
#include "EntitySystem/MovieSceneEntitySystemTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// Verifies FEntityManager::CanChangeStructure() reports whether structural mutations are currently
// permitted, and that a caller which guards on it skips the mutation while the manager is locked down
// or being iterated, then performs it correctly once the manager is idle.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityStructureLockdownTest,
		"System.Engine.Sequencer.EntitySystem.StructureLockdown",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityStructureLockdownTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene;

	FComponentRegistry ComponentRegistry;
	FEntityManager EntityManager;
	EntityManager.SetComponentRegistry(&ComponentRegistry);

	TComponentTypeID<int32> IntComponent;
	TComponentTypeID<int32> ExtraComponent;
	ComponentRegistry.NewComponentType(&IntComponent, TEXT("Int"));
	ComponentRegistry.NewComponentType(&ExtraComponent, TEXT("Extra"));

	// Allocate several entities sharing the single-component allocation so that adding a component to
	// one of them forces a real MigrateEntity (relocation of the Int data) rather than a fresh add.
	constexpr int32 NumEntities = 8;
	constexpr int32 TargetIndex = 3;
	constexpr int32 TargetValue = 0x1234;

	TArray<FMovieSceneEntityID> Entities;
	for (int32 Index = 0; Index < NumEntities; ++Index)
	{
		const int32 Value = (Index == TargetIndex) ? TargetValue : Index;
		Entities.Add(FEntityBuilder().Add(IntComponent, Value).CreateEntity(&EntityManager));
	}

	// The predicate reports both the locked-down and the iterating state.
	UTEST_TRUE(TEXT("Idle manager can change structure"), EntityManager.CanChangeStructure());

	EntityManager.LockDown();
	UTEST_FALSE(TEXT("Locked-down manager cannot change structure"), EntityManager.CanChangeStructure());
	EntityManager.ReleaseLockDown();
	UTEST_TRUE(TEXT("Released manager can change structure"), EntityManager.CanChangeStructure());

	EntityManager.EnterIteration();
	UTEST_FALSE(TEXT("Iterating manager cannot change structure"), EntityManager.CanChangeStructure());
	EntityManager.ExitIteration();
	UTEST_TRUE(TEXT("Post-iteration manager can change structure"), EntityManager.CanChangeStructure());

	// Only mutate structure when the manager reports it is currently permitted.
	const auto GuardedAddComponent = [&EntityManager, ExtraComponent](FMovieSceneEntityID EntityID) -> bool
	{
		if (!EntityManager.CanChangeStructure())
		{
			return false;
		}
		EntityManager.AddComponent(EntityID, ExtraComponent, 0);
		return true;
	};

	// While locked down the guard skips the mutation instead of migrating the entity.
	EntityManager.LockDown();
	UTEST_FALSE(TEXT("Guarded mutation is skipped while locked down"), GuardedAddComponent(Entities[TargetIndex]));
	EntityManager.ReleaseLockDown();

	// Once idle the same mutation runs, migrating the entity to a new allocation.
	UTEST_TRUE(TEXT("Guarded mutation runs once idle"), GuardedAddComponent(Entities[TargetIndex]));

	// The relocated component data is intact.
	TComponentLock<TReadOptional<int32>> MigratedValue = EntityManager.ReadComponent(Entities[TargetIndex], IntComponent);
	UTEST_TRUE(TEXT("Migrated entity retains its Int component"), MigratedValue.IsValid());
	if (MigratedValue)
	{
		UTEST_EQUAL(TEXT("Migrated Int value preserved"), *MigratedValue.AsPtr(), TargetValue);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
