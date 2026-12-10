// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MirroringTask.h"

#include "GenerationTools.h"
#include "EvaluationVM/EvaluationVM.h"
#include "TransformArrayOperations.h"
#include "Animation/MirrorDataTable.h"
#include "LODPose.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "AnimationRuntime.h"
#include "Mirroring.h"
#include "BoneContainer.h"

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// FAnimNextEvaluationMirroringTask

void FAnimNextEvaluationMirroringTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	QUICK_SCOPE_CYCLE_COUNTER(FAnimNextEvaluationMirroringTask_Execute);

	if (!Setup.MirrorDataTable)
	{
		return;
	}

	// Pop our top pose and start processing it.
	TUniquePtr<UE::UAF::FKeyframeState> Keyframe;
	if (!VM.PopValue(UE::UAF::KEYFRAME_STACK_NAME, Keyframe))
	{
		// We have no inputs, nothing to do.
		return;
	}

	// We don't support mirroring additive pose at the moment.
	if (Keyframe->Pose.IsAdditive())
	{
		UE_LOGF(LogAnimation, Warning, "FAnimNextEvaluationMirroringTask::Execute - Mirroring an additive pose is not supported.")
	
		// Force a bind pose to make it obvious.
		Keyframe->Pose.SetIdentity(true);
		VM.PushValue(UE::UAF::KEYFRAME_STACK_NAME, MoveTemp(Keyframe));
		return;
	}

	// Rebuild mirror cache (if needed)
	UE::UAF::FReferencePose ReferencePose = Keyframe->Pose.GetRefPose();
	EnsureCache(VM, ReferencePose);

	// Determine what channel to skip during this pass.
	bool bShouldMirrorBones = ApplyTo.bShouldMirrorBones && EnumHasAnyFlags(VM.GetFlags(), UE::UAF::EEvaluationFlags::Bones);
	bool bShouldMirrorCurves= ApplyTo.bShouldMirrorCurves && EnumHasAnyFlags(VM.GetFlags(), UE::UAF::EEvaluationFlags::Curves);
	bool bShouldMirrorAttributes = ApplyTo.bShouldMirrorAttributes && EnumHasAnyFlags(VM.GetFlags(), UE::UAF::EEvaluationFlags::Attributes);

	// After attempting to rebuild cache if its still invalid something went wrong.
	if (!Cache.IsValid(ReferencePose, Setup.MirrorDataTable, bShouldMirrorBones, bShouldMirrorAttributes))
	{
		// Force a bind pose to make it obvious.
		Keyframe->Pose.SetIdentity(Keyframe->Pose.IsAdditive());
		VM.PushValue(UE::UAF::KEYFRAME_STACK_NAME, MoveTemp(Keyframe));
		return;
	}

	// Mirror keyframe data.

	if (bShouldMirrorBones)
	{
		UE::UAF::MirrorPose(
			Keyframe->Pose,
			Setup.MirrorDataTable->MirrorAxis,
			Cache.MeshBoneIndexToMirroredMeshBoneIndexMap,
			Cache.MeshSpaceReferencePoseRotations,
			Cache.MeshSpaceReferenceRotationCorrections);
	}

	if (bShouldMirrorCurves)
	{
		FAnimationRuntime::MirrorCurves(Keyframe->Curves, *Setup.MirrorDataTable);
	}

	VM.PushValue(UE::UAF::KEYFRAME_STACK_NAME, MoveTemp(Keyframe));
}

