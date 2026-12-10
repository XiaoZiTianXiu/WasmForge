// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanBodyAnimRetargeter.h"

#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/IKRetargetOps.h"
#include "Engine/SkeletalMesh.h"
#include "Algo/AnyOf.h"
#include "Features/IModularFeatures.h"
#include "FrameAnimationData.h"
#include "MetaHumanBodyTrackerInterface.h"
#include "MetaHumanPerformance.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanBodyAnimRetargeter, Log, All);

bool FMetaHumanBodyAnimRetargeter::Initialize(
	const USkeletalMesh* InSourceMesh,
	const USkeletalMesh* InTargetMesh,
	const UIKRetargeter* InRetargeter)
{
	check(IsInGameThread());

	if (!InSourceMesh || !InTargetMesh || !InRetargeter)
	{
		UE_LOGF(LogMetaHumanBodyAnimRetargeter, Error, "Can't initialize the retargeter with null skeletal mesh or null retargeter.");
		return false;
	}

	SourceMesh.Reset(InSourceMesh);
	TargetMesh.Reset(InTargetMesh);

	FRetargetInitParameters InitParams;
	InitParams.SourceSkeletalMesh = SourceMesh.Get();
	InitParams.TargetSkeletalMesh = TargetMesh.Get();
	InitParams.RetargeterAsset = InRetargeter;
	Processor.Initialize(InitParams);

	if (!Processor.IsInitialized())
	{
		UE_LOGF(LogMetaHumanBodyAnimRetargeter, Error, "Retargeter processor failed to initialize.");
		return false;
	}

	// Populate the retarget profile from the asset so per-chain settings (rotation/translation alphas, etc.) apply at runtime. Matches IKRetargetBatchOperation::RunRetarget.
	Profile = FRetargetProfile();
	Profile.FillProfileWithAssetSettings(InRetargeter);

	if (Algo::AnyOf(Processor.GetRetargetOps(), [](const FInstancedStruct& OpStruct)
		{
			const FIKRetargetOpBase& Op = OpStruct.Get<FIKRetargetOpBase>();
			return Op.IsEnabled() && !Op.IsInitialized();
		}))
	{
		UE_LOGF(LogMetaHumanBodyAnimRetargeter, Warning, "Retargeter '%ls' is not fully configured and may produce incorrect animation", *InRetargeter->GetName());
	}

	return true;
}

void FMetaHumanBodyAnimRetargeter::RetargetFrame(
	const TMap<FString, FTransform>& InBodyAnimationData,
	TMap<FString, FTransform>& OutBodyAnimationData,
	float InDeltaTime)
{
	check(IsInGameThread());

	if (!Processor.IsInitialized())
	{
		return;
	}

	const FReferenceSkeleton& SourceRefSkeleton = SourceMesh->GetRefSkeleton();
	TArray<FTransform> SourceGlobalPose = SourceRefSkeleton.GetRefBonePose();

	for (int32 BoneIndex = 0; BoneIndex < SourceRefSkeleton.GetNum(); ++BoneIndex)
	{
		const FString BoneName = SourceRefSkeleton.GetBoneName(BoneIndex).ToString();
		const FTransform* LocalTransform = InBodyAnimationData.Find(BoneName);
		if (!LocalTransform)
		{	
			const int32 ParentIndex = SourceRefSkeleton.GetParentIndex(BoneIndex);
			if (ParentIndex != INDEX_NONE)
			{
				SourceGlobalPose[BoneIndex] = SourceGlobalPose[BoneIndex] * SourceGlobalPose[ParentIndex];
			}	
		}
		else
		{
			const int32 ParentIndex = SourceRefSkeleton.GetParentIndex(BoneIndex);
			if (ParentIndex == INDEX_NONE)
			{
				SourceGlobalPose[BoneIndex] = *LocalTransform;
			}
			else
			{
				SourceGlobalPose[BoneIndex] = *LocalTransform * SourceGlobalPose[ParentIndex];
			}
		}
	}

	// Strip scale from component-space pose (matches editor batch retarget)
	for (FTransform& Transform : SourceGlobalPose)
	{
		Transform.SetScale3D(FVector::OneVector);
	}

	// Apply source scale factor if any (matches editor batch retarget)
	Processor.ApplySourceScaleToPose(SourceGlobalPose);

	FRetargetRunParameters RunParams;
	RunParams.SourceGlobalPose = &SourceGlobalPose;
	RunParams.Profile = &Profile;
	RunParams.DeltaTime = InDeltaTime;
	const TArray<FTransform>& TargetGlobalPose = Processor.RunRetargeter(RunParams);

	const FReferenceSkeleton& TargetRefSkeleton = TargetMesh->GetRefSkeleton();

	OutBodyAnimationData.Reset();
	OutBodyAnimationData.Reserve(TargetRefSkeleton.GetNum());

	for (int32 BoneIndex = 0; BoneIndex < TargetRefSkeleton.GetNum(); ++BoneIndex)
	{
		const FString BoneName = TargetRefSkeleton.GetBoneName(BoneIndex).ToString();
		const int32 ParentIndex = TargetRefSkeleton.GetParentIndex(BoneIndex);

		if (ParentIndex == INDEX_NONE)
		{
			OutBodyAnimationData.Add(BoneName, TargetGlobalPose[BoneIndex]);
		}
		else
		{
			OutBodyAnimationData.Add(BoneName, TargetGlobalPose[BoneIndex].GetRelativeTransform(TargetGlobalPose[ParentIndex]));
		}
	}
}

