// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "SkeletalMeshToolset.generated.h"

class UAsyncImportResult;
class UMaterialInterface;
class UPhysicsAsset;
class USkeletalMesh;
class USkeletalMeshEditorSubsystem;
class USkeletalMeshSocket;
class USkeleton;

/**
 * Imports mesh files as SkeletalMesh assets, and inspects and modifies a SkeletalMesh's LODs,
 * materials, bone hierarchy, physics asset, morph targets, and sockets.
 */
UCLASS(BlueprintType, MinimalAPI)
class USkeletalMeshToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Imports a mesh file from disk as a SkeletalMesh asset.
	 *
	 * Imports through Interchange with the project's import settings for the file's format, as
	 * an editor import does, changed only by the options below, whose defaults match the
	 * editor's. Supports the mesh formats Interchange imports, such as FBX and glTF
	 * (.glb / .gltf).
	 *
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source mesh file on disk.
	 * @param Skeleton An existing skeleton to bind the imported mesh to. When null, the project's
	 *        pipeline decides, as in an editor import: by default a new Skeleton asset is created
	 *        alongside the mesh, or, if the pipeline auto-selects skeletons, one already in
	 *        FolderPath is used.
	 * @param bImportMaterials When true, create Material assets for any materials referenced in
	 *        the file. When false, the imported mesh has no materials assigned.
	 * @param bImportTextures When true, create Texture2D assets for any textures referenced by
	 *        the imported materials. Only effective when bImportMaterials is true.
	 * @param bImportAnimations When true, create AnimSequence assets for any animations contained
	 *        in the file.
	 * @param bCreatePhysicsAsset When true, create a PhysicsAsset bound to the imported mesh's
	 *        skeleton.
	 * @param bReplaceExisting Overwrite existing assets the import would produce instead of failing.
	 * @param bSave Save the imported assets; otherwise they are left unsaved.
	 * @return A pending result that completes with the assets the import produced: the
	 *         SkeletalMesh plus, depending on the options, a newly created Skeleton (when none was
	 *         supplied or found), a PhysicsAsset, AnimSequences, Materials, and Texture2Ds, in no particular
	 *         order, so filter by type rather than relying on position.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static UAsyncImportResult* ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		USkeleton* Skeleton = nullptr, bool bImportMaterials = true, bool bImportTextures = true,
		bool bImportAnimations = true, bool bCreatePhysicsAsset = true,
		bool bReplaceExisting = false, bool bSave = false);

	/**
	 * Returns the number of LODs in a skeletal mesh asset.
	 * @param Mesh The skeletal mesh asset to query.
	 * @return The number of LODs.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static int32 GetLodCount(USkeletalMesh* Mesh);

	/**
	 * Returns the number of vertices in a specific LOD of a skeletal mesh.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param LodIndex The LOD index to query. Defaults to 0 (highest quality).
	 * @return The number of vertices in the specified LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static int32 GetVertexCount(USkeletalMesh* Mesh, int32 LodIndex = 0);

	/**
	 * Returns the number of sections in a specific LOD of a skeletal mesh.
	 *
	 * Sections correspond to individual material slots rendered by a single draw call. A mesh
	 * may have more sections than material slots if multiple sections share the same material.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @param LodIndex The LOD index to query. Defaults to 0 (highest quality).
	 * @return The number of sections in the specified LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static int32 GetSectionCount(USkeletalMesh* Mesh, int32 LodIndex = 0);

	/**
	 * Returns the local-space bounding volume of a skeletal mesh.
	 *
	 * The bounds represent the reference pose and do not account for animation.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return The local-space bounding volume as a combined box and sphere.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static FBoxSphereBounds GetBounds(USkeletalMesh* Mesh);

	/**
	 * Returns the skeleton asset associated with a skeletal mesh.
	 *
	 * The skeleton defines the bone hierarchy shared across all meshes and animations that use it.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return The skeleton asset bound to this mesh.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static USkeleton* GetSkeleton(USkeletalMesh* Mesh);

	/**
	 * Returns the names of all bones in a skeletal mesh in hierarchy order.
	 *
	 * Bone names are used to target specific bones for socket attachment, physics constraints,
	 * and animation retargeting.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return A list of bone names in skeleton order (root first).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static TArray<FString> GetBoneNames(USkeletalMesh* Mesh);

	/**
	 * Returns the name of a bone's parent, or an empty string for the root bone.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param BoneName The name of the bone to query.
	 * @return The parent bone name, or "" if the bone is the root.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static FString GetBoneParent(USkeletalMesh* Mesh, const FString& BoneName);

	/**
	 * Returns the direct children of a bone.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param BoneName The name of the bone to query.
	 * @return A list of direct child bone names, or an empty list for leaf bones.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static TArray<FString> GetBoneChildren(USkeletalMesh* Mesh, const FString& BoneName);

	/**
	 * Returns the names of all material slots in a skeletal mesh.
	 *
	 * Material slot names are used when assigning materials to specific parts of the mesh. Use
	 * these names with GetMaterial and SetMaterial.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return A list of material slot names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static TArray<FString> GetMaterialSlots(USkeletalMesh* Mesh);

	/**
	 * Returns the material assigned to a named slot on a skeletal mesh.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param SlotName The name of the material slot to query.
	 * @return The material assigned to the slot.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static UMaterialInterface* GetMaterial(USkeletalMesh* Mesh, const FString& SlotName);

	/**
	 * Assigns a material to a named slot on a skeletal mesh asset.
	 *
	 * This affects all instances of the mesh that do not override the slot material.
	 *
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param SlotName The name of the material slot to assign to.
	 * @param Material The material to assign.
	 * @return True if the material was assigned successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static bool SetMaterial(USkeletalMesh* Mesh, const FString& SlotName, UMaterialInterface* Material);

	/**
	 * Returns the physics asset assigned to a skeletal mesh.
	 *
	 * The physics asset defines the collision bodies and constraints used for ragdoll simulation
	 * and per-bone physics.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return The physics asset assigned to this mesh.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static UPhysicsAsset* GetPhysicsAsset(USkeletalMesh* Mesh);

	/**
	 * Assigns a physics asset to a skeletal mesh.
	 *
	 * The physics asset must be compatible with the mesh's skeleton. Use this to swap physics
	 * assets or assign one to a mesh that has none.
	 *
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param PhysicsAsset The physics asset to assign.
	 * @return True if the physics asset was assigned successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static bool AssignPhysicsAsset(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset);

	/**
	 * Returns the names of all morph targets on a skeletal mesh.
	 *
	 * Morph targets (blend shapes) are per-vertex offsets used to deform the mesh, commonly used
	 * for facial expressions and cloth simulation.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return A list of morph target names, or an empty list if none exist.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static TArray<FString> GetMorphTargetNames(USkeletalMesh* Mesh);

	/**
	 * Adds a named socket to a skeletal mesh attached to a bone.
	 *
	 * Sockets are named attachment points used to attach weapons, accessories, or effects at a
	 * consistent position relative to a bone.
	 *
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param SocketName The name to give the new socket.
	 * @param BoneName The name of the bone to attach the socket to.
	 * @return The newly created socket.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static USkeletalMeshSocket* AddSocket(USkeletalMesh* Mesh, const FString& SocketName, const FString& BoneName);

	/**
	 * Returns the names of all sockets on a skeletal mesh.
	 *
	 * Sockets are named attachment points parented to bones. They are used to attach weapons,
	 * accessories, or effects at a consistent location.
	 *
	 * @param Mesh The skeletal mesh asset to query.
	 * @return A list of socket names, or an empty list if none exist.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static TArray<FString> GetSocketNames(USkeletalMesh* Mesh);

	/**
	 * Returns the name of the bone that a socket is attached to.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param SocketName The name of the socket to query.
	 * @return The name of the parent bone.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static FString GetSocketBone(USkeletalMesh* Mesh, const FString& SocketName);

	/**
	 * Returns the local transform of a socket relative to its parent bone.
	 * @param Mesh The skeletal mesh asset to query.
	 * @param SocketName The name of the socket to query.
	 * @return The socket's local transform (translation, rotation, scale).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "SkeletalMeshToolset")
	static FTransform GetSocketTransform(USkeletalMesh* Mesh, const FString& SocketName);

	/**
	 * Sets the local transform of a socket relative to its parent bone. Anything not provided keeps
	 * its current value.
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param SocketName The name of the socket to modify.
	 * @param Translation The new local position, or unset to keep the current one.
	 * @param Rotation The new local rotation, or unset to keep the current one.
	 * @param Scale The new local scale, or unset to keep the current one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static void SetSocketTransform(
		USkeletalMesh* Mesh, const FString& SocketName, TOptional<FVector> Translation, TOptional<FRotator> Rotation,
		TOptional<FVector> Scale);

	/**
	 * Removes a named socket from a skeletal mesh.
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param SocketName The name of the socket to remove.
	 * @return True if the socket was removed successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static bool RemoveSocket(USkeletalMesh* Mesh, const FString& SocketName);

	/**
	 * Renames a socket on a skeletal mesh.
	 * @param Mesh The skeletal mesh asset to modify.
	 * @param OldName The current name of the socket.
	 * @param NewName The new name to give the socket.
	 * @return True if the socket was renamed successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SkeletalMeshToolset")
	static bool RenameSocket(USkeletalMesh* Mesh, const FString& OldName, const FString& NewName);

private:
	/** Returns false and raises if LodIndex is not valid for Mesh. */
	static bool ValidateLodIndex(USkeletalMesh* Mesh, int32 LodIndex);

	/** Returns the index of a named material slot, raising an error and returning INDEX_NONE if not found. */
	static int32 GetMaterialSlotIndex(const USkeletalMesh* Mesh, const FString& SlotName);

	/** Returns false and raises if BoneName does not exist in Mesh's skeleton. */
	static bool ValidateBoneName(USkeletalMesh* Mesh, const FString& BoneName);

	/**
	 * Returns Mesh's bone names in hierarchy order, or an unset TOptional if GetSkeleton already
	 * raised (e.g. Mesh has no skeleton assigned) -- distinct from a real, valid, empty result, so
	 * callers can tell "already raised, stop" from "here are the (possibly empty) bone names" and
	 * avoid raising a second, misleading error on top of the real one.
	 */
	static TOptional<TArray<FString>> TryGetBoneNames(USkeletalMesh* Mesh);

	/** Returns the socket with the given name, raising an error and returning null if not found. */
	static USkeletalMeshSocket* FindSocket(USkeletalMesh* Mesh, const FString& SocketName);

	/** Returns the skeletal mesh editor subsystem, raising and returning null if unavailable. */
	static USkeletalMeshEditorSubsystem* GetSmes();

	friend class FSkeletalMeshToolsetSpec;
};
