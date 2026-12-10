// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineRetargetBoneDirectionOp.h"

#include "IKRigLogger.h"
#include "Containers/Set.h"
#include "Internationalization/Text.h"
#include "Math/Quat.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineRetargetBoneDirectionOp)

#define LOCTEXT_NAMESPACE "AnimGenOfflineRetargetBoneDirectionOp"

namespace UE::AnimGenOffline::Private
{
	// Elevation is kept short of straight up and down, where the heading of the direction is lost.
	constexpr double MaxElevationRadians = UE_DOUBLE_HALF_PI - 0.02;

	// Heading around the up axis and elevation above the horizontal plane of a unit direction, in radians.
	void GetHeadingAndElevation(const FVector& Direction, double& OutHeading, double& OutElevation)
	{
		OutHeading = FMath::Atan2(Direction.Y, Direction.X);
		OutElevation = FMath::Asin(FMath::Clamp(Direction.Z, -1.0, 1.0));
	}

	// How much of the rotation of a chain the FK chains op poses in mesh space. The rest it poses on the parent bone.
	double GetMeshSpaceWeight(const FRetargetFKChainSettings& ChainSettings)
	{
		if (!ChainSettings.EnableFK || ChainSettings.RotationMode == EFKChainRotationMode::None ||
			ChainSettings.RotationMode == EFKChainRotationMode::CopyLocal)
		{
			return 0.0;
		}
		return FMath::Clamp(ChainSettings.RotationAlpha, 0.0, 1.0);
	}
}

void FAnimGenOfflineRetargetBoneDirectionOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	// The bone pairs are resolved to indices when the op initializes, so they are not copied while it runs.
	const TArray<FName> PropertiesToIgnore = {GET_MEMBER_NAME_CHECKED(FAnimGenOfflineRetargetBoneDirectionOpSettings, BonePairs)};
	FIKRetargetOpBase::CopyStructProperties(
		FAnimGenOfflineRetargetBoneDirectionOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);
}

bool FAnimGenOfflineRetargetBoneDirectionOp::Initialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	const FIKRetargetOpBase* InParentOp,
	FIKRigLogger& Log)
{
	ResolvedBonePairs.Reset(Settings.BonePairs.Num());
	int32 MaxNumBranchBones = 0;
	for (const FAnimGenOfflineRetargetBoneDirectionPair& BonePair : Settings.BonePairs)
	{
		FResolvedBonePair ResolvedPair;
		ResolvedPair.SourceBoneIndex = InSourceSkeleton.FindBoneIndexByName(BonePair.SourceBone);
		ResolvedPair.SourceChildBoneIndex = InSourceSkeleton.FindBoneIndexByName(BonePair.SourceChildBone);
		ResolvedPair.TargetBoneIndex = InTargetSkeleton.FindBoneIndexByName(BonePair.TargetBone);
		ResolvedPair.TargetChildBoneIndex = InTargetSkeleton.FindBoneIndexByName(BonePair.TargetChildBone);
		if (ResolvedPair.SourceBoneIndex == INDEX_NONE || ResolvedPair.SourceChildBoneIndex == INDEX_NONE ||
			ResolvedPair.TargetBoneIndex == INDEX_NONE || ResolvedPair.TargetChildBoneIndex == INDEX_NONE)
		{
			Log.LogWarning(FText::Format(
				LOCTEXT("MissingBone", "Transfer Bone Direction retarget op skips the pair '{0}' to '{1}', because one of its bones does not exist."),
				FText::FromName(BonePair.SourceBone), FText::FromName(BonePair.TargetBone)));
			continue;
		}

		ResolvedPair.SourceParentBoneIndex = InSourceSkeleton.GetParentIndex(ResolvedPair.SourceBoneIndex);
		ResolvedPair.TargetParentBoneIndex = InTargetSkeleton.GetParentIndex(ResolvedPair.TargetBoneIndex);
		if (ResolvedPair.SourceParentBoneIndex == INDEX_NONE || ResolvedPair.TargetParentBoneIndex == INDEX_NONE)
		{
			Log.LogWarning(FText::Format(
				LOCTEXT("MissingParent", "Transfer Bone Direction retarget op skips the pair '{0}' to '{1}', because one of its bones has no parent."),
				FText::FromName(BonePair.SourceBone), FText::FromName(BonePair.TargetBone)));
			continue;
		}

		InTargetSkeleton.GetChildrenIndicesRecursive(ResolvedPair.TargetBoneIndex, ResolvedPair.TargetBranchBoneIndices);
		MaxNumBranchBones = FMath::Max(MaxNumBranchBones, ResolvedPair.TargetBranchBoneIndices.Num());
		ResolvedBonePairs.Add(MoveTemp(ResolvedPair));
	}
	BranchLocalTransforms.SetNum(MaxNumBranchBones);

	// Bone indices place parents before children, so a pair below another pair reads its parent once that is corrected.
	ResolvedBonePairs.StableSort([](const FResolvedBonePair& A, const FResolvedBonePair& B)
	{
		return A.TargetBoneIndex < B.TargetBoneIndex;
	});

	// As with the pin bone op, a pair that could not be resolved is skipped and the others still run.
	bIsInitialized = true;
	return true;
}

