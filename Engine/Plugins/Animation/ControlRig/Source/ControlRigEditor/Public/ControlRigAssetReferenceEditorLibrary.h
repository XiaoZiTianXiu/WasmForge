// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ControlRigAssetReference.h"
#include "ControlRigAssetReferenceEditorLibrary.generated.h"

#define UE_API CONTROLRIGEDITOR_API

class AActor;

UCLASS(MinimalAPI)
class UControlRigAssetReferenceEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/**
	 * Spawns a temporary editor-world actor configured from a Control Rig reference, using the
	 * same actor-factory path (UActorFactorySkeletalMesh + Control Rig's registered delegates)
	 * that drag-into-level uses. Intended primarily for feeding the spawned actor into
	 * ULevelSequenceEditorSubsystem::AddSpawnableFromInstance. The CALLER OWNS CLEANUP of the
	 * returned actor — call DestroyActor on it once the spawnable has been added.
	 *
	 * bTransient (default true) marks the actor RF_Transient before the factory's post-spawn
	 * delegates fire, suppressing FControlRigAssetActions::PostSpawningSkeletalMeshActor's
	 * auto-Level-Sequence creation side effect. Pass false only if you actually want that
	 * side effect.
	 *
	 * Returns nullptr if neither branch of InRef has a resolvable asset, or if invoked outside
	 * the editor.
	 */
	UFUNCTION(BlueprintCallable, Category="Animation|ControlRig", meta=(DisplayName="Spawn Actor From Control Rig Reference (Strong)"))
	static UE_API AActor* SpawnActorFromControlRigStrongReference(const FControlRigAssetStrongReference& InRef, bool bTransient = true);

	/** Soft-reference variant: blocking-loads InRef and forwards to SpawnActorFromControlRigStrongReference. */
	UFUNCTION(BlueprintCallable, Category="Animation|ControlRig", meta=(DisplayName="Spawn Actor From Control Rig Reference (Soft)"))
	static UE_API AActor* SpawnActorFromControlRigSoftReference(const FControlRigAssetSoftReference& InRef, bool bTransient = true);
};

#undef UE_API