bool FMetaHumanSMPLFNBodyRetargeter::Initialize(const USkeletalMesh* InTargetMesh, const UIKRetargeter* InRetargeter)
{
	if (!InTargetMesh || !InRetargeter)
	{
		UE_LOGF(LogMetaHumanBodyAnimRetargeter, Error, "Can't retarget the SMPL-FN body without a target skeletal mesh and a retargeter.");
		return false;
	}

	TargetMesh.Reset(InTargetMesh);
	Retargeter.Reset(InRetargeter);
	SourceShape.Reset();

	return true;
}

bool FMetaHumanSMPLFNBodyRetargeter::SetSourceShape(const TArray<float>& InShape)
{
	if (SourceShape.IsSet() && SourceShape.GetValue() == InShape)
	{
		return BodyRetargeter.IsInitialized();
	}

	// the shape is cached only once the retargeter is built for it, so a failed build is retried
	SourceShape.Reset();

	if (!TargetMesh || !IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName()))
	{
		return false;
	}

	IMetaHumanBodyTrackerInterface& BodyTracker = IModularFeatures::Get().GetModularFeature<IMetaHumanBodyTrackerInterface>(IMetaHumanBodyTrackerInterface::GetModularFeatureName());
	SourceMesh.Reset(BodyTracker.MakeSMPLFNSkeletalMesh(GetTransientPackage(), InShape));

	if (!SourceMesh || !BodyRetargeter.Initialize(SourceMesh.Get(), TargetMesh.Get(), Retargeter.Get()))
	{
		return false;
	}

	SourceShape = InShape;
	return true;
}

