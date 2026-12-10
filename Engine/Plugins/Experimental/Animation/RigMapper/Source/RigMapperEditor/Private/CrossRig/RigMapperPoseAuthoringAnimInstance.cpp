// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseAuthoringAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "AnimNode_ControlRig_ExternalSource.h"
#include "AnimNodes/AnimNode_PoseBlendNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigMapperPoseAuthoringAnimInstance)

namespace UE::RigMapper::PoseAuthoring::Private
{
	struct FAuthoringControlRigNode : FAnimNode_ControlRig_ExternalSource
	{
		FAuthoringControlRigNode()
		{
			// An unlinked Source supplies the reference pose. Reset bones and curves before every solve so
			// additive rig operations cannot accumulate, without resetting the tool's authored control values.
			bResetInputPoseToInitial = true;
			bTransferInputPose = true;
			bTransferInputCurves = true;
			InputSettings.bUpdatePose = true;
			InputSettings.bUpdateCurves = true;
			OutputSettings.bUpdatePose = true;
			OutputSettings.bUpdateCurves = true;
		}
	};

	struct FAuthoringAnimInstanceProxy : FAnimInstanceProxy
	{
		explicit FAuthoringAnimInstanceProxy(UAnimInstance* InInstance)
			: FAnimInstanceProxy(InInstance)
		{
			PoseBlend.SourcePose.SetLinkNode(&Node);
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			GetCustomRootNode()->Evaluate_AnyThread(Output);
			return true;
		}

		virtual FAnimNode_Base* GetCustomRootNode() override
		{
			return PoseBlend.PoseAsset ? static_cast<FAnimNode_Base*>(&PoseBlend) : static_cast<FAnimNode_Base*>(&Node);
		}

		virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override
		{
			OutNodes.Add(&Node);
			OutNodes.Add(&PoseBlend);
		}

		FAuthoringControlRigNode Node;
		FAnimNode_PoseBlendNode PoseBlend;
	};
}

URigMapperPoseAuthoringAnimInstance::URigMapperPoseAuthoringAnimInstance(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bUseMultiThreadedAnimationUpdate = false;
}

void URigMapperPoseAuthoringAnimInstance::SetControlRig(UControlRig* InControlRig, UPoseAsset* InPoseAsset)
{
	PoseAsset = InPoseAsset;
	UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy& Proxy =
		GetProxyOnGameThread<UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy>();
	Proxy.Node.SetControlRig(InControlRig);
	Proxy.PoseBlend.PoseAsset = InPoseAsset;
	// External-source nodes bind their target during Initialize_AnyThread, not in SetControlRig.
	InitializeAnimation();
}

#if WITH_DEV_AUTOMATION_TESTS
void URigMapperPoseAuthoringAnimInstance::CacheBonesForTest()
{
	UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy& Proxy =
		GetProxyOnGameThread<UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy>();
	Proxy.GetCustomRootNode()->CacheBones_AnyThread(FAnimationCacheBonesContext(&Proxy));
}

void URigMapperPoseAuthoringAnimInstance::EvaluatePoseForTest(FPoseContext& OutPose)
{
	GetProxyOnGameThread<UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy>().Evaluate(OutPose);
}
#endif

FAnimInstanceProxy* URigMapperPoseAuthoringAnimInstance::CreateAnimInstanceProxy()
{
	return new UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy(this);
}

void URigMapperPoseAuthoringAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<UE::RigMapper::PoseAuthoring::Private::FAuthoringAnimInstanceProxy*>(InProxy);
}
