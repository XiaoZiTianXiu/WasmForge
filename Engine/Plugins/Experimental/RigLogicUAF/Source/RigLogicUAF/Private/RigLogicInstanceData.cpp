// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigLogicInstanceData.h"
#include "RigLogicUAF.h"

#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "DNA.h"
#include "DNAAsset.h"
#include "DNAAssetUserData.h"
#include "LODPose.h"
#include "SharedRigRuntimeContext.h"
#include "UAF/Attributes/EngineAttributes.h"

namespace UE::UAF
{
	bool FRigLogicDNAContext::InitFromSkeletalMesh(const USkeletalMesh* InSkeletalMesh)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		if (!InSkeletalMesh)
		{
			return false;
		}

		// const_cast required because GetAssetUserDataOfClass/GetDNAIndexMapping are non-const
		USkeletalMesh* MutableMesh = const_cast<USkeletalMesh*>(InSkeletalMesh);

		const USkeleton* Skeleton = MutableMesh->GetSkeleton();
		if (!Skeleton)
		{
			return false;
		}

		// Resolve DNA: try the new UDNAAssetUserData first, then fall back to the legacy UDNAAsset
		if (UDNAAssetUserData* DNAUserData = Cast<UDNAAssetUserData>(
				MutableMesh->GetAssetUserDataOfClass(UDNAAssetUserData::StaticClass())))
		{
			if (UDNA* DNA = DNAUserData->DNAAsset)
			{
				RigRuntimeContext = DNA->GetRigRuntimeContext();
				DNAIndexMapping = DNA->GetDNAIndexMapping(Skeleton, MutableMesh);
			}
		}
		else if (UDNAAsset* DNAAsset = Cast<UDNAAsset>(
				MutableMesh->GetAssetUserDataOfClass(UDNAAsset::StaticClass())))
		{
			RigRuntimeContext = DNAAsset->GetRigRuntimeContext();
			DNAIndexMapping = DNAAsset->GetDNAIndexMapping(Skeleton, MutableMesh);
		}