void FAnimNextEvaluationMirroringTask::EnsureCache(const UE::UAF::FEvaluationVM& VM, const UE::UAF::FReferencePose& InReferencePose) const
{
	if (InReferencePose.SkeletalMesh.IsValid())
	{
		const int32 NumBonesForLOD0 = UE::UAF::GetNumOfBonesForMirrorData(InReferencePose);
		const bool bShouldMirrorBones = ApplyTo.bShouldMirrorBones && EnumHasAnyFlags(VM.GetFlags(), UE::UAF::EEvaluationFlags::Bones);
		const bool bShouldMirrorAttributes = ApplyTo.bShouldMirrorAttributes && EnumHasAnyFlags(VM.GetFlags(), UE::UAF::EEvaluationFlags::Attributes);
		const bool bAreMirrorMapsValid = Cache.AreMirrorMapsValid(InReferencePose, Setup.MirrorDataTable, bShouldMirrorBones, bShouldMirrorAttributes);

		if (!bAreMirrorMapsValid)
		{
			// The cache stores the new serial number below, so the old data of a channel that is off would pass the check later.
			// Empty that data, so its size check fails and it rebuilds when the channel turns on.
			if (!bShouldMirrorBones)
			{
				Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.Reset();
				Cache.MeshSpaceReferencePoseRotations.Reset();
				Cache.MeshSpaceReferenceRotationCorrections.Reset();
			}

			if (!bShouldMirrorAttributes)
			{
				Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap.Reset();
			}
		}

		if (bShouldMirrorBones && !bAreMirrorMapsValid)
		{
			Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.SetNumUninitialized(NumBonesForLOD0);

			UE::UAF::BuildMeshBoneIndexMirrorMap(InReferencePose, *Setup.MirrorDataTable, Cache.MeshBoneIndexToMirroredMeshBoneIndexMap);

			// The rotation corrections depend on the mirror map, so rebuild them with the map.
			Cache.MeshSpaceReferencePoseRotations.SetNumUninitialized(NumBonesForLOD0);
			Cache.MeshSpaceReferenceRotationCorrections.SetNumUninitialized(NumBonesForLOD0);

			UE::UAF::BuildReferencePoseMirrorData(
				InReferencePose,
				Setup.MirrorDataTable->MirrorAxis,
				Cache.MeshBoneIndexToMirroredMeshBoneIndexMap,
				Cache.MeshSpaceReferencePoseRotations,
				Cache.MeshSpaceReferenceRotationCorrections
			);
		}
	
		if (bShouldMirrorAttributes)
		{
			if (!bAreMirrorMapsValid)
			{
				// We only care about the mesh bones (LOD0).
				// The bone container only accepts skeleton bones, so leave out the LOD bones that the skeleton does not have.
				const USkeleton* Skeleton = InReferencePose.SkeletalMesh->GetSkeleton();
				const int32 NumSkeletonBones = Skeleton->GetReferenceSkeleton().GetNum();

				TArray<FBoneIndexType> RequiredBoneIndexArray;
				TArray<FBoneIndexType> RequiredBoneIndexToLODBoneIndexMap;
				RequiredBoneIndexArray.Reserve(NumBonesForLOD0);
				RequiredBoneIndexToLODBoneIndexMap.Reserve(NumBonesForLOD0);

				for (int32 LODBoneIndex = 0; LODBoneIndex < NumBonesForLOD0; ++LODBoneIndex)
				{
					const FBoneIndexType SkeletonBoneIndex = InReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(static_cast<FBoneIndexType>(LODBoneIndex));
					if (SkeletonBoneIndex < NumSkeletonBones)
					{
						RequiredBoneIndexArray.Add(SkeletonBoneIndex);
						RequiredBoneIndexToLODBoneIndexMap.Add(static_cast<FBoneIndexType>(LODBoneIndex));
					}
				}

				// Compute mirror map for compact pose.

				FBoneContainer BoneContainer;
				BoneContainer.InitializeTo(RequiredBoneIndexArray, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skeleton);

				TCustomBoneIndexArray<FSkeletonPoseBoneIndex, FSkeletonPoseBoneIndex> MirrorBoneIndexes;
				Setup.MirrorDataTable->FillMirrorBoneIndexes(BoneContainer.GetSkeletonAsset(), MirrorBoneIndexes);

				TCustomBoneIndexArray<FCompactPoseBoneIndex, FCompactPoseBoneIndex> RequiredBoneMirrorMap;
				Setup.MirrorDataTable->FillCompactPoseMirrorBones(BoneContainer, MirrorBoneIndexes, RequiredBoneMirrorMap);

				// The compact pose of the bone container only holds the required bones.
				// Convert the mirror map back to all the LOD bones.
				Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap.Init(FCompactPoseBoneIndex(INDEX_NONE), NumBonesForLOD0);

				for (int32 RequiredBoneIndex = 0; RequiredBoneIndex < RequiredBoneMirrorMap.Num(); ++RequiredBoneIndex)
				{
					const FCompactPoseBoneIndex MirroredRequiredBoneIndex = RequiredBoneMirrorMap[FCompactPoseBoneIndex(RequiredBoneIndex)];
					if (MirroredRequiredBoneIndex.IsValid())
					{
						const FCompactPoseBoneIndex LODBoneIndex(RequiredBoneIndexToLODBoneIndexMap[RequiredBoneIndex]);
						Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap[LODBoneIndex] = FCompactPoseBoneIndex(RequiredBoneIndexToLODBoneIndexMap[MirroredRequiredBoneIndex.GetInt()]);
					}
				}
			}
		}
	}
	else
	{
		// Clear data to terminate task early.
		Cache.Clear();
	
		UE_LOGF(LogAnimation, Warning, "FAnimNextEvaluationMirroringTask::EnsureCache - Failed to get skeletal mesh asset from reference pose.")
	}

	// Keep track of latest assets used to build the cache
	Cache.SkeletalMesh = InReferencePose.SkeletalMesh;
	Cache.MirrorTable = Setup.MirrorDataTable;
	Cache.ReferencePoseSerialNumber = InReferencePose.GetSerialNumber();
}