// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFInertialBlendTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFInertialBlendTransitionNode)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFInertialBlendTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		if (Duration <= 0.0f)
		{
			return Target;
		}

		return MakeAnimNode<FUAFInertialBlendTransitionNode>(Context, Source, Target, Duration, PhaseSync);
	}

	FUAFInertialBlendTransitionNode::FUAFInertialBlendTransitionNode(
		FUAFAnimGraphUpdateContext& Context, 
		FUAFAnimNodePtr InSource, 
		FUAFAnimNodePtr InTarget, 
		float InDuration, 
		EUAFTimedTransitionPhaseSync PhaseSync)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, InDuration, UE::Anim::DefaultBlendOption, PhaseSync)
	{
		InitializeAs<FUAFInertialBlendTransitionNode>(Context);

		if (InSource && InTarget && InDuration > 0.0f)
		{
			PoseRecordOps.SetDebugOwner(this);
			PoseRecordOps.Get<0>().SetPoseSnapshot(&PrevTarget); // Pop & Store Target
			PoseRecordOps.Get<1>().SetPoseSnapshot(&PrevSource); // Pop & Store Source
			PoseRecordOps.Get<2>().SetPoseSnapshot(&PrevSource); // Push Source

			PoseRecordAndInertializeOps.SetDebugOwner(this);
			PoseRecordAndInertializeOps.Get<0>().SetPoseSnapshot(&CurrTarget); // Pop & Store Target
			PoseRecordAndInertializeOps.Get<1>().SetPoseSnapshot(&CurrSource); // Pop & Store Source
			PoseRecordAndInertializeOps.Get<2>().SetPoseSnapshot(&CurrTarget); // Push Target
			PoseRecordAndInertializeOps.Get<3>().SetPoseSnapshot(&PrevSource); // Push for Inertialization PrevSource
			PoseRecordAndInertializeOps.Get<4>().SetPoseSnapshot(&CurrSource); // Push for Inertialization CurrSource
			PoseRecordAndInertializeOps.Get<5>().SetPoseSnapshot(&PrevTarget); // Push for Inertialization PrevTarget
			PoseRecordAndInertializeOps.Get<6>().SetPoseSnapshot(&CurrTarget); // Push for Inertialization CurrTarget

			PoseInertializeOps.SetDebugOwner(this);
			PoseInertializeOps.Get<0>().SetPoseSnapshot(&PrevSource); // Push for Inertialization PrevSource
			PoseInertializeOps.Get<1>().SetPoseSnapshot(&CurrSource); // Push for Inertialization CurrSource
			PoseInertializeOps.Get<2>().SetPoseSnapshot(&PrevTarget); // Push for Inertialization PrevTarget
			PoseInertializeOps.Get<3>().SetPoseSnapshot(&CurrTarget); // Push for Inertialization CurrTarget

			SetPostAnimOp(&PoseRecordOps);

			UpdateStage = 0;
		}
	}

	void FUAFInertialBlendTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFInertialBlendTransitionNode, FColor::Blue);

		FUAFTimedTransitionNode::PreUpdate(Context);

		// The timed transition cleared our source and ops when it completed, the stage ops would pop a pose that is not ours
		if (IsComplete())
		{
			return;
		}

		if (UpdateStage == 0)
		{
			PrevDeltaTime = GetTransitionDeltaTime(Context);

			UpdateStage++;
		}
		else if (UpdateStage == 1)
		{
			if (!bHasHistory)
			{
				CurrDeltaTime = GetTransitionDeltaTime(Context);
			}

			// Set the Duration and time elapsed accouting for the missed frame
			const float InertializationDuration = FMath::Max(Duration - PrevDeltaTime, 0.0f);
			const float InertializationTimeElapsed = FMath::Max(InertializationDuration - TimeRemaining, 0.0f);
			PoseRecordAndInertializeOps.Get<7>().SetDuration(InertializationDuration);
			PoseRecordAndInertializeOps.Get<7>().SetTimeElapsed(InertializationTimeElapsed);
			PoseRecordAndInertializeOps.Get<7>().SetPoseDeltaTime(CurrDeltaTime);

			// Switch the Op to Record and Inertialization
			SetPostAnimOp(&PoseRecordAndInertializeOps);

			UpdateStage++;
		}
		else if (UpdateStage == 2)
		{
			// Remove "Source" from blend since we don't require it anymore
			ClearSource();

			// Set the Duration and time elapsed accouting for the missed frame
			const float InertializationDuration = FMath::Max(Duration - PrevDeltaTime, 0.0f);
			const float InertializationTimeElapsed = FMath::Max(InertializationDuration - TimeRemaining, 0.0f);
			PoseInertializeOps.Get<4>().SetDuration(InertializationDuration);
			PoseInertializeOps.Get<4>().SetTimeElapsed(InertializationTimeElapsed);
			PoseInertializeOps.Get<4>().SetPoseDeltaTime(CurrDeltaTime);

			// Switch the Op to Inertialization
			SetPostAnimOp(&PoseInertializeOps);
		}
		else
		{
			checkNoEntry();
		}
	}

	void FUAFInertialBlendTransitionNode::SetHistory(const FPoseValueBundleSnapshot& InPrevSource, const FPoseValueBundleSnapshot* InPrevTarget, float InPoseDeltaTime)
	{
		check(UpdateStage == 0 && GetSource() && GetTarget() && Duration > 0.0f);

		PrevSource = InPrevSource;
		CurrDeltaTime = InPoseDeltaTime;
		bHasHistory = true;

		if (InPrevTarget)
		{
			PrevTarget = *InPrevTarget;
		}
		else
		{
			// There is only one frame of the target, so the current target stands in for the previous one
			PoseRecordAndInertializeOps.Get<5>().SetPoseSnapshot(&CurrTarget);
			PoseInertializeOps.Get<2>().SetPoseSnapshot(&CurrTarget);
		}

		// Recording the source for an update first would freeze the output on it for that update
		UpdateStage = 1;
		SetPostAnimOp(&PoseRecordAndInertializeOps);
	}

#if UAF_TRACE_ENABLED
	FString FUAFInertialBlendTransitionNode::GetDebugName() const
	{
		static FString InertialBlendTransitionName("Inertial Blend Transition");
		return InertialBlendTransitionName;
	}

	UStruct* FUAFInertialBlendTransitionNode::GetDebugStruct() const
	{
		return FUAFInertialBlendTransitionDesc::StaticStruct();
	}
#endif

}
