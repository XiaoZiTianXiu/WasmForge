// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DNAIndexMapping.h"
#include "RigInstance.h"
#include "LODPose.h"
#include "Engine/SkeletalMesh.h"
#include "UAF/Attributes/NamedSetSchema.h"

struct FSharedRigRuntimeContext;
struct FDNAIndexMapping;
struct FReferenceSkeleton;

namespace UE::UAF
{
	/**
	 * Shared DNA context resolved from a skeletal mesh.
	 */
	struct FRigLogicDNAContext
	{
		/** Cached pointer to the shared RigLogic runtime context. */
		TSharedPtr<FSharedRigRuntimeContext> RigRuntimeContext;

		/** Cached pointer to the DNA index mapping. */
		TSharedPtr<FDNAIndexMapping> DNAIndexMapping;

		/** Resolves DNA from a skeletal mesh. Returns false if not available. */
		bool InitFromSkeletalMesh(const USkeletalMesh* SkeletalMesh);
	};

	/** Maps a RigLogic joint index to a bone index in a pose (value bundle's bone transform map). */
	struct FRigLogicBoneMapping
	{
		uint16 RigLogicJointIndex;
		uint16 BoneIndex;   // FAttributeSetIndex stored compactly for cache density
	};

	/** Maps a driver bone from a pose to its RigLogic control attribute indices. */
	struct FDriverJointMapping
	{
		uint16 BoneIndex;   // FAttributeSetIndex stored compactly for cache density
		int32 DNAJointIndex;
		int32 RotationX;
		int32 RotationY;
		int32 RotationZ;
		int32 RotationW;
	};

	/**
	 * Pre-cached curve index mapping: DNA curve element index to FAttributeSetIndex in the float typed set.
	 * Built once during Init, used per frame to avoid repeated FindIndex binary searches.
	 * Elements are in the same order as the source FCachedIndexedCurve's ForEachElement iteration.
	 */
	using FCachedCurveIndexMap = TArray<FAttributeSetIndex>;

	/**
	 * Instance data for the new AnimNode/AnimOp evaluation path.
	 * Pooled per skeletal mesh via FRigLogicInstanceDataPool.
	 */
	struct FRigLogicInstanceData
	{
		/** Shared DNA context (rig runtime context + index mapping + LOD count). */
		FRigLogicDNAContext DNAContext;

		/** Per-LOD bone mappings: RigLogic joint -> pose via FAttributeSetIndex. */
		TArray<TArray<FRigLogicBoneMapping>> BoneMappingsPerLOD;

		/** Per-LOD sparse driver joint mappings (not all quaternion attributes present). */
		TArray<TArray<FDriverJointMapping>> SparseDriverMappingsPerLOD;

		/** Per-LOD dense driver joint mappings (all quaternion attributes guaranteed). */
		TArray<TArray<FDriverJointMapping>> DenseDriverMappingsPerLOD;

		/** Pre-cached curve to pose via FAttributeSetIndex mappings, built once to avoid per-frame FindIndex calls. */
		FCachedCurveIndexMap ControlCurveIndexMap;
		FCachedCurveIndexMap MLMaskCurveIndexMap;
		TArray<FCachedCurveIndexMap> MorphTargetCurveIndexMapPerLOD;
		TArray<FCachedCurveIndexMap> MaskMultiplierCurveIndexMapPerLOD;

		/**
		 * Initialize from a skeletal mesh and an attribute named set.
		 * The named set provides the FTypedSetSchema used for bone name -> FAttributeSetIndex lookups.
		 */
		void Init(const USkeletalMesh* SkeletalMesh, const FNamedSetSchema& NamedSet);

	private:
		void InitBoneMappings(const FReferenceSkeleton& RefSkeleton, const FTypedSetSchema& BoneTypedSet);
		void InitDriverJointMappings(const FReferenceSkeleton& RefSkeleton, const FTypedSetSchema& BoneTypedSet);
		void InitCurveIndexMaps(const FTypedSetSchema* FloatTypedSet);
	};
} // namespace UE::UAF

// ---------------------------------------------------------------------------
// Deprecated types
// ---------------------------------------------------------------------------

namespace UE::UAF
{
	struct FRigLogicBoneMapping_DEPRECATED
	{
		uint16 RigLogicJointIndex; /** RigLogic joint index based on the internal RigLogic skeleton. Bone indices differ from the skeleton or skeletal mesh bone indices and need translation. */
		int32 PoseBoneIndex; /** Pose bone index based on the given LOD level. */
	};

	struct FPoseBoneControlAttributeMapping_DEPRECATED
	{
		int32 PoseBoneIndex; /** Pose bone index based on the given LOD level. */
		int32 DNAJointIndex;
		int32 RotationX;
		int32 RotationY;
		int32 RotationZ;
		int32 RotationW;
	};

	// DEPRECATED: Instance data for the old Trait/Task evaluation path.
	// New code should use FRigLogicInstanceData (below) which works with the new AnimNode/AnimOp attribute system.
	struct FRigLogicInstanceData_DEPRECATED
	{
		/** Cached pointer to the shared RigLogic runtime context originally owned by UDNAAsset. */
		TSharedPtr<FSharedRigRuntimeContext> CachedRigRuntimeContext;

		/** Cached pointer to the DNA index mapping which is originally owned by UDNAAsset. */
		TSharedPtr<FDNAIndexMapping> CachedDNAIndexMapping;

		/** Bone index mapping from a RigLogic joint index to the reference skeleton bone index, one per LOD level. */
		TArray<TArray<FRigLogicBoneMapping_DEPRECATED>> RigLogicToSkeletonBoneIndexMappingPerLOD;

		TArray<TArray<FPoseBoneControlAttributeMapping_DEPRECATED>> SparseDriverJointsToControlAttributesMapPerLOD;
		TArray<TArray<FPoseBoneControlAttributeMapping_DEPRECATED>> DenseDriverJointsToControlAttributesMapPerLOD;

		uint32 NumLODs = 0;

		void Init(const UE::UAF::FReferencePose* ReferencePose);

	private:
		void InitBoneIndexMapping(const UE::UAF::FReferencePose* ReferencePose);
		void InitSparseAndDenseDriverJointMapping(const UE::UAF::FReferencePose* ReferencePose);
	};
} // namespace UE::UAF