void FAnimGenOfflineRetargetBoneDirectionOp::PostInitialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	FIKRigLogger& InLog)
{
	// The target skeleton keeps this set as a mask that other modules cannot read, so it is collected from the ops again.
	// An FK chains op also registers chains whose rotation is not posed in mesh space, so its chains are kept apart.
	const FRetargeterBoneChains& BoneChains = InProcessor.GetBoneChains();
	TSet<int32> OpBones;
	RegisteredBones.Reset();
	for (const FIKRetargetOpBase* Op : InProcessor.GetRetargetOpsByType(FIKRetargetOpBase::StaticStruct()))
	{
		if (!Op || !Op->IsInitialized())
		{
			continue;
		}

		OpBones.Reset();
		Op->CollectRetargetedBones(OpBones);
		if (OpBones.IsEmpty())
		{
			continue;
		}

		const UScriptStruct* OpType = Op->GetType();
		if (!OpType || !OpType->IsChildOf(FIKRetargetFKChainsOp::StaticStruct()))
		{
			FRegisteredBones& OpRegisteredBones = RegisteredBones.AddDefaulted_GetRef();
			OpRegisteredBones.Op = Op;
			OpRegisteredBones.BoneIndices = OpBones.Array();
			continue;
		}

		// As in the FK chains op, a chain poses bones when it resolves, maps to a source chain and initializes.
		const FIKRetargetFKChainsOp* FKChainsOp = static_cast<const FIKRetargetFKChainsOp*>(Op);
		for (const FRetargetFKChainSettings& ChainSettings : FKChainsOp->Settings.ChainsToRetarget)
		{
			const FResolvedBoneChain* TargetBoneChain = BoneChains.GetResolvedBoneChainByName(
				ChainSettings.TargetChainName, ERetargetSourceOrTarget::Target, FKChainsOp->Settings.IKRigAsset);
			if (!TargetBoneChain || TargetBoneChain->BoneIndices.IsEmpty() || !OpBones.Contains(TargetBoneChain->BoneIndices[0]))
			{
				continue;
			}
			const FName SourceChainName = FKChainsOp->Settings.ChainMapping.GetChainMappedTo(ChainSettings.TargetChainName, ERetargetSourceOrTarget::Target);
			if (!BoneChains.GetResolvedBoneChainByName(SourceChainName, ERetargetSourceOrTarget::Source))
			{
				continue;
			}

			FRegisteredBones& ChainRegisteredBones = RegisteredBones.AddDefaulted_GetRef();
			ChainRegisteredBones.Op = Op;
			ChainRegisteredBones.ChainSettings = &ChainSettings;
			ChainRegisteredBones.BoneIndices = TargetBoneChain->BoneIndices;
		}
	}

	TargetBoneMeshSpaceWeights.Init(0.0, InTargetSkeleton.BoneNames.Num());
}

