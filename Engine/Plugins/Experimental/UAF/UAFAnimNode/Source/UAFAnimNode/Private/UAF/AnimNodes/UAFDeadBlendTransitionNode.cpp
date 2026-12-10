// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFDeadBlendTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFDeadBlendTransitionNode)

namespace UE::UAF
{
	namespace DeadBlendTransitionNode::Private
	{
		static bool bShowExtrapolations = false;

		FAutoConsoleVariableRef CVarShowExtrapolations(
			TEXT("a.DeadBlendTransitionNode.ShowExtrapolations"),
			bShowExtrapolations,
			TEXT("If to make DeadBlendTransitionNodes show extrapolations rather than the blend itself."),
			ECVF_Default);
	}

	FUAFAnimNodePtr FUAFDeadBlendTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		if (Duration <= 0.0f)
		{
			return Target;
		}

		return MakeAnimNode<FUAFDeadBlendTransitionNode>(Context, Source, Target, Duration, BlendOption, PhaseSync, ExtrapolationSettings);
	}

	FUAFDeadBlendTransitionNode::FUAFDeadBlendTransitionNode(
		FUAFAnimGraphUpdateContext& Context, 
		FUAFAnimNodePtr InSource, 
		FUAFAnimNodePtr InTarget, 
		float InDuration, 
		EAlphaBlendOption InBlendOption, 
		EUAFTimedTransitionPhaseSync PhaseSync,
		const FUAFExtrapolateTowardsSettings& ExtrapolationSettings)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, InDuration, InBlendOption, PhaseSync)
	{
		InitializeAs<FUAFDeadBlendTransitionNode>(Context);

		if (InSource && InTarget && InDuration > 0.0f)
		{
			PoseRecordOps.SetDebugOwner(this);
			PoseRecordOps.Get<4>().SetBlendOption(InBlendOption);

			PoseExtrapolateOps.SetDebugOwner(this);
			PoseExtrapolateOps.Get<0>().SetPoseSnapshot(&PrevSource);
			PoseExtrapolateOps.Get<1>().SetPoseSnapshot(&CurrSource);
			PoseExtrapolateOps.Get<2>().SetPoseSnapshot(&PrevTarget);
			PoseExtrapolateOps.Get<3>().SetPoseSnapshot(&CurrTarget);
			PoseExtrapolateOps.Get<4>().SetExtrapolationSettings(ExtrapolationSettings);
			PoseExtrapolateOps.Get<6>().SetBlendOption(InBlendOption);

			SetPostAnimOp(&PoseRecordOps);

			UpdateStage = 0;
		}
	}

	void FUAFDeadBlendTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFDeadBlendTransitionNode, FColor::Blue);

		FUAFTimedTransitionNode::PreUpdate(Context);

		// Completing clears the post anim op and drops the source, leaving the target to pass through
		// until a parent prunes this node. Carrying on below would put the extrapolation back and break
		// that, which matters wherever the parent is not a transition container and so never prunes.
		if (IsComplete())
		{
			return;
		}

		const float TargetWeight = DeadBlendTransitionNode::Private::bShowExtrapolations ? 0.0f :
			Duration > 0.0f && !IsComplete() ? 1.0f - TimeRemaining / Duration : 1.0f;

		if (UpdateStage == 0)
		{
			PrevDeltaTime = GetTransitionDeltaTime(Context);

			// Store and then re-load Source and Target poses into "Prev" buffers and set blend weight
			PoseRecordOps.Get<0>().SetPoseSnapshot(&PrevTarget);
			PoseRecordOps.Get<1>().SetPoseSnapshot(&PrevSource);
			PoseRecordOps.Get<2>().SetPoseSnapshot(&PrevSource);
			PoseRecordOps.Get<3>().SetPoseSnapshot(&PrevTarget);
			PoseRecordOps.Get<4>().SetInterpolationAlpha(TargetWeight);

			UpdateStage++;
		}
		else if (UpdateStage == 1)
		{
			CurrDeltaTime = GetTransitionDeltaTime(Context);

			// Store and then re-load Source and Target poses into "Curr" buffers and set blend weight
			PoseRecordOps.Get<0>().SetPoseSnapshot(&CurrTarget);
			PoseRecordOps.Get<1>().SetPoseSnapshot(&CurrSource);
			PoseRecordOps.Get<2>().SetPoseSnapshot(&CurrSource);
			PoseRecordOps.Get<3>().SetPoseSnapshot(&CurrTarget);
			PoseRecordOps.Get<4>().SetInterpolationAlpha(TargetWeight);

			UpdateStage++;
		}
		else if (UpdateStage == 2)
		{
			// Remove "Source" from blend since we don't require it anymore
			ClearSource();

			// Set Delta Time between "Prev" and "Curr" for Extrapolation Op
			PoseExtrapolateOps.Get<4>().SetPoseDeltaTime(CurrDeltaTime);

			// Set the extrapolation time based on the time since "Curr" was recorded
			PoseExtrapolateOps.Get<4>().SetExtrapolationTime(Duration - TimeRemaining - PrevDeltaTime - CurrDeltaTime);

			// Set the blend weight
			PoseExtrapolateOps.Get<6>().SetInterpolationAlpha(TargetWeight);

			// Switch the Op to Extrapolation
			SetPostAnimOp(&PoseExtrapolateOps);
		}
		else
		{
			checkNoEntry();
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFDeadBlendTransitionNode::GetDebugName() const
	{
		static FString DeadBlendTransitionName("Dead Blend Transition");
		return DeadBlendTransitionName;
	}

	UStruct* FUAFDeadBlendTransitionNode::GetDebugStruct() const
	{
		return FUAFDeadBlendTransitionDesc::StaticStruct();
	}
#endif

}
