// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/AnimNext_LODPose.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "AnimEncoding.h"
#include "AnimNextStats.h"

#include "RigUnit_AnimNextRetargetPose.generated.h"

DECLARE_CYCLE_STAT_EXTERN(TEXT("UAF RigUnit: Retarget Pose"), STAT_AnimNext_RigUnit_RetargetPose, STATGROUP_AnimNext, UAF_API);

struct FRemapPoseData;
class USkeleton;

namespace UE::UAF
{
struct FLODPose;
}

USTRUCT(BlueprintType)
struct FRetargetPoseData
{
	GENERATED_BODY()

	// Builds the retargeting pairs again if they were built for other poses.
	UAF_API void UpdatePairs(
		const UE::UAF::FLODPose& SourcePose,
		const UE::UAF::FLODPose& TargetPose,
		const FRemapPoseData& RemapPoseData,
		const USkeleton* SourceSkeleton,
		const USkeleton* TargetSkeleton,
		bool bUseSourceRetargetModes,
		bool bDisableRetargeting);

	BoneTrackArray SkeletonPairs;
	BoneTrackArray AnimScalePairs;
	BoneTrackArray AnimRelativePairs;
	BoneTrackArray OrientAndScalePairs;

	// Pairs initialized for the given source and target pose LODs.
	// These are used to determine if we need to re-initialize the pairs after a LOD switch in either of the two poses.
	int32 PairsInitForSourcePoseLOD = -1;
	int32 PairsInitForTargetPoseLOD = -1;

	// Serial numbers of the reference poses that the pairs were built for.
	// A serial number changes when the skeleton bone indices of a pose are updated in place, or when a new pose takes the address of a freed pose.
	uint32 PairsInitForSourceRefPoseSerialNumber = 0;
	uint32 PairsInitForTargetRefPoseSerialNumber = 0;
};

/** Translational retargeting node. */
USTRUCT(meta=(DisplayName="Retarget Pose", Category="Animation Graph", NodeColor="1, 0, 1", Keywords="Output,Pose,Port"))
struct FRigUnit_AnimNextRetargetPose : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	void Execute();
	
	UPROPERTY(EditAnywhere, DisplayName = "Source Pose", Category = "Graph", meta = (Input))
	FAnimNextGraphLODPose Pose;

	UPROPERTY(EditAnywhere, DisplayName = "Retargeted Pose", Category = "Graph", meta = (Output))
	FAnimNextGraphLODPose Result;

	UPROPERTY(EditAnywhere, DisplayName = "Target Ref Pose", Category = "Graph", meta = (Input))
	FAnimNextGraphReferencePose TargetAnimGraphRefPose;

	// The execution result
	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;

	UPROPERTY(meta = (Hidden))
	FRetargetPoseData RetargetPoseData;
};