void FAnimGenOfflineRetargetBoneDirectionOp::Run(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	using namespace UE::AnimGenOffline::Private;

	const FRetargetSkeleton& SourceSkeleton = InProcessor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();
	const TArray<FTransform>& SourceRetargetPose = SourceSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const TArray<FTransform>& TargetRetargetPose = TargetSkeleton.RetargetPoses.GetGlobalRetargetPose();

	const int32 NumTargetBones = TargetBoneMeshSpaceWeights.Num();
	if (ResolvedBonePairs.IsEmpty() || NumTargetBones != OutTargetGlobalPose.Num())
	{
		return;
	}

	// Profiles can change ops and chain settings while the retargeter runs, so the weights are found every frame.
	for (int32 BoneIndex = 0; BoneIndex < NumTargetBones; ++BoneIndex)
	{
		TargetBoneMeshSpaceWeights[BoneIndex] = 0.0;
	}
	for (const FRegisteredBones& OpRegisteredBones : RegisteredBones)
	{
		if (!OpRegisteredBones.Op || !OpRegisteredBones.Op->IsEnabled())
		{
			continue;
		}
		const double MeshSpaceWeight = OpRegisteredBones.ChainSettings ? GetMeshSpaceWeight(*OpRegisteredBones.ChainSettings) : 1.0;
		if (MeshSpaceWeight <= 0.0)
		{
			continue;
		}
		for (const int32 BoneIndex : OpRegisteredBones.BoneIndices)
		{
			if (TargetBoneMeshSpaceWeights.IsValidIndex(BoneIndex))
			{
				TargetBoneMeshSpaceWeights[BoneIndex] = FMath::Max(TargetBoneMeshSpaceWeights[BoneIndex], MeshSpaceWeight);
			}
		}
	}

	// A retarget pose direction steeper than the elevation limit could not map onto itself, so such a pair is left alone.
	const double MinHorizontalLength = FMath::Cos(MaxElevationRadians);

	for (const FResolvedBonePair& BonePair : ResolvedBonePairs)
	{
		if (!InSourceGlobalPose.IsValidIndex(BonePair.SourceBoneIndex) || !InSourceGlobalPose.IsValidIndex(BonePair.SourceParentBoneIndex) ||
			!SourceRetargetPose.IsValidIndex(BonePair.SourceBoneIndex) || !SourceRetargetPose.IsValidIndex(BonePair.SourceChildBoneIndex) ||
			!SourceRetargetPose.IsValidIndex(BonePair.SourceParentBoneIndex) ||
			!OutTargetGlobalPose.IsValidIndex(BonePair.TargetBoneIndex) || !OutTargetGlobalPose.IsValidIndex(BonePair.TargetParentBoneIndex) ||
			!TargetRetargetPose.IsValidIndex(BonePair.TargetBoneIndex) || !TargetRetargetPose.IsValidIndex(BonePair.TargetChildBoneIndex) ||
			!TargetRetargetPose.IsValidIndex(BonePair.TargetParentBoneIndex))
		{
			continue;
		}

		const FVector SourceRetargetDirection = (SourceRetargetPose[BonePair.SourceChildBoneIndex].GetLocation()
			- SourceRetargetPose[BonePair.SourceBoneIndex].GetLocation()).GetSafeNormal();
		const FVector TargetRetargetDirection = (TargetRetargetPose[BonePair.TargetChildBoneIndex].GetLocation()
			- TargetRetargetPose[BonePair.TargetBoneIndex].GetLocation()).GetSafeNormal();
		if (SourceRetargetDirection.Size2D() <= MinHorizontalLength || TargetRetargetDirection.Size2D() <= MinHorizontalLength)
		{
			continue;
		}

		// How the source bone turned away from its retarget pose, with the turn of its parent taken out.
		const FQuat SourceParentDelta = InSourceGlobalPose[BonePair.SourceParentBoneIndex].GetRotation()
			* SourceRetargetPose[BonePair.SourceParentBoneIndex].GetRotation().Inverse();
		const FQuat SourceDelta = InSourceGlobalPose[BonePair.SourceBoneIndex].GetRotation()
			* SourceRetargetPose[BonePair.SourceBoneIndex].GetRotation().Inverse();
		const FQuat SourceRelativeDelta = (SourceParentDelta.Inverse() * SourceDelta).GetNormalized();

		// The roll is measured between frames that face along each direction with no roll of their own.
		// These frames turn smoothly with the direction everywhere away from the vertical.
		const FVector SourceDirection = SourceRelativeDelta.RotateVector(SourceRetargetDirection).GetSafeNormal();
		const FQuat SourceRollDelta = SourceDirection.ToOrientationQuat().Inverse() * SourceRelativeDelta * SourceRetargetDirection.ToOrientationQuat();
		const double RollAngle = SourceRollDelta.GetTwistAngle(FVector::XAxisVector);

		double SourceRetargetHeading = 0.0;
		double SourceRetargetElevation = 0.0;
		GetHeadingAndElevation(SourceRetargetDirection, SourceRetargetHeading, SourceRetargetElevation);
		double SourceHeading = 0.0;
		double SourceElevation = 0.0;
		GetHeadingAndElevation(SourceDirection, SourceHeading, SourceElevation);
		double TargetRetargetHeading = 0.0;
		double TargetRetargetElevation = 0.0;
		GetHeadingAndElevation(TargetRetargetDirection, TargetRetargetHeading, TargetRetargetElevation);

		const double TargetHeading = TargetRetargetHeading + SourceHeading - SourceRetargetHeading;
		const double TargetElevation = FMath::Clamp(
			TargetRetargetElevation + SourceElevation - SourceRetargetElevation, -MaxElevationRadians, MaxElevationRadians);
		double SinHeading = 0.0;
		double CosHeading = 0.0;
		FMath::SinCos(&SinHeading, &CosHeading, TargetHeading);
		double SinElevation = 0.0;
		double CosElevation = 0.0;
		FMath::SinCos(&SinElevation, &CosElevation, TargetElevation);
		const FVector TargetDirection(CosElevation * CosHeading, CosElevation * SinHeading, SinElevation);

		const FQuat TargetRelativeDelta = TargetDirection.ToOrientationQuat() * FQuat(FVector::XAxisVector, RollAngle)
			* TargetRetargetDirection.ToOrientationQuat().Inverse();
		const FQuat TargetParentDelta = OutTargetGlobalPose[BonePair.TargetParentBoneIndex].GetRotation()
			* TargetRetargetPose[BonePair.TargetParentBoneIndex].GetRotation().Inverse();
		const FQuat TargetRotation = (TargetParentDelta * TargetRelativeDelta
			* TargetRetargetPose[BonePair.TargetBoneIndex].GetRotation()).GetNormalized();

		const int32 NumBranchBones = BonePair.TargetBranchBoneIndices.Num();
		if (BranchLocalTransforms.Num() < NumBranchBones)
		{
			continue;
		}
		for (int32 BranchIndex = 0; BranchIndex < NumBranchBones; ++BranchIndex)
		{
			BranchLocalTransforms[BranchIndex] = TargetSkeleton.GetLocalTransformOfSingleBone(
				BonePair.TargetBranchBoneIndices[BranchIndex], OutTargetGlobalPose);
		}

		OutTargetGlobalPose[BonePair.TargetBoneIndex].SetRotation(TargetRotation);

		// A bone that an op posed in mesh space this frame keeps that rotation and only moves along.
		for (int32 BranchIndex = 0; BranchIndex < NumBranchBones; ++BranchIndex)
		{
			const int32 BranchBoneIndex = BonePair.TargetBranchBoneIndices[BranchIndex];
			const FQuat PosedRotation = OutTargetGlobalPose[BranchBoneIndex].GetRotation();
			TargetSkeleton.UpdateGlobalTransformOfSingleBone(BranchBoneIndex, BranchLocalTransforms[BranchIndex], OutTargetGlobalPose);
			const double MeshSpaceWeight = TargetBoneMeshSpaceWeights[BranchBoneIndex];
			if (MeshSpaceWeight >= 1.0)
			{
				OutTargetGlobalPose[BranchBoneIndex].SetRotation(PosedRotation);
			}
			else if (MeshSpaceWeight > 0.0)
			{
				const FQuat FollowedRotation = OutTargetGlobalPose[BranchBoneIndex].GetRotation().GetNormalized();
				OutTargetGlobalPose[BranchBoneIndex].SetRotation(FQuat::Slerp(FollowedRotation, PosedRotation, MeshSpaceWeight).GetNormalized());
			}
			else
			{
				OutTargetGlobalPose[BranchBoneIndex].NormalizeRotation();
			}
		}
	}
}

FIKRetargetOpSettingsBase* FAnimGenOfflineRetargetBoneDirectionOp::GetSettings()
{
	return &Settings;
}

const UScriptStruct* FAnimGenOfflineRetargetBoneDirectionOp::GetSettingsType() const
{
	return FAnimGenOfflineRetargetBoneDirectionOpSettings::StaticStruct();
}

const UScriptStruct* FAnimGenOfflineRetargetBoneDirectionOp::GetType() const
{
	return FAnimGenOfflineRetargetBoneDirectionOp::StaticStruct();
}

#undef LOCTEXT_NAMESPACE
