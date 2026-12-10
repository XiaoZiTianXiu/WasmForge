// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "BodySetupEnums.h"
#include "PerQualityLevelProperties.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "StaticMeshToolset.generated.h"

class UAsyncImportResult;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshEditorSubsystem;
struct FMeshNaniteSettings;

/**
 * Imports mesh files as StaticMesh assets, and inspects and modifies StaticMesh LODs,
 * materials, collision, Nanite, and per-quality-level Min LOD settings.
 */
UCLASS(BlueprintType, MinimalAPI)
class UStaticMeshToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Imports a mesh file from disk as a StaticMesh asset.
	 *
	 * Imports through Interchange with the project's import settings for the file's format, as
	 * an editor import does, changed only by the options below, whose defaults match the
	 * editor's. Supports the mesh formats Interchange imports, such as FBX, OBJ, and glTF
	 * (.glb / .gltf).
	 *
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source mesh file on disk.
	 * @param bImportMaterials When true, create Material assets for materials referenced in the
	 *        file; when false, meshes import with no materials assigned.
	 * @param bImportTextures When true, create Texture2D assets for textures referenced by
	 *        imported materials; only effective when bImportMaterials is true.
	 * @param bCombineMeshes When true, all meshes in the file merge into a single StaticMesh; when
	 *        false, each mesh produces its own.
	 * @param bReplaceExisting Overwrite existing assets the import would produce instead of failing.
	 * @param bSave Save the imported assets; otherwise they are left unsaved.
	 * @param ImportUniformScale Uniform scale applied to the geometry as it is imported, so a file
	 *        exported in the wrong units is corrected by the one import build rather than by a
	 *        second build afterwards. Must be greater than zero.
	 * @param bRecomputeNormals When true, normals in the file are ignored and recomputed; when
	 *        false, the file's normals are kept.
	 * @param bImportCollision When true, collision shapes in the file are imported, and a
	 *        fallback is generated when it has none; when false, the mesh gets no collision.
	 * @return A pending result that completes with the assets the import produced: the
	 *         StaticMeshes plus any Materials and Texture2Ds, in no particular order, so filter by
	 *         type rather than relying on position.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static UAsyncImportResult* ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		bool bImportMaterials = true, bool bImportTextures = true, bool bCombineMeshes = false,
		bool bReplaceExisting = false, bool bSave = false, float ImportUniformScale = 1.0f,
		bool bRecomputeNormals = true, bool bImportCollision = true);

	/**
	 * Returns the number of LODs in a static mesh asset.
	 * @param Mesh The static mesh asset to query.
	 * @return The number of LODs.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static int32 GetLodCount(UStaticMesh* Mesh);

	/**
	 * Returns the number of triangles in a specific LOD of a static mesh.
	 * @param Mesh The static mesh asset to query.
	 * @param LodIndex The LOD index to query. Defaults to 0 (highest quality).
	 * @return The number of triangles in the specified LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static int32 GetTriangleCount(UStaticMesh* Mesh, int32 LodIndex = 0);

	/**
	 * Returns the number of vertices in a specific LOD of a static mesh.
	 * @param Mesh The static mesh asset to query.
	 * @param LodIndex The LOD index to query. Defaults to 0 (highest quality).
	 * @return The number of vertices in the specified LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static int32 GetVertexCount(UStaticMesh* Mesh, int32 LodIndex = 0);

	/**
	 * Returns the local-space bounding box of a static mesh.
	 * @param Mesh The static mesh asset to query.
	 * @return The local-space axis-aligned bounding box.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static FBox GetBounds(UStaticMesh* Mesh);

	/**
	 * Returns the names of all material slots in a static mesh.
	 *
	 * Material slot names are used when assigning materials to specific parts of the mesh. Use
	 * these names with GetMaterial and SetMaterial.
	 *
	 * @param Mesh The static mesh asset to query.
	 * @return A list of material slot names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static TArray<FString> GetMaterialSlots(UStaticMesh* Mesh);

	/**
	 * Returns the material assigned to a named slot on a static mesh.
	 * @param Mesh The static mesh asset to query.
	 * @param SlotName The name of the material slot to query.
	 * @return The material assigned to the slot.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static UMaterialInterface* GetMaterial(UStaticMesh* Mesh, const FString& SlotName);

	/**
	 * Assigns a material to a named slot on a static mesh asset.
	 *
	 * This affects all instances of the mesh that do not override the slot material.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param SlotName The name of the material slot to assign to.
	 * @param Material The material to assign.
	 * @return True if the material was assigned successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static bool SetMaterial(UStaticMesh* Mesh, const FString& SlotName, UMaterialInterface* Material);

	/**
	 * Returns the screen-size thresholds at which each LOD becomes active.
	 *
	 * Screen size is a ratio of the mesh's screen height to the viewport height. A value of 1.0
	 * means the mesh fills the full viewport height; values above 1.0 are valid and mean the
	 * mesh must appear larger than the viewport before the next LOD activates. Each LOD
	 * activates when the mesh appears smaller than its threshold.
	 *
	 * @param Mesh The static mesh asset to query.
	 * @return A list of screen-size threshold values, one per LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static TArray<float> GetLodThresholds(UStaticMesh* Mesh);

	/**
	 * Sets the screen-size thresholds at which each LOD becomes active.
	 *
	 * Thresholds must be in strictly descending order (LOD 0 has the largest threshold), and
	 * there must be exactly one threshold per LOD.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param Thresholds Screen-size threshold values, one per LOD, in descending order.
	 * @return True if the thresholds were applied successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static bool SetLodThresholds(UStaticMesh* Mesh, const TArray<float>& Thresholds);

	/**
	 * Auto-generates LODs for a static mesh using triangle reduction.
	 *
	 * Each entry in TrianglePercents creates one additional LOD. The value is the fraction of
	 * triangles to keep relative to LOD 0, from just above 0.0 (nearly empty) to 1.0 (full
	 * detail). For example, [0.5, 0.25] creates LOD1 with 50% of the original triangles and LOD2
	 * with 25%.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param TrianglePercents Triangle retention fraction for each generated LOD.
	 * @return The total number of LODs after the operation, including LOD 0.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static int32 GenerateLods(UStaticMesh* Mesh, const TArray<float>& TrianglePercents);

	/**
	 * Removes all auto-generated LODs from a static mesh, keeping only LOD 0.
	 * @param Mesh The static mesh asset to modify.
	 * @return True if LODs were removed successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static bool RemoveLods(UStaticMesh* Mesh);

	/**
	 * Generates convex hull collision shapes for a static mesh.
	 *
	 * Convex hulls provide accurate collision for physics simulation. More hulls improve
	 * accuracy but increase runtime cost. Replaces any existing collision.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param HullCount The number of convex hulls to generate.
	 * @param MaxHullVerts The maximum number of vertices per hull.
	 * @param HullPrecision Controls the voxel precision of the decomposition.
	 * @return True if convex collision was generated successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static bool GenerateConvexCollisions(
		UStaticMesh* Mesh, int32 HullCount = 4, int32 MaxHullVerts = 16, int32 HullPrecision = 100000);

	/**
	 * Removes all collision shapes from a static mesh.
	 * @param Mesh The static mesh asset to modify.
	 * @return True if all collision shapes were removed.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static bool RemoveCollisions(UStaticMesh* Mesh);

	/**
	 * Returns the collision trace behavior of a static mesh.
	 * @param Mesh The static mesh asset to query.
	 * @return The mesh's collision trace behavior. CTF_UseDefault defers to the project's
	 *         DefaultShapeComplexity setting.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static TEnumAsByte<ECollisionTraceFlag> GetCollisionComplexity(UStaticMesh* Mesh);

	/**
	 * Sets the collision trace behavior of a static mesh.
	 * @param Mesh The static mesh asset to modify.
	 * @param Complexity The collision trace behavior to apply. CTF_UseDefault defers to the
	 *        project's DefaultShapeComplexity setting.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static void SetCollisionComplexity(UStaticMesh* Mesh, TEnumAsByte<ECollisionTraceFlag> Complexity);

	/**
	 * Returns the per-quality-level Min LOD overrides for a static mesh.
	 *
	 * Min LOD is the smallest LOD index the mesh may render, forcing lower hardware quality
	 * tiers to skip its higher-detail, more expensive LODs.
	 *
	 * @param Mesh The static mesh asset to query.
	 * @return A mapping of quality level to its overridden Min LOD. A quality level absent from
	 *         the mapping has no override and falls back to GetQualityLevelMinLodDefault.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static TMap<EPerQualityLevels, int32> GetQualityLevelMinLod(UStaticMesh* Mesh);

	/**
	 * Returns the fallback Min LOD for quality levels with no explicit override.
	 * @param Mesh The static mesh asset to query.
	 * @return The fallback Min LOD.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static int32 GetQualityLevelMinLodDefault(UStaticMesh* Mesh);

	/**
	 * Merges per-quality-level Min LOD overrides into a static mesh.
	 *
	 * Quality levels not listed in Overrides keep their current value; pass -1 to clear a
	 * level's override. Leaves the fallback Min LOD unchanged.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param Overrides Mapping of quality level to Min LOD override, or -1 to clear that level's override.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static void SetQualityLevelMinLod(UStaticMesh* Mesh, const TMap<EPerQualityLevels, int32>& Overrides);

	/**
	 * Sets the fallback Min LOD for quality levels with no explicit override.
	 *
	 * Leaves existing per-quality-level overrides unchanged.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param Default Fallback Min LOD for quality levels with no explicit override.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static void SetQualityLevelMinLodDefault(UStaticMesh* Mesh, int32 Default);

	/**
	 * Returns whether this is a Nanite mesh.
	 *
	 * This reflects the mesh's current state, so it may briefly lag behind a just-changed Nanite
	 * setting while a background rebuild finishes.
	 *
	 * @param Mesh The static mesh asset to query.
	 * @return True if this is a Nanite mesh.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StaticMeshToolset")
	static bool IsNaniteMesh(UStaticMesh* Mesh);

	/**
	 * Enables or disables Nanite for a static mesh.
	 *
	 * Changing this setting triggers a mesh rebuild. Nanite is most beneficial for high-polygon
	 * meshes. Low-polygon meshes may not benefit from Nanite.
	 *
	 * @param Mesh The static mesh asset to modify.
	 * @param bEnabled True to enable Nanite, false to disable it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StaticMeshToolset")
	static void SetNaniteEnabled(UStaticMesh* Mesh, bool bEnabled);

private:
	/** Returns the index of a named material slot, raising an error and returning INDEX_NONE if not found. */
	static int32 GetMaterialSlotIndex(const UStaticMesh* Mesh, const FString& SlotName);

	/** Returns false and raises if LodIndex is not valid for Mesh. */
	static bool ValidateLodIndex(const UStaticMesh* Mesh, int32 LodIndex);

	/** Returns false and raises if TrianglePercents is empty or has an out-of-range entry. */
	static bool ValidateTrianglePercents(const TArray<float>& TrianglePercents);

	/** Returns false and raises unless MinLod is non-negative or equal to ClearValue. */
	static bool ValidateMinLod(int32 MinLod, TOptional<int32> ClearValue = TOptional<int32>());

	/** Returns the static mesh editor subsystem, raising and returning null if unavailable. */
	static UStaticMeshEditorSubsystem* GetSmes();

	friend class FStaticMeshToolsetSpec;
};
