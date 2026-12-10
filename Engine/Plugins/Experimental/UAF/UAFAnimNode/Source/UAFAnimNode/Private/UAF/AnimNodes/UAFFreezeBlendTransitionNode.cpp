// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFFreezeBlendTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFFreezeBlendTransitionNode)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFFreezeBlendTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		if (Duration <= 0.0f)
		{
			return Target;
		}

		return MakeAnimNode<FUAFFreezeBlendTransitionNode>(Context, Source, Target, Duration, BlendOption, PhaseSync);
	}

	FUAFFreezeBlendTransitionNode::FUAFFreezeBlendTransitionNode(
		FUAFAnimGraphUpdateContext& Context, 
		FUAFAnimNodePtr InSource, 
		FUAFAnimNodePtr InTarget, 
		float InDuration, 
		EAlphaBlendOption InBlendOption, 
		EUAFTimedTransitionPhaseSync PhaseSync)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, InDuration, InBlendOption, PhaseSync)
	{
		InitializeAs<FUAFFreezeBlendTransitionNode>(Context);

		if (InSource && InTarget && InDuration > 0.0f)
		{
			PoseRecordOps.SetDebugOwner(this);
			PoseRecordOps.Get<0>().SetPoseSnapshot(&Source);
			PoseRecordOps.Get<1>().SetPoseSnapshot(&Source);
			PoseRecordOps.Get<2>().SetBlendOption(InBlendOption);

			PoseLoadOps.SetDebugOwner(this);
			PoseLoadOps.Get<0>().SetPoseSnapshot(&Source);
			PoseLoadOps.Get<2>().SetBlendOption(InBlendOption);

			SetPostAnimOp(&PoseRecordOps);

			UpdateStage = 0;
		}
	}

	void FUAFFreezeBlendTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFFreezeBlendTransitionNode, FColor::Blue);

		FUAFTimedTransitionNode::PreUpdate(Context);

		if (UpdateStage == 0)
		{
			// Set interpolation weight
			PoseRecordOps.Get<2>().SetInterpolationAlpha(GetTargetWeight());

			UpdateStage++;
		}
		else if (UpdateStage == 1)
		{
			// Remove "Source" from blend since we don't require it anymore
			ClearSource();

			// Set interpolation weight
			PoseLoadOps.Get<2>().SetInterpolationAlpha(GetTargetWeight());

			// Switch the Op
			SetPostAnimOp(&PoseLoadOps);
		}
		else
		{
			checkNoEntry();
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFFreezeBlendTransitionNode::GetDebugName() const
	{
		static FString FreezeBlendTransitionName("Freeze Blend Transition");
		return FreezeBlendTransitionName;
	}

	UStruct* FUAFFreezeBlendTransitionNode::GetDebugStruct() const
	{
		return FUAFFreezeBlendTransitionDesc::StaticStruct();
	}
#endif

}
