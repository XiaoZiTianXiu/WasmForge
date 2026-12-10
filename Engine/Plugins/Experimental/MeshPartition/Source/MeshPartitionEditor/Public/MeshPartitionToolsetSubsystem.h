// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "MeshPartitionBuildPerfStats.h"	// MeshPartition::FBuildPerfStats
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"	// UE::Toolset::FToolsetRegistration
#include "Templates/UniquePtr.h"

#include "MeshPartitionToolsetSubsystem.generated.h"

#define UE_API MESHPARTITIONEDITOR_API

namespace UE::MeshPartition
{
class AMeshPartition;
class APreviewSection;
class UModifierComponent;

UCLASS(MinimalAPI)
class UMeshPartitionToolsetSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()
public:
	// Begin UEditorSubsystem implementation
	UE_API virtual void Initialize(FSubsystemCollectionBase& InCollection) override;
	UE_API virtual void Deinitialize() override;
	// End UEditorSubsystem implementation

	// Begin IToolsetProvider implementation
	// Tools operate on the live editor subsystem, not on the class default object.
	virtual bool UsesInstanceDispatch() const override { return true; }
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	// End IToolsetProvider implementation

	/** @return The world the toolset operates on: the current editor world, or nullptr if there is none. */
	UE_API UWorld* GetEditorWorld() const;

	/**
	* Create a rectangular Mesh Partition in the current editor world, partitioned into a grid of sections.
	*
	* @param InMeshSize                  World space size of the generated mesh in X/Y.
	* @param InMeshResolution            Number of quads in X/Y for the whole generated mesh.
	* @param InSectionsResolution        Number of sections in X/Y. If either component is <= 0, the section layout is computed automatically from MaxTrianglesPerSection.
	* @param InMaxTrianglesPerSection    Maximum number of triangles per section, only used when SectionsResolution is computed automatically.
	* @param InLocationVolumesResolution Number of location volumes in X/Y to spawn and attach to the Mesh Partition. Zero (default) spawns none.
	* @param InTransform                 Placement of the generated mesh (centered on the transform origin).
	* @param bInSaveAndUnload            Save and unload sections as they are created. Requires a saved, world partitioned level. Resets the undo buffer.
	* @param InExistingMeshPartition     If set, the generated sections are added to this Mesh Partition instead of spawning a new one. Must belong to the current editor world.
	* @return The created (or existing) Mesh Partition, or nullptr on failure. Errors are reported as script errors (raised as exceptions in Python).
	*/
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"), Category="MeshPartition")
	UE_API AMeshPartition* CreateRectangleMeshPartition(
		FVector2D InMeshSize,
		FIntPoint InMeshResolution,
		FIntPoint InSectionsResolution = FIntPoint(),
		int32 InMaxTrianglesPerSection = 500000,
		FIntPoint InLocationVolumesResolution = FIntPoint(),
		const FTransform& InTransform = FTransform(),
		bool bInSaveAndUnload = false,
		AMeshPartition* InExistingMeshPartition = nullptr);

	/**
	 * Returns the list of loaded modifiers affecting the supplied world-space bounds,
	 * including base modifiers and chained dependencies from the current build-group registry.
	 * @param MeshPartition The Mesh Partition to query. Must have an editor component.
	 * @param Bounds Boxes in world-space centimeters.
	 * @return The unique affecting modifiers, in no particular order. An invalid MeshPartition raises a script error and returns an empty array.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MeshPartitionToolset")
	UE_API TArray<UModifierComponent*> GetModifiersAffectingBounds(AMeshPartition* InMeshPartition, const TArray<FBox>& InBounds) const;

	/**
	 * Returns true while preview work resulting from, or involving, the modifier is unfinished.
	 * Poll after mutating the modifier, letting the editor tick, until this returns false.
	 * @param Modifier The modifier to query.
	 * @return True if preview work for the modifier is pending. An invalid Modifier raises a script error and returns false.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MeshPartitionToolset")
	UE_API bool IsModifierPreviewBuildPending(UModifierComponent* InModifier) const;

private:
	/** Keeps this class registered as a toolset while the subsystem is initialized. */
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};
} // namespace UE::MeshPartition

#undef UE_API
