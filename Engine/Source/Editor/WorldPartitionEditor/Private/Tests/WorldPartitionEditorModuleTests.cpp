// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/World.h"
#include "Internationalization/Text.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WorldPartition/HLOD/HLODActor.h"
#include "WorldPartition/HLOD/HLODSourceActorsFromLevel.h"
#include "WorldPartition/IWorldPartitionEditorModule.h"
#include "WorldPartition/WorldPartitionHLODsBuilder.h"
#include "WorldPartition/WorldPartitionLandscapeSplineMeshesBuilder.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionEditorModuleUnattendedRunBuilderFailureTest, "System.Engine.WorldPartition.RunBuilder.UnattendedFailureReportsReason", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionEditorModuleUnattendedRunBuilderFailureTest::RunTest(const FString& Parameters)
{
	// The landscape spline meshes builder runs in the editor process, and fails without an initialized world
	FText FailureReason;
	IWorldPartitionEditorModule::FRunBuilderParams Params;
	Params.BuilderClass = UWorldPartitionLandscapeSplineMeshesBuilder::StaticClass();
	Params.bUnattended = true;
	Params.OutFailureReason = &FailureReason;

	AddExpectedError(TEXT("World must be initialized."), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Unattended run without a world succeeded"), IWorldPartitionEditorModule::Get().RunBuilder(Params));
	TestFalse(TEXT("Failure reason of an unattended run is empty"), FailureReason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionEditorModuleUnattendedRefusalNotifiesNoListenerTest, "System.Engine.WorldPartition.RunBuilder.UnattendedRefusalNotifiesNoListener", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionEditorModuleUnattendedRefusalNotifiesNoListenerTest::RunTest(const FString& Parameters)
{
	// Listeners can end the edit session when told a commandlet is about to run, so a run refused upfront must not tell them
	UPackage* UnsavedPackage = CreatePackage(TEXT("/Game/WorldPartitionTests/RunBuilderUnsavedPackage"));
	UnsavedPackage->MarkPackageDirty();
	ON_SCOPE_EXIT
	{
		UnsavedPackage->SetDirtyFlag(false);
		UnsavedPackage->MarkAsGarbage();
	};

	IWorldPartitionEditorModule& WorldPartitionEditorModule = IWorldPartitionEditorModule::Get();
	int32 NumPreExecuteNotifications = 0;
	int32 NumPostExecuteNotifications = 0;
	const FDelegateHandle PreExecuteHandle = WorldPartitionEditorModule.OnPreExecuteCommandlet().AddLambda([&NumPreExecuteNotifications](IWorldPartitionEditorModule::FRunBuilderParams&) { ++NumPreExecuteNotifications; });
	const FDelegateHandle PostExecuteHandle = WorldPartitionEditorModule.OnPostExecuteCommandlet().AddLambda([&NumPostExecuteNotifications]() { ++NumPostExecuteNotifications; });
	ON_SCOPE_EXIT
	{
		WorldPartitionEditorModule.OnPreExecuteCommandlet().Remove(PreExecuteHandle);
		WorldPartitionEditorModule.OnPostExecuteCommandlet().Remove(PostExecuteHandle);
	};

	FText FailureReason;
	IWorldPartitionEditorModule::FRunBuilderParams Params;
	Params.BuilderClass = UWorldPartitionHLODsBuilder::StaticClass();
	Params.World = GEditor->GetEditorWorldContext().World();
	Params.bUnattended = true;
	Params.OutFailureReason = &FailureReason;

	TestFalse(TEXT("Unattended run with an unsaved package succeeded"), WorldPartitionEditorModule.RunBuilder(Params));
	TestTrue(TEXT("Failure reason names the unsaved packages"), FailureReason.ToString().Contains(TEXT("unsaved packages")));
	TestEqual(TEXT("Pre-execute notifications"), NumPreExecuteNotifications, 0);
	TestEqual(TEXT("Post-execute notifications"), NumPostExecuteNotifications, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionSubsystemHLODBuildRefusesWorldNotOpenTest, "System.Engine.WorldPartition.RunBuilder.HLODBuildRefusesWorldNotOpenInEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionSubsystemHLODBuildRefusesWorldNotOpenTest::RunTest(const FString& Parameters)
{
	// The build unloads the open world and reopens the given one, so another editor world must be refused before anything changes
	UWorld* WorldNotOpen = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false, TEXT("HLODBuildWorldNotOpen"));
	ON_SCOPE_EXIT
	{
		WorldNotOpen->DestroyWorld(/*bInformEngineOfWorld=*/false);
	};

	AddExpectedError(TEXT("isn't the world open in the editor"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("HLOD build of a world not open in the editor succeeded"), UWorldPartitionSubsystem::BuildHLODs(WorldNotOpen));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionHLODActorDirtyTestOnInactiveWorldTest, "System.Engine.WorldPartition.HLOD.DirtyTestRunsOnInactiveWorld", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionHLODActorDirtyTestOnInactiveWorldTest::RunTest(const FString& Parameters)
{
	// Level HLODs are tested for being out of date in their LOD level, which can be a world loaded as an inactive asset
	const UWorld* SourceLevel = LoadObject<UWorld>(nullptr, TEXT("/Engine/Maps/Entry.Entry"));
	if (!TestNotNull(TEXT("Source level"), SourceLevel))
	{
		return false;
	}

	UWorld* InactiveWorld = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld=*/false, TEXT("HLODDirtyTestInactiveWorld"));
	ON_SCOPE_EXIT
	{
		InactiveWorld->DestroyWorld(/*bInformEngineOfWorld=*/false);
	};

	AWorldPartitionHLOD* HLODActor = InactiveWorld->SpawnActor<AWorldPartitionHLOD>();
	if (!TestNotNull(TEXT("HLOD actor"), HLODActor))
	{
		return false;
	}

	UWorldPartitionHLODSourceActorsFromLevel* SourceActors = NewObject<UWorldPartitionHLODSourceActorsFromLevel>(HLODActor);
	SourceActors->SetSourceLevel(SourceLevel);
	HLODActor->SetSourceActors(SourceActors);

	// The dirty test runs instead of being refused with a script error, which would fail this test
	HLODActor->ShouldBuildHLOD();
	return true;
}

#endif