		if (!RigRuntimeContext.IsValid() || !DNAIndexMapping.IsValid())
		{
			return false;
		}
		return true;
	}

	void FRigLogicInstanceData::Init(const USkeletalMesh* InSkeletalMesh, const FNamedSetSchema& NamedSet)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		if (!InSkeletalMesh)
		{
			return;
		}

		if (!DNAContext.InitFromSkeletalMesh(InSkeletalMesh))
		{
			return;
		}

		// Use the mesh reference skeleton, not the skeleton's ref skeleton.
		// MeshBoneIndex (from DNAIndexMapping::MapJoints) is an index into SkeletalMesh->GetRefSkeleton(), and the mesh and skeleton ref skeletons can have different bone orderings.
		const FReferenceSkeleton& RefSkeleton = InSkeletalMesh->GetRefSkeleton();

		const FTypedSetSchema* BoneTypedSet = NamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		if (!BoneTypedSet)
		{
			return;
		}

		InitBoneMappings(RefSkeleton, *BoneTypedSet);
		InitDriverJointMappings(RefSkeleton, *BoneTypedSet);

		// Always build the curve index maps so they are sized to match the DNA curve lists, even when the
		// skeleton has no Curve Metadata. In that case we fall back to name-based lookups in the unbound float map.
		const FTypedSetSchema* FloatTypedSet = NamedSet.FindTypedSet<FFloatAnimationAttribute>();
		InitCurveIndexMaps(FloatTypedSet);
	}

	void FRigLogicInstanceData::InitBoneMappings(const FReferenceSkeleton& RefSkeleton, const FTypedSetSchema& BoneTypedSet)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		const uint32 NumLODs = DNAContext.RigRuntimeContext->VariableJointIndicesPerLOD.Num();
		const FSharedRigRuntimeContext* RigRuntimeContext = DNAContext.RigRuntimeContext.Get();
		const FDNAIndexMapping* IndexMapping = DNAContext.DNAIndexMapping.Get();

		BoneMappingsPerLOD.SetNum(NumLODs);

		for (uint32 LODLevel = 0; LODLevel < NumLODs; ++LODLevel)
		{
			// Bone name to FAttributeSetIndex resolution is LOD-independent, but we need a valid
			// typed set instance. Try the current LOD first, fall back to LOD 0 if unavailable.
			const FTypedSetSchema* LODBoneTypedSet = BoneTypedSet.AtLOD(LODLevel);
			if (LODBoneTypedSet == nullptr)
			{
				LODBoneTypedSet = BoneTypedSet.AtLOD(0);
			}

			if (LODBoneTypedSet == nullptr)
			{
				continue;
			}
			const TArray<uint16>& VariableJointIndices = RigRuntimeContext->VariableJointIndicesPerLOD[LODLevel].Values;
			TArray<FRigLogicBoneMapping>& BoneMappings = BoneMappingsPerLOD[LODLevel];
			BoneMappings.Reserve(VariableJointIndices.Num());

			for (const uint16 RigLogicJointIndex : VariableJointIndices)
			{
				const FMeshPoseBoneIndex MeshBoneIndex = IndexMapping->JointsMapDNAIndicesToMeshPoseBoneIndices[RigLogicJointIndex];
				if (MeshBoneIndex.IsValid())
				{
					const FAttributeSetIndex SetIndex = LODBoneTypedSet->FindIndex(RefSkeleton.GetBoneName(MeshBoneIndex.GetInt()));
					if (SetIndex.IsValid())
					{
						BoneMappings.Add({ RigLogicJointIndex, SetIndex.GetBoneIndex() });
					}
				}
			}
		}
	}

	void FRigLogicInstanceData::InitDriverJointMappings(const FReferenceSkeleton& RefSkeleton, const FTypedSetSchema& BoneTypedSet)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		const uint32 NumLODs = DNAContext.RigRuntimeContext->VariableJointIndicesPerLOD.Num();
		const FDNAIndexMapping* IndexMapping = DNAContext.DNAIndexMapping.Get();


		SparseDriverMappingsPerLOD.SetNum(NumLODs);
		DenseDriverMappingsPerLOD.SetNum(NumLODs);

		for (uint32 LODLevel = 0; LODLevel < NumLODs; ++LODLevel)
		{
			const FTypedSetSchema* LODBoneTypedSet = BoneTypedSet.AtLOD(LODLevel);
			if (LODBoneTypedSet == nullptr)
			{
				LODBoneTypedSet = BoneTypedSet.AtLOD(0);
			}

			if (LODBoneTypedSet == nullptr)
			{
				continue;
			}
			for (const auto& Mapping : IndexMapping->DriverJointsToControlAttributesMap)
			{
				const FMeshPoseBoneIndex MeshBoneIndex = Mapping.MeshPoseBoneIndex;
				if (MeshBoneIndex.IsValid())
				{
					const FAttributeSetIndex SetIndex = LODBoneTypedSet->FindIndex(RefSkeleton.GetBoneName(MeshBoneIndex.GetInt()));
					if (SetIndex.IsValid())
					{
						FDriverJointMapping DriverMapping;
						DriverMapping.BoneIndex = SetIndex.GetBoneIndex();
						DriverMapping.DNAJointIndex = Mapping.DNAJointIndex;
						DriverMapping.RotationX = Mapping.RotationX;
						DriverMapping.RotationY = Mapping.RotationY;
						DriverMapping.RotationZ = Mapping.RotationZ;
						DriverMapping.RotationW = Mapping.RotationW;

						const bool bIsDense = (Mapping.RotationX != INDEX_NONE)
							&& (Mapping.RotationY != INDEX_NONE)
							&& (Mapping.RotationZ != INDEX_NONE)
							&& (Mapping.RotationW != INDEX_NONE);

						if (bIsDense)
						{
							DenseDriverMappingsPerLOD[LODLevel].Add(DriverMapping);
						}
						else
						{
							SparseDriverMappingsPerLOD[LODLevel].Add(DriverMapping);
						}
					}
				}
			}
		}
	}

	static FCachedCurveIndexMap BuildCurveIndexMap(
		const TBaseBlendedCurve<FDefaultAllocator, UE::Anim::FCurveElementIndexed>& SourceCurves,
		const FTypedSetSchema* FloatTypedSet)
	{
		FCachedCurveIndexMap IndexMap;
		IndexMap.Reserve(SourceCurves.Num());

		SourceCurves.ForEachElement([&](const UE::Anim::FCurveElementIndexed& Curve)
		{
			IndexMap.Add(FloatTypedSet ? FloatTypedSet->FindIndex(Curve.Name) : FAttributeSetIndex());
		});

		return IndexMap;
	}

	void FRigLogicInstanceData::InitCurveIndexMaps(const FTypedSetSchema* FloatTypedSet)
	{
		const FDNAIndexMapping* IndexMapping = DNAContext.DNAIndexMapping.Get();
		if (!IndexMapping)
		{
			return;
		}

		// Control curves and ML masks are not per-LOD.
		ControlCurveIndexMap = BuildCurveIndexMap(IndexMapping->ControlAttributeCurves, FloatTypedSet);
		MLMaskCurveIndexMap = BuildCurveIndexMap(IndexMapping->MLMaskCurves, FloatTypedSet);

		// Morph targets and mask multipliers are per-LOD.
		const uint32 NumLODs = DNAContext.RigRuntimeContext->VariableJointIndicesPerLOD.Num();
		MorphTargetCurveIndexMapPerLOD.SetNum(NumLODs);
		MaskMultiplierCurveIndexMapPerLOD.SetNum(NumLODs);

		for (uint32 LODLevel = 0; LODLevel < NumLODs; ++LODLevel)
		{
			MorphTargetCurveIndexMapPerLOD[LODLevel] = BuildCurveIndexMap(
				IndexMapping->MorphTargetCurvesPerLOD[LODLevel], FloatTypedSet);
			MaskMultiplierCurveIndexMapPerLOD[LODLevel] = BuildCurveIndexMap(
				IndexMapping->MaskMultiplierCurvesPerLOD[LODLevel], FloatTypedSet);
		}
	}

	// ---------------------------------------------------------------------------
	// Deprecated rig logic instance data
	// ---------------------------------------------------------------------------
	
	void FRigLogicInstanceData_DEPRECATED::Init(const UE::UAF::FReferencePose* ReferencePose)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		if (!ReferencePose)
		{
			UE_LOGF(LogRigLogicUAF, Error, "Reference pose invalid.");
			return;
		}

		USkeletalMesh* SkeletalMesh = const_cast<USkeletalMesh*>(ReferencePose->SkeletalMesh.Get());
		if (!SkeletalMesh)
		{
			UE_LOGF(LogRigLogicUAF, Error, "No skeletal mesh assigned to reference pose.");
			return;
		}

		const USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		if (!Skeleton)
		{
			UE_LOGF(LogRigLogicUAF, Error, "No skeleton assigned to the skeletal mesh.");
			return;
		}

		// Resolve DNA: try the new UDNAAssetUserData first, then fall back to the legacy UDNAAsset
		TSharedPtr<FSharedRigRuntimeContext> SharedRigRuntimeContext;
		if (UDNAAssetUserData* DNAUserData = Cast<UDNAAssetUserData>(SkeletalMesh->GetAssetUserDataOfClass(UDNAAssetUserData::StaticClass())))
		{
			if (UDNA* DNA = DNAUserData->DNAAsset)
			{
				SharedRigRuntimeContext = DNA->GetRigRuntimeContext();
				CachedDNAIndexMapping = DNA->GetDNAIndexMapping(Skeleton, SkeletalMesh);
			}
		}
		else if (UDNAAsset* DNAAsset = Cast<UDNAAsset>(SkeletalMesh->GetAssetUserDataOfClass(UDNAAsset::StaticClass())))
		{
			SharedRigRuntimeContext = DNAAsset->GetRigRuntimeContext();
			CachedDNAIndexMapping = DNAAsset->GetDNAIndexMapping(Skeleton, SkeletalMesh);
		}

		if (!SharedRigRuntimeContext.IsValid())
		{
			UE_LOGF(LogRigLogicUAF, Warning, "No DNA asset assigned to the skeletal mesh.");
			return;
		}

		if (CachedRigRuntimeContext != SharedRigRuntimeContext)
		{
			CachedRigRuntimeContext = SharedRigRuntimeContext;
		}

		NumLODs = CachedRigRuntimeContext->VariableJointIndicesPerLOD.Num();

		InitBoneIndexMapping(ReferencePose);
		InitSparseAndDenseDriverJointMapping(ReferencePose);
	}

	void FRigLogicInstanceData_DEPRECATED::InitBoneIndexMapping(const UE::UAF::FReferencePose* ReferencePose)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		RigLogicToSkeletonBoneIndexMappingPerLOD.Empty();
		RigLogicToSkeletonBoneIndexMappingPerLOD.SetNum(NumLODs);

		const TArrayView<const FBoneIndexType> MeshToPoseBoneIndexMap = ReferencePose->GetMeshBoneIndexToLODBoneIndexMap(); // mesh -> pose

		for (uint32 LODLevel = 0; LODLevel < NumLODs; ++LODLevel)
		{
			const TArray<uint16>& VariableJointIndices = CachedRigRuntimeContext->VariableJointIndicesPerLOD[LODLevel].Values;
			RigLogicToSkeletonBoneIndexMappingPerLOD[LODLevel].Reserve(VariableJointIndices.Num());

			for (const uint16 RigLogicJointIndex : VariableJointIndices)
			{
				// Get the mesh bone index from the RigLogic joint index. Index originating from a FindBoneName() on the mesh's reference skeleton.
				const FMeshPoseBoneIndex MeshBoneIndex = CachedDNAIndexMapping->JointsMapDNAIndicesToMeshPoseBoneIndices[RigLogicJointIndex];
				if (MeshBoneIndex.IsValid())
				{
					// Convert the skeleton bone index to a pose bone index for the given LOD level.
					const int32 PoseBoneIndex = MeshToPoseBoneIndexMap[MeshBoneIndex.GetInt()];
					if (ReferencePose->IsBoneEnabled(PoseBoneIndex, LODLevel))
					{
						RigLogicToSkeletonBoneIndexMappingPerLOD[LODLevel].Add({ RigLogicJointIndex, PoseBoneIndex });
					}
				}
				else
				{
					UE_LOGF(LogTemp, Warning, "Could not find bone in skeleton for RigLogic joint with index %i.", RigLogicJointIndex);
				}
			}
		}
	}

	void FRigLogicInstanceData_DEPRECATED::InitSparseAndDenseDriverJointMapping(const UE::UAF::FReferencePose* ReferencePose)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		// Populate driver joint to raw control attribute mapping (used to feed RigLogic with inputs from the joint hierarchy)
		SparseDriverJointsToControlAttributesMapPerLOD.Empty();
		DenseDriverJointsToControlAttributesMapPerLOD.Empty();

		SparseDriverJointsToControlAttributesMapPerLOD.SetNum(NumLODs);
		DenseDriverJointsToControlAttributesMapPerLOD.SetNum(NumLODs);

		const TArrayView<const FBoneIndexType> MeshToPoseBoneIndexMap = ReferencePose->GetMeshBoneIndexToLODBoneIndexMap(); // mesh -> pose
		
		for (uint32 LODLevel = 0; LODLevel < NumLODs; ++LODLevel)
		{
			// Sparse mapping will likely remain empty so no reservation happens
			for (const auto& Mapping : CachedDNAIndexMapping->DriverJointsToControlAttributesMap)
			{
				const FMeshPoseBoneIndex MeshBoneIndex = Mapping.MeshPoseBoneIndex;
				if (MeshBoneIndex.IsValid())
				{
					// Convert the mesh bone index to a pose bone index for the given LOD level.
					const int32 PoseBoneIndex = MeshToPoseBoneIndexMap[MeshBoneIndex.GetInt()];
					if (ReferencePose->IsBoneEnabled(PoseBoneIndex, LODLevel))
					{
						if ((Mapping.RotationX != INDEX_NONE) && (Mapping.RotationY != INDEX_NONE) && (Mapping.RotationZ != INDEX_NONE) && (Mapping.RotationW != INDEX_NONE))
						{
							DenseDriverJointsToControlAttributesMapPerLOD[LODLevel].Add({ PoseBoneIndex, Mapping.DNAJointIndex, Mapping.RotationX, Mapping.RotationY, Mapping.RotationZ, Mapping.RotationW });
						}
						else
						{
							SparseDriverJointsToControlAttributesMapPerLOD[LODLevel].Add({ PoseBoneIndex, Mapping.DNAJointIndex, Mapping.RotationX, Mapping.RotationY, Mapping.RotationZ, Mapping.RotationW });
						}
					}
				}
			}
		}
	}
} // namespace UE::UAF
