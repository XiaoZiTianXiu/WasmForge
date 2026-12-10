// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "MeshDescription.h"
#include "DynamicWindSkeletalData.h"

class USkeletalMesh;
struct FDynamicWindMeshBoneData;

namespace UE::DynamicWind
{
	struct FOcclusionRayHit
	{
		float Depth;
		int32 OwnerBone;
		float OpticalDepth;
		float ReceiverWeight = 1.0f;
		int32 InstanceIndex = 0;
		bool bIsWood = false;
		bool bIsFrontFace = true;
	};

	/** Production occlusion accumulator exposed to the module's bake regression tests. */
	void AccumulateOcclusionRayForTesting(
		TConstArrayView<FOcclusionRayHit> SortedHits,
		float RayAreaCm2,
		TArrayView<double> OutIntercepted,
		TArrayView<double> OutUnshielded);

	/**
	 * Settings for analyzing a skeletal mesh.
	 *
	 * Density, LeafArealDensity, LeafOpticalDepth, assembly inclusion, and optional PVE-authored geometry are supplied
	 * by UDynamicWindSkeletalData during the bake. The remaining settings use the defaults below.
	 */
	struct FMeshAnalyzerSettings
	{
		/** Bulk density used to derive mass from cluster volume (kg/m^3). Generic hardwood ~700. */
		float Density = UE::DynamicWind::DefaultWoodDensityKgPerM3;

		/** Optional PVE-authored segment geometry, indexed by bone. Zero length means unavailable. */
		TArray<float> AuthoredSegmentLengthM;
		TArray<TArray<float>> AuthoredRadiusSamplesM;
		TArray<TArray<float>> AuthoredSampleDistancesM;

		/** Vertex must have at least this skin weight on its dominant bone to count toward that bone's cluster. */
		float MinDominantWeight = 0.0f;

		/** Leaf mass per unit surface area (kg/m^2). Leaf mass = this x leaf area. */
		float LeafArealDensity = UE::DynamicWind::DefaultLeafArealDensityKgPerM2;

		/**
		 * Corrects for triangulated foliage counting both faces of a leaf card. A card modelled as two
		 * back-to-back triangles integrates twice the area it presents to any wind direction, so half of
		 * it is geometric double-counting rather than an aerodynamic effect. Applies to leaf area only:
		 * closed wood sections have no coincident back face.
		 */
		float LeafDoubleSidedFactor = 0.5f;

		/**
		 * Direction-independent fraction of the physically effective cluster area that contributes to
		 * aerodynamic loading after self-shadowing within the cluster. Lower values represent denser
		 * crowns; higher values represent more open foliage. Directional variation is supplied separately
		 * by the baked area tensor. Typical values: 0.3-0.6 for sparse foliage, 0.15-0.3 for dense foliage.
		 */
		float SelfOcclusionScale = 0.471f;

		/**
		 * Aerodynamic optical depth of one leaf/thin-shell obstacle crossed by a ray. Transmission
		 * through a single card is exp(-this), so the default 0.4 lets ~67% through. Foliage is porous -- air moves
		 * around and between cards -- which is what separates it from a solid surface.
		 */
		float LeafOpticalDepth = UE::DynamicWind::DefaultLeafOpticalDepth;

		/** Optical depth of one solid wood obstacle. Opaque in effect without producing infinities. */
		float WoodOpticalDepth = 8.0f;

		/**
		 * Optical depth grows without bound as transmission approaches zero, and a spiky log field rings
		 * when projected onto spherical harmonics. Clamping at 5 (~0.7% transmission) costs nothing
		 * aerodynamically and keeps the fit well behaved.
		 */
		float MaxOpticalDepth = 5.0f;

		/** Directions sampled over the FULL sphere by the occlusion trace; wind is not antipodal. */
		int32 OcclusionDirectionCount = 64;

		/** Rays per axis in each direction's orthographic batch. Total rays per direction is the square. */
		int32 OcclusionRaysPerAxis = 96;

		/**
		 * Nominal cross-section radius (meters) used to FLOOR a bone's mass. Bones that own no (or
		 * negligible) skinned geometry -- common for intermediate/helper bones in a dense skeleton, which
		 * are never the dominant skin influence on any triangle -- would otherwise get zero mass, hence
		 * zero inertia and zero stiffness, turning them into free hinges that let their entire child
		 * sub-chain whip in the wind. The floor treats such a bone as a thin rod of this radius over its
		 * length (mass = Density * pi * r^2 * BoneLength) so it gets light-twig stiffness. Bones with real
		 * geometry exceed the floor and are unaffected. 0 disables the floor. Also scales the per-source
		 * thresholds below which an integrated volume is treated as unreliable.
		 */
		float MinBoneCrossSectionRadius = 0.005f;  // 5 mm

