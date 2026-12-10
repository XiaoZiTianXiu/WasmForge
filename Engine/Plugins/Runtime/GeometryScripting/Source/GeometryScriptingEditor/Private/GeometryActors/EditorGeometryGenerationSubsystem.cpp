// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryActors/EditorGeometryGenerationSubsystem.h"
#include "GeometryActors/GeneratedDynamicMeshActor.h"
#include "Components/SceneComponent.h"
#include "Editor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorGeometryGenerationSubsystem)


void UEditorGeometryGenerationManager::Tick(float DeltaTime)
{
	// rebuild all valid generated actors, if necessary
	// note: we have a separate to-rebuild array in case the process of the rebuild modifies the ActiveGeneratedActors array
	TArray<AGeneratedDynamicMeshActor*> ToRebuild;
	for (AGeneratedDynamicMeshActor* Actor : ActiveGeneratedActors)
	{
		if (Actor->IsValidLowLevel() && IsValid(Actor) && !Actor->IsUnreachable() && Actor->GetLevel() != nullptr && Actor->WantsRebuild())
		{
			ToRebuild.Add(Actor);
		}
	}
	for (AGeneratedDynamicMeshActor* Actor : ToRebuild)
	{
		Actor->ExecuteRebuildGeneratedMeshIfPending();
	}
}

bool UEditorGeometryGenerationManager::IsTickable() const
{
	return (ActiveGeneratedActors.Num() > 0);
}

TStatId UEditorGeometryGenerationManager::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEditorGeometryGenerationManager, STATGROUP_Tickables);
}


void UEditorGeometryGenerationManager::Shutdown()
{
	ActiveGeneratedActors.Reset();
}

void UEditorGeometryGenerationManager::RegisterGeneratedMeshActor(AGeneratedDynamicMeshActor* Actor)
{
	ActiveGeneratedActors.Add(Actor);
}

void UEditorGeometryGenerationManager::UnregisterGeneratedMeshActor(AGeneratedDynamicMeshActor* Actor)
{
	ActiveGeneratedActors.Remove(Actor);
}




bool UEditorGeometryGenerationSubsystem::bIsShuttingDown = false;


void UEditorGeometryGenerationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	GenerationManager = NewObject<UEditorGeometryGenerationManager>(this);

	GEditor->OnEditorClose().AddUObject(this, &UEditorGeometryGenerationSubsystem::OnShutdown);
	FCoreDelegates::OnEnginePreExit.AddUObject(this, &UEditorGeometryGenerationSubsystem::OnShutdown);
	GEditor->OnEndObjectMovement().AddUObject(this, &UEditorGeometryGenerationSubsystem::OnEndObjectMovement);
}

void UEditorGeometryGenerationSubsystem::Deinitialize()
{
	GEditor->OnEditorClose().RemoveAll(this);
	FCoreDelegates::OnEnginePreExit.RemoveAll(this);
	GEditor->OnEndObjectMovement().RemoveAll(this);
	bIsShuttingDown = true;

	if (GenerationManager)
	{
		GenerationManager->Shutdown();
		GenerationManager = nullptr;
	}
}


void UEditorGeometryGenerationSubsystem::OnShutdown()
{
	bIsShuttingDown = true;
}

void UEditorGeometryGenerationSubsystem::OnEndObjectMovement(UObject& InObject)
{
	// Moving an actor with the editor gizmo reruns its construction scripts, however moving an individual component does not.
	// Catch component moves here and mark the owner for rebuild.

	const USceneComponent* const MovedComponent = Cast<USceneComponent>(&InObject);
	if (MovedComponent == nullptr)
	{
		return;
	}

	AGeneratedDynamicMeshActor* const OwningActor = Cast<AGeneratedDynamicMeshActor>(MovedComponent->GetOwner());
	if (OwningActor != nullptr)
	{
		OwningActor->MarkForMeshRebuild();
	}
}



bool UEditorGeometryGenerationSubsystem::RegisterGeneratedMeshActor(AGeneratedDynamicMeshActor* Actor)
{
	if (bIsShuttingDown || GEditor == nullptr)		// subsystem no longer exists
	{
		return false;
	}

	UEditorGeometryGenerationSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorGeometryGenerationSubsystem>();
	if (ensure(Subsystem))
	{
		Subsystem->GenerationManager->RegisterGeneratedMeshActor(Actor);
		return true;
	}
	return false;
}

void UEditorGeometryGenerationSubsystem::UnregisterGeneratedMeshActor(AGeneratedDynamicMeshActor* Actor)
{
	if (bIsShuttingDown || GEditor == nullptr)		// subsystem no longer exists
	{
		return;
	}

	UEditorGeometryGenerationSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorGeometryGenerationSubsystem>();
	if (ensure(Subsystem))
	{
		Subsystem->GenerationManager->UnregisterGeneratedMeshActor(Actor);
	}
}



