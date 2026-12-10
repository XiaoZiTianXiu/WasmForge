// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFPoseAttributeSampling.h"

#include "Animation/AnimSequence.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"

namespace UE::UAF::PoseAttributeSampling
{
	const FUAFPoseAttributeRequest* GetResolvableRequest(const FInstancedStruct& RequestStruct)
	{
		const FUAFPoseAttributeRequest* Request = RequestStruct.GetPtr<FUAFPoseAttributeRequest>();
		if (Request == nullptr)
		{
			return nullptr;
		}

		// Zero offsets are rejected at registration, so one arriving here indicates a bookkeeping bug.
		if (!ensureMsgf(Request->SampleOffsetTime > 0.0f, TEXT("Pose attribute request '%s' has a zero sample offset. Sample the current pose instead."), *Request->RequestName.ToString()))
		{
			return nullptr;
		}

		return Request;
	}

	FName ResolveBoneLabelBoneName(const FUAFAnimOpValueEvaluationContext& EvaluationContext, const FUAFLabelBinding& LabelBinding)
	{
		const TNonNullPtr<const UAbstractSkeletonLabelBinding> SkeletonLabelBinding = EvaluationContext.GetLabelBinding();

		const TOptional<FAbstractSkeleton_LabelBinding> BindingDesc = SkeletonLabelBinding->FindBinding(LabelBinding.LabelReference);
		if (!BindingDesc.IsSet())
		{
			return NAME_None;
		}

		if (LabelBinding.LabelRequiredType != BindingDesc->Label.FindType())
		{
			return NAME_None;
		}

		return BindingDesc->AttributeName;
	}

	FTransform GetBoneTransformRelativeToRoot(const UAnimSequence& AnimSequence, int32 SkeletonBoneIndex, const FAnimExtractContext& SampleContext, bool bUseRawData)
	{
		const FReferenceSkeleton& RefSkeleton = AnimSequence.GetSkeleton()->GetReferenceSkeleton();

		// Compose the parent chain bone by bone
		FTransform BoneRelativeToRoot = FTransform::Identity;
		for (int32 BoneIndex = SkeletonBoneIndex; BoneIndex != INDEX_NONE; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
		{
			FTransform BoneTransform = RefSkeleton.GetRefBonePose()[BoneIndex];
			if (RefSkeleton.GetParentIndex(BoneIndex) != INDEX_NONE)
			{
				AnimSequence.GetBoneTransform(BoneTransform, FSkeletonPoseBoneIndex(BoneIndex), SampleContext, bUseRawData);
			}
			BoneRelativeToRoot = BoneRelativeToRoot * BoneTransform;
		}

		return BoneRelativeToRoot;
	}
}
