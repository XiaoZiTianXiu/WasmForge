// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/Package.h"
#include "WorldPartition/HLOD/HLODActor.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionRuntimeSpatialHash.h"
#include "WorldPartition/WorldPartitionStreamingDescriptor.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

#define TEST_NAME_ROOT "System.Engine.WorldPartition.Subsystem"

namespace WorldPartitionSubsystemTests
{
	const FName MainPartitionName("MainPartition");
	const FName MissingName("Missing");

	UWorld* NewMap(bool bIsPartitioned)
	{
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
		return GEditor->NewMap(bIsPartitioned);
	}

	constexpr float PlayInEditorTimeoutSeconds = 60.0f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionSubsystemChangesToUnpartitionedWorldTest, TEST_NAME_ROOT ".ChangesToUnpartitionedWorldReturnFalse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionSubsystemChangesToUnpartitionedWorldTest::RunTest(const FString& Parameters)
{
	UWorld* World = WorldPartitionSubsystemTests::NewMap(/*bIsPartitioned=*/false);
	UWorldPartitionSubsystem* WorldPartitionSubsystem = UWorld::GetSubsystem<UWorldPartitionSubsystem>(World);
	if (!TestNotNull(TEXT("World Partition subsystem of a new blank map"), WorldPartitionSubsystem))
	{
		return false;
	}

	// Each refusal is also reported to the calling script, which is the only thing a Python caller sees
	AddExpectedError(TEXT("is not partitioned"), EAutomationExpectedErrorFlags::Contains, 9);
	TestFalse(TEXT("SetStreamingEnabled succeeded"), WorldPartitionSubsystem->SetStreamingEnabled(true));
	TestFalse(TEXT("SetRuntimeHashClass succeeded"), WorldPartitionSubsystem->SetRuntimeHashClass(UWorldPartitionRuntimeSpatialHash::StaticClass()));
	TestFalse(TEXT("RemoveRuntimePartition succeeded"), WorldPartitionSubsystem->RemoveRuntimePartition(WorldPartitionSubsystemTests::MainPartitionName));
	TestFalse(TEXT("RenameRuntimePartition succeeded"), WorldPartitionSubsystem->RenameRuntimePartition(WorldPartitionSubsystemTests::MainPartitionName, FName("Renamed")));
	TestFalse(TEXT("AddHLODSetup succeeded"), WorldPartitionSubsystem->AddHLODSetup(WorldPartitionSubsystemTests::MainPartitionName, FName("HLOD_Test")));
	TestFalse(TEXT("RemoveHLODSetup succeeded"), WorldPartitionSubsystem->RemoveHLODSetup(WorldPartitionSubsystemTests::MainPartitionName, FName("HLOD_Test")));
	TestFalse(TEXT("SetHLODSetupLayers succeeded"), WorldPartitionSubsystem->SetHLODSetupLayers(WorldPartitionSubsystemTests::MainPartitionName, FName("HLOD_Test"), TArray<UHLODLayer*>()));
	TestFalse(TEXT("BuildHLODs succeeded"), UWorldPartitionSubsystem::BuildHLODs(World));
	TestFalse(TEXT("DeleteHLODs succeeded"), UWorldPartitionSubsystem::DeleteHLODs(World));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionSubsystemRefusedChangesTest, TEST_NAME_ROOT ".RefusedChangesToPartitionedWorldReturnFalse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionSubsystemRefusedChangesTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		WorldPartitionSubsystemTests::NewMap(/*bIsPartitioned=*/false);
	};

	UWorld* World = WorldPartitionSubsystemTests::NewMap(/*bIsPartitioned=*/true);
	UWorldPartitionSubsystem* WorldPartitionSubsystem = UWorld::GetSubsystem<UWorldPartitionSubsystem>(World);
	if (!TestNotNull(TEXT("World Partition subsystem of a new partitioned map"), WorldPartitionSubsystem))
	{
		return false;
	}

	const TArray<FName> HLODSetupNames = WorldPartitionSubsystem->GetHLODSetupNames(WorldPartitionSubsystemTests::MainPartitionName);
	if (!TestFalse(TEXT("A new partitioned map has HLOD setups"), HLODSetupNames.IsEmpty()))
	{
		return false;
	}

