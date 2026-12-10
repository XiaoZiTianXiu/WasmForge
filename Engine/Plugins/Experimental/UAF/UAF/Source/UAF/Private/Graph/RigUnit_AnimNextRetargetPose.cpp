// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_AnimNextRetargetPose.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "AnimationRuntime.h"
#include "RemapPoseDataPool.h"
#include "RetargetingTools.h"
#include "Animation/SkeletonRemappingRegistry.h"
#include "Animation/Skeleton.h"
#include "Animation/SkeletonRemapping.h"
#include "UAFLogging.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_AnimNextRetargetPose)
DEFINE_STAT(STAT_AnimNext_RigUnit_RetargetPose);

void FRetargetPoseData::UpdatePairs(
	const UE::UAF::FLODPose& SourcePose,
	const UE::UAF::FLODPose& TargetPose,
	const FRemapPoseData& RemapPoseData,
	const USkeleton* SourceSkeleton,
	const USkeleton* TargetSkeleton,
	bool bUseSourceRetargetModes,
	bool bDisableRetargeting)
{
	const uint32 SourceRefPoseSerialNumber = SourcePose.GetRefPose().GetSerialNumber();
	const uint32 TargetRefPoseSerialNumber = TargetPose.GetRefPose().GetSerialNumber();

	if (PairsInitForSourcePoseLOD == SourcePose.LODLevel && PairsInitForTargetPoseLOD == TargetPose.LODLevel &&
		PairsInitForSourceRefPoseSerialNumber == SourceRefPoseSerialNumber && PairsInitForTargetRefPoseSerialNumber == TargetRefPoseSerialNumber)
	{
		return;
	}

	UE::UAF::FRetargetingTools::BuildRetargetingPairs(
		SourcePose, TargetPose,
		RemapPoseData,
		SourceSkeleton, TargetSkeleton,
		bUseSourceRetargetModes,
		bDisableRetargeting,
		SkeletonPairs, AnimScalePairs, AnimRelativePairs, OrientAndScalePairs);

	PairsInitForSourcePoseLOD = SourcePose.LODLevel;
	PairsInitForTargetPoseLOD = TargetPose.LODLevel;
	PairsInitForSourceRefPoseSerialNumber = SourceRefPoseSerialNumber;
	PairsInitForTargetRefPoseSerialNumber = TargetRefPoseSerialNumber;
}

FRigUnit_AnimNextRetargetPose_Execute()
{
	SCOPE_CYCLE_COUNTER(STAT_AnimNext_RigUnit_RetargetPose);

	using namespace UE::UAF;

	if(!TargetAnimGraphRefPose.ReferencePose.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not retarget pose - Target Ref Pose is not valid."));
		return;
	}

	if (!Pose.LODPose.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not retarget pose - LOD Pose is not valid."));
		return;
	}

	FMemMark MemMark(FMemStack::Get());

	const UE::UAF::FLODPoseHeap& SourcePose = Pose.LODPose;
	const UE::UAF::FReferencePose& SourceRefPose = SourcePose.GetRefPose();
	const USkeletalMesh* SourceMesh = SourceRefPose.SkeletalMesh.Get();

	const UE::UAF::FReferencePose& TargetRefPose = TargetAnimGraphRefPose.ReferencePose.GetRef<UE::UAF::FReferencePose>();
	UE::UAF::FLODPoseHeap& TargetPose = Result.LODPose;
	const USkeletalMesh* TargetMesh = TargetRefPose.SkeletalMesh.Get();
	if (SourceMesh == TargetMesh)
	{
		TargetPose.PrepareForLOD(TargetRefPose, SourcePose.LODLevel, /*bSetRefPose=*/false, SourcePose.IsAdditive());
		// Just copy the pose to the target in case there is nothing to convert.
		TargetPose.CopyFrom(SourcePose);

		// No need to retarget, early out.
		return;
	}

	const USkeleton* SourceSkeleton = SourceMesh->GetSkeleton();
	const USkeleton* TargetSkeleton = TargetMesh->GetSkeleton();
	
	const FSkeletonRemapping& SkeletonRemapping = UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton);
	const bool bUseSourceRetargetModes = TargetSkeleton->GetUseRetargetModesFromCompatibleSkeleton();
	const bool bDisableRetargeting = TargetPose.GetDisableRetargeting();
	const EAdditiveAnimationType AdditiveType = AAT_None;	// Not yet supported
	
	// 1) Remap bones + attributes + curves in one call via the pool.
	Result.LODPose.PrepareForLOD(TargetRefPose, SourcePose.LODLevel, /*bSetRefPose=*/false, SourcePose.IsAdditive());
	Result.CopyFrom(Pose);

	// 2) Get remap data from the pool for retarget steps (O(1) lookup, already cached by CopyFrom).
	const FRemapPoseData& RemapPoseData = UE::UAF::FRemapPoseDataPool::Get().GetRemapData(SourceRefPose, TargetRefPose);

	// 3) Build or update per-bone retargeting pairs for current source/target poses.
	RetargetPoseData.UpdatePairs(SourcePose, TargetPose, RemapPoseData, SourceSkeleton, TargetSkeleton, bUseSourceRetargetModes, bDisableRetargeting);

	// 4) Retarget reference pose to align target skeleton base transforms.
	FRetargetingTools::ReferencePoseRetarget(
		SourceSkeleton,
		TargetSkeleton,
		SkeletonRemapping,
		bUseSourceRetargetModes,
		bDisableRetargeting,
		AdditiveType,
		TargetPose);

	// 5) Apply per-bone translation retargeting using retargeting pairs.
	FRetargetingTools::RetargetPose(
		TargetRefPose,
		SkeletonRemapping,
		RetargetPoseData.SkeletonPairs, RetargetPoseData.AnimScalePairs, RetargetPoseData.AnimRelativePairs, RetargetPoseData.OrientAndScalePairs,
		SourceSkeleton->GetRefLocalPoses(),
		TargetPose,
		SourcePose.IsAdditive());
}