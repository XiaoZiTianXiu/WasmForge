// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "CQTest.h"
#include "EditorLevelUtils.h"
#include "EditorWorldUtils.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "Landscape.h"
#include "LandscapeSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/WeakObjectPtr.h"

TEST_CLASS_WITH_FLAGS(LandscapeSubsystem, "Editor.Landscape", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FScopedEditorWorld> ScopedEditorWorld;
	TWeakObjectPtr<ULevel> LevelInstanceLevel;

	BEFORE_EACH()
	{
		FWorldInitializationValues InitializationValues;
		InitializationValues.CreateWorldPartition(false);
		InitializationValues.EnableWorldPartitionStreaming(false);
		ScopedEditorWorld = FAutomationEditorCommonUtils::CreateScopedEditorWorld(TEXT("Basic"), InitializationValues);
		ASSERT_THAT(IsNotNull(ScopedEditorWorld.Get()));
		ASSERT_THAT(IsNotNull(ScopedEditorWorld->GetWorld()));
	}

	AFTER_EACH()
	{
		// A test that failed after loading the level instance leaves it loaded, and the scoped world's teardown would leak its world
		if (ULevel* Level = LevelInstanceLevel.Get())
		{
			UEditorLevelUtils::RemoveLevelsFromWorld({ Level });
		}
		ScopedEditorWorld.Reset();
	}

	/**
	 * A landscape spawned without a landscape guid still registers with ULandscapeSubsystem, so removing its level from the world must
	 * unregister it like any other landscape, rather than leaving it in the subsystem's actor list (which the level removal cleanup then
	 * asserts on, and which keeps the actor alive after its level is gone).
	 */
	TEST_METHOD(InvalidGuidLandscapeIsUnregisteredOnLevelRemoval)
	{
		UWorld* World = ScopedEditorWorld->GetWorld();
		ULandscapeSubsystem* LandscapeSubsystem = World->GetSubsystem<ULandscapeSubsystem>();
		ASSERT_THAT(IsNotNull(LandscapeSubsystem, TEXT("Landscape subsystem")));

		// The scoped world is itself an instance of Template_Default, so the level instance has to come from another engine map
		bool bLoadSucceeded = false;
		ULevelStreamingDynamic* LevelStreaming = ULevelStreamingDynamic::LoadLevelInstance(World, TEXT("/Engine/Maps/Entry"),
			FVector::ZeroVector, FRotator::ZeroRotator, bLoadSucceeded);
		ASSERT_THAT(IsTrue(bLoadSucceeded, TEXT("Level instance load requested")));
		ASSERT_THAT(IsNotNull(LevelStreaming, TEXT("Level instance streaming object")));

		World->FlushLevelStreaming(EFlushLevelStreamingType::Full);
		ULevel* StreamedLevel = LevelStreaming->GetLoadedLevel();
		ASSERT_THAT(IsNotNull(StreamedLevel, TEXT("Level instance loaded")));
		LevelInstanceLevel = StreamedLevel;
		ASSERT_THAT(IsTrue(StreamedLevel->bIsVisible, TEXT("Level instance added to world")));

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.OverrideLevel = StreamedLevel;
		ALandscape* Landscape = World->SpawnActor<ALandscape>(SpawnParameters);
		ASSERT_THAT(IsNotNull(Landscape, TEXT("Landscape spawned in the level instance")));
		ASSERT_THAT(IsFalse(Landscape->GetLandscapeGuid().IsValid(), TEXT("Spawned landscape has no landscape guid")));
		ASSERT_THAT(IsTrue(Landscape->bIsRegisteredWithSubsystem, TEXT("Landscape registered with the landscape subsystem")));
		ASSERT_THAT(AreEqual(LandscapeSubsystem, Landscape->RegisteredToSubsystem.Get(),
			TEXT("Landscape registered with this world's landscape subsystem")));
		const TWeakObjectPtr<UWorld> WeakLevelInstanceWorld(StreamedLevel->GetTypedOuter<UWorld>());

		// Hiding the level removes it from the world without unloading it, so the landscape is still there to check and no garbage
		// collection has had a chance to hide a registration the subsystem failed to drop
		LevelStreaming->SetShouldBeVisibleInEditor(false);
		World->FlushLevelStreaming(EFlushLevelStreamingType::Full);
		ASSERT_THAT(IsFalse(StreamedLevel->bIsVisible, TEXT("Level instance removed from world")));
		ASSERT_THAT(IsFalse(Landscape->bIsRegisteredWithSubsystem,
			TEXT("Landscape still registered with the landscape subsystem once its level was removed")));
		ASSERT_THAT(IsNull(Landscape->RegisteredToSubsystem.Get(),
			TEXT("Landscape still points at the landscape subsystem once its level was removed")));

		// Unloading the level the editor way garbage collects it, and the level instance world has to go with it
		ASSERT_THAT(IsTrue(UEditorLevelUtils::RemoveLevelsFromWorld({ StreamedLevel }), TEXT("Level instance unloaded")));
		ASSERT_THAT(IsFalse(WeakLevelInstanceWorld.IsValid(/*bEvenIfGarbage = */true), TEXT("Level instance world garbage collected")));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