bool FMetaHumanSMPLFNBodyRetargeter::RetargetAllFrames(const UMetaHumanPerformance* InPerformance, TArray<TMap<FString, FTransform>>& OutBoneTransforms)
{
	OutBoneTransforms.Reset();

	if (!InPerformance || !IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName()))
	{
		return false;
	}

	const TArray64<FFrameAnimationData>& AnimationData = InPerformance->AnimationData;

	IMetaHumanBodyTrackerInterface& BodyTracker = IModularFeatures::Get().GetModularFeature<IMetaHumanBodyTrackerInterface>(IMetaHumanBodyTrackerInterface::GetModularFeatureName());
	TArray<TMap<FString, FTransform>> SMPLFNBoneTransforms;
	BodyTracker.GetSMPLFNBoneTransforms(AnimationData, SMPLFNBoneTransforms);

	const float FrameInterval = static_cast<float>(InPerformance->GetFrameRate().AsInterval());

	OutBoneTransforms.SetNum(AnimationData.Num());

	// stateful retarget ops advance by the time since the last retargeted frame, unsolved frames included
	int32 LastRetargetedFrame = INDEX_NONE;

	for (int32 Frame = 0; Frame < AnimationData.Num(); ++Frame)
	{
		if (SMPLFNBoneTransforms[Frame].IsEmpty())
		{
			continue;
		}

		if (!SetSourceShape(AnimationData[Frame].SMPLFNShape))
		{
			OutBoneTransforms.Reset();
			return false;
		}

		const float DeltaTime = LastRetargetedFrame == INDEX_NONE ? FrameInterval : FrameInterval * (Frame - LastRetargetedFrame);
		BodyRetargeter.RetargetFrame(SMPLFNBoneTransforms[Frame], OutBoneTransforms[Frame], DeltaTime);
		LastRetargetedFrame = Frame;
	}

	// false when no frame has body animation to retarget; the callers report it
	return LastRetargetedFrame != INDEX_NONE;
}

void FMetaHumanSMPLFNBodyRetargeter::RetargetFrame(const FFrameAnimationData& InFrame, float InDeltaTime, TMap<FString, FTransform>& OutBoneTransforms)
{
	OutBoneTransforms.Reset();

	// SetSourceShape returns early for a cached shape, so the feature is checked here as well
	if (InFrame.SMPLFNPose.IsEmpty() || !SetSourceShape(InFrame.SMPLFNShape)
		|| !IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName()))
	{
		return;
	}

	IMetaHumanBodyTrackerInterface& BodyTracker = IModularFeatures::Get().GetModularFeature<IMetaHumanBodyTrackerInterface>(IMetaHumanBodyTrackerInterface::GetModularFeatureName());
	TArray<TMap<FString, FTransform>> SMPLFNBoneTransforms;
	BodyTracker.GetSMPLFNBoneTransforms({ InFrame }, SMPLFNBoneTransforms);

	BodyRetargeter.RetargetFrame(SMPLFNBoneTransforms[0], OutBoneTransforms, InDeltaTime);
}

FBodyControlRigKeySelector::FBodyControlRigKeySelector(const TArray64<FFrameAnimationData>& InAnimationData, const TArray<TMap<FString, FTransform>>* InBodyBoneTransforms)
	: AnimationData(InAnimationData)
	, BodyBoneTransforms(InBodyBoneTransforms)
{
	// frames before the first body frame hold its pose
	if (BodyBoneTransforms)
	{
		for (int32 FrameIndex = 0; FrameIndex < AnimationData.Num() && FrameIndex < BodyBoneTransforms->Num(); ++FrameIndex)
		{
			if (AnimationData[FrameIndex].ContainsData(EFrameAnimationDataType::Body))
			{
				HeldBodyBoneTransforms = &(*BodyBoneTransforms)[FrameIndex];
				break;
			}
		}
	}
}

bool FBodyControlRigKeySelector::Next(int32 InFrameIndex, const TMap<FString, FTransform>*& OutBodyBoneTransforms, int32& OutHeadPoseFrameIndex)
{
	const FFrameAnimationData& Frame = AnimationData[InFrameIndex];
	const bool bHasBody = Frame.ContainsData(EFrameAnimationDataType::Body);
	const bool bHasHeadPose = Frame.Pose.IsValid();

	if (bHasBody && BodyBoneTransforms && BodyBoneTransforms->IsValidIndex(InFrameIndex))
	{
		HeldBodyBoneTransforms = &(*BodyBoneTransforms)[InFrameIndex];
	}

	if (bHasHeadPose)
	{
		LastHeadPoseFrameIndex = InFrameIndex;
	}

	OutBodyBoneTransforms = HeldBodyBoneTransforms;
	OutHeadPoseFrameIndex = bHasHeadPose ? INDEX_NONE : LastHeadPoseFrameIndex;

	return bHasBody || (HeldBodyBoneTransforms && Frame.ContainsData(EFrameAnimationDataType::Face));
}
