// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Transform.h"
#include "Retargeter/IKRetargetOps.h"
#include "UObject/NameTypes.h"

#include "AnimGenOfflineRetargetBoneDirectionOp.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

struct FRetargetFKChainSettings;

/** A source bone and the target bone that takes over its direction, each with the bone below it that the direction points at. */
USTRUCT(BlueprintType)
struct FAnimGenOfflineRetargetBoneDirectionPair
{
	GENERATED_BODY()

	// Bone on the source skeleton whose direction and roll are read.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ReinitializeOnEdit, NotOverrideable))
	FName SourceBone;

	// Bone below the source bone. The direction of the source bone runs from its own joint to this joint.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ReinitializeOnEdit, NotOverrideable))
	FName SourceChildBone;

	// Bone on the target skeleton that is rotated.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ReinitializeOnEdit, NotOverrideable))
	FName TargetBone;

	// Bone below the target bone. The direction of the target bone runs from its own joint to this joint.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ReinitializeOnEdit, NotOverrideable))
	FName TargetChildBone;
};

USTRUCT(BlueprintType, meta = (DisplayName = "Transfer Bone Direction Settings"))
struct FAnimGenOfflineRetargetBoneDirectionOpSettings : public FIKRetargetOpSettingsBase
{
	GENERATED_BODY()

	/**
	 * The bone pairs to transfer. A pair is skipped when one of its bones is missing or has no parent, and when one
	 * of its bones points within about a degree of straight up or down in the retarget pose.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Setup", meta = (ReinitializeOnEdit, NotOverrideable))
	TArray<FAnimGenOfflineRetargetBoneDirectionPair> BonePairs;

	UE_API virtual void CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom) override;
};

/**
 * Poses target bones from the direction and roll of source bones, for bones such as a clavicle whose joint sits
 * at another place in the body on the two skeletons.
 *
 * The FK chains op gives a target bone the world rotation its source bone made away from the retarget pose. That
 * is only the same motion when both bones point the same way. When they do not, a roll of the source bone about
 * its own axis swings the target bone, and a swing reaches the target bone at another angle.
 *
 * This op reads how the source bone moved against its parent: how far its direction turned around the up axis
 * (heading), how far it rose or dropped (elevation), and how far it rolled about its own axis. The target bone
 * gets the same three angles on top of its own retarget pose, against its own parent. Up is the Z axis of the mesh
 * in the retarget pose. The mapping is exact in both retarget directions, so a pose sent to the other skeleton and
 * back returns to where it started. That holds while neither bone comes within about a degree of straight up or
 * down against its parent. There the elevation is limited, and a direction that passes through the vertical makes
 * the target bone jump when the two retarget poses differ in elevation.
 *
 * The op belongs after the FK chains op and after any op that still rotates the parent of a target bone. Bones
 * below a target bone move with it. A bone that another enabled op poses in mesh space keeps its rotation. Every
 * other bone keeps its place on its parent. A bone of an FK chain counts as posed in mesh space while the chain has
 * FK enabled and a rotation mode other than None or Copy Local, weighted by the rotation alpha of the chain. Pairs
 * run in bone order, parents first, so a pair below another pair reads its corrected parent.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Transfer Bone Direction"))
struct FAnimGenOfflineRetargetBoneDirectionOp : public FIKRetargetOpBase
{
	GENERATED_BODY()

	UE_API virtual bool Initialize(
		const FIKRetargetProcessor& InProcessor,
		const FRetargetSkeleton& InSourceSkeleton,
		const FTargetSkeleton& InTargetSkeleton,
		const FIKRetargetOpBase* InParentOp,
		FIKRigLogger& Log) override;

	UE_API virtual void Run(
		FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual void PostInitialize(
		const FIKRetargetProcessor& InProcessor,
		const FRetargetSkeleton& InSourceSkeleton,
		const FTargetSkeleton& InTargetSkeleton,
		FIKRigLogger& InLog) override;

	UE_API virtual FIKRetargetOpSettingsBase* GetSettings() override;

	UE_API virtual const UScriptStruct* GetSettingsType() const override;

	UE_API virtual const UScriptStruct* GetType() const override;

	UPROPERTY()
	FAnimGenOfflineRetargetBoneDirectionOpSettings Settings;

private:
	// A bone pair of the settings, resolved to bone indices of the two skeletons.
	struct FResolvedBonePair
	{
		int32 SourceBoneIndex = INDEX_NONE;
		int32 SourceChildBoneIndex = INDEX_NONE;
		int32 SourceParentBoneIndex = INDEX_NONE;
		int32 TargetBoneIndex = INDEX_NONE;
		int32 TargetChildBoneIndex = INDEX_NONE;
		int32 TargetParentBoneIndex = INDEX_NONE;

		// Every bone below the target bone, parents before children.
		TArray<int32> TargetBranchBoneIndices;
	};

	// Target bones that another op registers as retargeted. For a mapped chain of an FK chains op, the chain settings
	// decide each frame how much of its rotation is posed in mesh space rather than on its parent.
	struct FRegisteredBones
	{
		const FIKRetargetOpBase* Op = nullptr;
		const FRetargetFKChainSettings* ChainSettings = nullptr;
		TArray<int32> BoneIndices;
	};

	// Sorted by target bone index, so parents come before children.
	TArray<FResolvedBonePair> ResolvedBonePairs;

	// Filled once all ops are initialized.
	TArray<FRegisteredBones> RegisteredBones;

	// Per target bone, how much of its rotation an op posed in mesh space in the current frame, from 0 to 1.
	TArray<double> TargetBoneMeshSpaceWeights;

	// Local transforms of the bones below a target bone while it is rotated, sized for the largest branch.
	TArray<FTransform> BranchLocalTransforms;
};

#undef UE_API