		/**
		 * Toggle for folding Nanite assembly geometry into the bake. When false, AssemblySnapshot is
		 * ignored entirely: every bone's mass/drag/COM/CoP come from the base mesh only (useful to
		 * isolate base-mesh behaviour). This field is part of the DDC key hash, so flipping it
		 * re-bakes automatically.
		 */
		bool bIncludeAssemblyGeometry = true;
	};

	/**
	 * Deep copy of one Nanite assembly part's source geometry, captured on the game thread so the
	 * worker-thread bake never touches the referenced UObject.
	 */
	struct FMeshAssemblyPartGeometry
	{
		/** Copy of the part mesh's LOD0 Mesh Description (owned; the source UObject may be GC'd afterward). */
		FMeshDescription MeshDescription;

		/** Material two-sided state captured on the game thread, keyed by mesh material slot name. */
		TMap<FName, uint8> SlotTwoSidedFlags;
	};

	/**
	 * One placed instance of an assembly part, resolved into the base mesh's component space and
	 * attached to a single skeleton bone.
	 */
	struct FMeshAssemblyNodeInstance
	{
		/** Index into FMeshAssemblySnapshot::Parts of the geometry this node instances. */
		int32 PartIndex = INDEX_NONE;

		/** Bone in the base mesh's RefSkeleton this node's mass/area is attributed to (dominant influence). */
		int32 OwnerBoneIndex = INDEX_NONE;

		/** Part-local -> base-mesh component space. Folds in the node transform and, for BoneRelative
		 *  nodes, the weighted component-space bind pose. Multiplying part vertices through this lands
		 *  them in the same space the base-mesh analysis integrates in. */
		FMatrix44f PartToComponent = FMatrix44f::Identity;
	};

	struct FMeshAssemblySnapshot
	{
		TArray<FMeshAssemblyPartGeometry> Parts;
		TArray<FMeshAssemblyNodeInstance> Nodes;

		bool IsEmpty() const { return Nodes.IsEmpty(); }
	};

	/**
	 * Build a game-thread snapshot of a skeletal mesh's Nanite assembly geometry for later
	 * worker-thread integration.
	 *
	 * MUST be called on the game thread: it reads the mesh's cached assembly reference meshes and
	 * copies their source Mesh Descriptions. Callers must have already ensured the mesh and its
	 * assembly dependencies have finished compiling (see USkeletalMesh::HasAnyDependenciesCompiling).
	 *
	 * @param Mesh         The base skeletal mesh whose NaniteAssemblyData is gathered.
	 * @param OutSnapshot  Filled with per-part geometry and per-node placement. Left empty (and true is
	 *                     returned) when the mesh has no assembly data.
	 * @param OutError     Optional human-readable error string when the function returns false.
	 * @return             True on success (including the no-assembly case). False if a referenced part
	 *                     mesh is missing or lacks source geometry.
	 */
	bool GatherAssemblyGeometry(
		const USkeletalMesh* Mesh,
		FMeshAssemblySnapshot& OutSnapshot,
		FString* OutError = nullptr);

	/**
	 * Analyze a skeletal mesh's source geometry (Mesh Description) and produce per-bone
	 * physics data.
	 *
	 * Each vertex is assigned to its dominant bone via skin weights. Triangles count toward
	 * a bone if at least two of their vertices are dominantly weighted to it. Per-bone mass,
	 * surface area, and centroids are integrated from those triangles.
	 *
	 * The base mesh (trunk/branches) is treated as solid wood: mass comes from the magnitude of its
	 * signed-volume integration. Assembly geometry is classified per polygon group, because a single assembly
	 * typically carries both leaf cards and a woody stem. A section is eligible to be wood only if its
	 * net-normal-to-area ratio reads as closed and its volume is non-negligible; among those the
	 * thickest is taken as the structural one and folded in as wood (volume x Density). Everything else
	 * is folded in as thin sheets (area x LeafArealDensity), since signed-volume integration on open
	 * cards gives near-zero mass -- a massless sail -- rather than real leaf mass. A recognised material
	 * slot name can override the geometric verdict to leaf outright, or to wood if the section also
	 * passed the closed-surface gate.
	 *
	 * @param Mesh             The mesh to analyze. Must have source data (Mesh Description) for LOD0.
	 * @param Settings         Densities, clustering thresholds, mass floor and assembly toggle.
	 * @param OutBoneData      Per-bone physics data, sized to RefSkeleton.GetNum().
	 * @param AssemblySnapshot Optional game-thread snapshot of Nanite assembly geometry (see
	 *                         GatherAssemblyGeometry). Null or empty bakes the base mesh only.
	 * @param OutError         Optional human-readable error string when the function returns false.
	 * @return             True on success, false if the mesh is missing source data or has no
	 *                     valid bones.
	 */
	bool AnalyzeSkeletalMesh(
		const USkeletalMesh* Mesh,
		const FMeshAnalyzerSettings& Settings,
		TArray<FDynamicWindMeshBoneData>& OutBoneData,
		const FMeshAssemblySnapshot* AssemblySnapshot = nullptr,
		FString* OutError = nullptr);
}

#endif // WITH_EDITOR
