// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Dom/JsonValue.h"

class AActor;
class UActorComponent;
class UAsyncImportResult;
class UBlueprint;
class UClass;
class UInterchangeGenericAssetsPipeline;
class UObject;
struct FSubobjectDataHandle;

namespace UE::EditorToolset
{
	/**
	 * Returns whether a write to Object is allowed. Object may be an actor, or an actor component
	 * (in which case its owning actor is checked).
	 *
	 * Raises if Object (or its owning actor) sits inside a level instance that is not currently
	 * being edited.
	 */
	bool RequireEditable(UObject* Object);

	/**
	 * Brings the world transforms and bounds of Object's unregistered scene components up to date,
	 * without registering them. Object may be an actor (all of its components), or an actor component
	 * (that component, unless its owning actor is unregistered, in which case all of the actor's).
	 *
	 * Call it before any world-space read or write of a caller-supplied actor or component, such as one
	 * in a level that is loaded but not open. Registered components and templates are left alone.
	 * Components attached to a socket of an unregistered skinned mesh are not placed correctly.
	 */
	void ReconcileWorldTransform(UObject* Object);

	/**
	 * Returns the world-space box around Actor's primitive components, colliding or not, as
	 * AActor::GetActorBounds does. Unlike it, also correct for an actor whose components are not
	 * registered (see ReconcileWorldTransform), counting the components that registering would.
	 */
	FBox GetActorBounds(AActor* Actor);

	/**
	 * Updates the position, rotation, and/or scale of an actor.
	 *
	 * Raises if Actor is a blueprint actor with no root component.
	 */
	void SetActorTransform(AActor* Actor, const FTransform& Xform, bool bWorldSpace);

	/**
	 * Returns a human-readable text diff between two actors' canonical state.
	 *
	 * Raises if OldActor or NewActor is null.
	 */
	FString DiffActors(AActor* OldActor, AActor* NewActor);

	/**
	 * Adds a component of ComponentType named Name to Owner, which may be an actor instance, a
	 * Blueprint, or a SceneComponent (to attach as a child of that component).
	 *
	 * Raises if Owner is null, ComponentType is not an ActorComponent subclass, or the underlying
	 * subobject creation fails.
	 *
	 * If UndoDescription is not empty, the edit is recorded as one undo transaction with that title,
	 * opened once the arguments check out. Otherwise it records none of its own, so a caller can
	 * wrap it in a transaction.
	 */
	UActorComponent* AddComponent(
		UObject* Owner, UClass* ComponentType, const FString& Name, const FText& UndoDescription = FText::GetEmpty());

	/**
	 * Adds a new component subobject as a child of BaseHandle, renames it to Name, and returns the
	 * new component.
	 *
	 * Raises and returns nullptr if the SubobjectDataSubsystem reports a failure (e.g. Blueprint
	 * has no SimpleConstructionScript).
	 */
	UActorComponent* AddComponentSubobject(
		const FSubobjectDataHandle& BaseHandle, UClass* ComponentType, const FString& Name, UBlueprint* Blueprint);

	/**
	 * Imports a mesh file through Interchange with the pipelines an editor import of it uses (the
	 * project's default pipeline stack for its format), so the import differs from an editor
	 * import only in the options applied here.
	 *
	 * Configure adjusts the stack's generic assets pipeline, where the mesh and animation options
	 * live, after bImportMaterials and bImportTextures are applied to it. When that pipeline places
	 * assets in subfolders, FolderPath/AssetName is not checked for conflicts, leaving them to
	 * Interchange as an editor import does.
	 *
	 * The result holds an error if SourceFile is not a mesh format Interchange imports, or if the
	 * stack has no generic assets pipeline to apply the options to.
	 */
	UAsyncImportResult* ImportMeshFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		bool bImportMaterials, bool bImportTextures, bool bReplaceExisting, bool bSave, UClass* MeshClass,
		TFunctionRef<void(UInterchangeGenericAssetsPipeline& Pipeline)> Configure);
}