	AddExpectedError(TEXT("must be a non-abstract WorldPartitionRuntimeHash class"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("SetRuntimeHashClass without a class succeeded"), WorldPartitionSubsystem->SetRuntimeHashClass(nullptr));

	AddExpectedError(TEXT("is the last runtime partition"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("RemoveRuntimePartition of the last runtime partition succeeded"), WorldPartitionSubsystem->RemoveRuntimePartition(WorldPartitionSubsystemTests::MainPartitionName));

	AddExpectedError(TEXT("Runtime partition 'Missing' not found"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("RenameRuntimePartition of a missing runtime partition succeeded"), WorldPartitionSubsystem->RenameRuntimePartition(WorldPartitionSubsystemTests::MissingName, FName("Renamed")));

	AddExpectedError(TEXT("already exists in runtime partition"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("AddHLODSetup of an existing HLOD setup succeeded"), WorldPartitionSubsystem->AddHLODSetup(WorldPartitionSubsystemTests::MainPartitionName, HLODSetupNames[0]));

	AddExpectedError(TEXT("HLOD setup 'Missing' not found"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("RemoveHLODSetup of a missing HLOD setup succeeded"), WorldPartitionSubsystem->RemoveHLODSetup(WorldPartitionSubsystemTests::MainPartitionName, WorldPartitionSubsystemTests::MissingName));
	TestFalse(TEXT("SetHLODSetupLayers of a missing HLOD setup succeeded"), WorldPartitionSubsystem->SetHLODSetupLayers(WorldPartitionSubsystemTests::MainPartitionName, WorldPartitionSubsystemTests::MissingName, TArray<UHLODLayer*>()));

	// The HLODs builder runs from saved packages only
	UPackage* UnsavedPackage = CreatePackage(TEXT("/Game/WorldPartitionTests/SubsystemUnsavedPackage"));
	UnsavedPackage->MarkPackageDirty();
	ON_SCOPE_EXIT
	{
		UnsavedPackage->SetDirtyFlag(false);
		UnsavedPackage->MarkAsGarbage();
	};

	AddExpectedError(TEXT("Save the unsaved packages before building"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("BuildHLODs with unsaved packages succeeded"), UWorldPartitionSubsystem::BuildHLODs(World));
	TestFalse(TEXT("DeleteHLODs with unsaved packages succeeded"), UWorldPartitionSubsystem::DeleteHLODs(World));

	AddExpectedError(TEXT("Every element must be a valid HLOD actor"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("BuildHLODActors with an invalid actor"), WorldPartitionSubsystem->BuildHLODActors(TArray<AWorldPartitionHLOD*>{ nullptr }), INDEX_NONE);

	// An HLOD actor that no HLOD build created has no source actors to build from
	AWorldPartitionHLOD* HLODActorWithoutSourceActors = World->SpawnActor<AWorldPartitionHLOD>();
	if (TestNotNull(TEXT("Spawned HLOD actor"), HLODActorWithoutSourceActors))
	{
		AddExpectedError(TEXT("has no source actors to build from"), EAutomationExpectedErrorFlags::Contains, 1);
		TestEqual(TEXT("BuildHLODActors with an HLOD actor without source actors"), WorldPartitionSubsystem->BuildHLODActors(TArray<AWorldPartitionHLOD*>{ HLODActorWithoutSourceActors }), INDEX_NONE);
	}

	UWorld* PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, /*bInformEngineOfWorld=*/false, TEXT("WorldPartitionSubsystemPreviewWorld"));
	ON_SCOPE_EXIT
	{
		PreviewWorld->DestroyWorld(/*bInformEngineOfWorld=*/false);
	};

	UWorldPartitionSubsystem* PreviewWorldPartitionSubsystem = UWorld::GetSubsystem<UWorldPartitionSubsystem>(PreviewWorld);
	if (TestNotNull(TEXT("World Partition subsystem of an editor preview world"), PreviewWorldPartitionSubsystem))
	{
		AddExpectedError(TEXT("isn't an editor world"), EAutomationExpectedErrorFlags::Contains, 1);
		TestEqual(TEXT("BuildHLODActors in an editor preview world"), PreviewWorldPartitionSubsystem->BuildHLODActors(TArray<AWorldPartitionHLOD*>()), INDEX_NONE);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionSubsystemStreamingDescriptorDuringPlayInEditorTest, TEST_NAME_ROOT ".GenerateStreamingDescriptorRefusedDuringPlayInEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionSubsystemStreamingDescriptorDuringPlayInEditorTest::RunTest(const FString& Parameters)
{
	UWorld* World = WorldPartitionSubsystemTests::NewMap(/*bIsPartitioned=*/true);
	if (!TestNotNull(TEXT("New partitioned map"), World))
	{
		return false;
	}
	// Play In Editor starts the same way whatever the project's default game mode
	World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
	World->SpawnActor<APlayerStart>(FVector::ZeroVector, FRotator::ZeroRotator);

	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(/*bSimulateInEditor=*/false));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([]()
	{
		return GEditor->PlayWorld != nullptr;
	},
	[this]()
	{
		AddError(TEXT("Play In Editor didn't start in time."));
		return true;
	}, WorldPartitionSubsystemTests::PlayInEditorTimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
		UWorldPartitionSubsystem* EditorWorldPartitionSubsystem = UWorld::GetSubsystem<UWorldPartitionSubsystem>(EditorWorld);
		UWorldPartitionSubsystem* PlayWorldPartitionSubsystem = GEditor->PlayWorld ? UWorld::GetSubsystem<UWorldPartitionSubsystem>(GEditor->PlayWorld) : nullptr;
		if (!TestNotNull(TEXT("World Partition subsystem of the editor world"), EditorWorldPartitionSubsystem) || !TestNotNull(TEXT("World Partition subsystem of the Play In Editor world"), PlayWorldPartitionSubsystem))
		{
			return true;
		}

		// Simulating a cook of a world whose streaming is generated would return stale cells: refused by the two subsystems, the descriptor itself and the two console commands
		AddExpectedError(TEXT("Streaming is already generated"), EAutomationExpectedErrorFlags::Contains, 5);
		TestTrue(TEXT("GenerateStreamingDescriptor on the Play In Editor world returns no grids"), PlayWorldPartitionSubsystem->GenerateStreamingDescriptor().StreamingGrids.IsEmpty());
		TestTrue(TEXT("GenerateStreamingDescriptor on the editor world while playing returns no grids"), EditorWorldPartitionSubsystem->GenerateStreamingDescriptor().StreamingGrids.IsEmpty());

		// The console command and other tools call the descriptor directly, which mustn't tear down the streaming Play In Editor generated
		FWorldPartitionStreamingDescriptor StreamingDescriptor;
		TestFalse(TEXT("Generating the descriptor of the editor world while playing succeeded"), FWorldPartitionStreamingDescriptor::GenerateStreamingDescriptor(EditorWorld, StreamingDescriptor));
		TestFalse(TEXT("The editor world's streaming was flushed while playing"), EditorWorld->GetWorldPartition()->CanGenerateStreaming());

		// An empty file would read as a world without streaming cells or generated packages
		AddExpectedError(TEXT("not written"), EAutomationExpectedErrorFlags::Contains, 2);
		for (const TCHAR* Command : { TEXT("wp.editor.GenerateStreamingDescriptor"), TEXT("wp.editor.GenerateWorldPluginPackagesList") })
		{
			const FString OutputFile = FPaths::Combine(FPaths::AutomationTransientDir(), FString::Printf(TEXT("%sDuringPlayInEditor.txt"), Command));
			IFileManager::Get().Delete(*OutputFile);
			GEngine->Exec(EditorWorld, *FString::Printf(TEXT("%s %s"), Command, *OutputFile));
			TestFalse(FString::Printf(TEXT("%s wrote a file while playing"), Command), IFileManager::Get().FileExists(*OutputFile));
		}
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([]()
	{
		if (GEditor->PlayWorld)
		{
			return false;
		}
		WorldPartitionSubsystemTests::NewMap(/*bIsPartitioned=*/false);
		return true;
	},
	[this]()
	{
		AddError(TEXT("Play In Editor didn't end in time."));
		return true;
	}, WorldPartitionSubsystemTests::PlayInEditorTimeoutSeconds));
	return true;
}

#undef TEST_NAME_ROOT

#endif
