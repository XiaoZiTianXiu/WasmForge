// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFTimedTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

namespace UE::UAF
{
	FUAFTimedTransitionNode::FUAFTimedTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, float InDuration, EAlphaBlendOption InBlendOption, 
													EUAFTimedTransitionPhaseSync InPhaseSync)
		: FUAFAnimNode(Context)
		, Duration(InDuration)
		, BlendOption(InBlendOption)
		, PhaseSync(InPhaseSync)
		, TimeRemaining(InDuration)
	{
		checkf(InSource || InTarget, TEXT("Must have a source and/or target to generate a transition"));
		InitializeAs<FUAFTimedTransitionNode>(Context);

		SetPostAnimOp(nullptr);

		// Reserve both child slots so the accessors can address them by index
		AddChild(nullptr);
		AddChild(nullptr);

		if (InSource && InTarget && InDuration > 0.0f)
		{
			SetSource(Context, InSource);
			SetTarget(InTarget);

			if (PhaseSync != EUAFTimedTransitionPhaseSync::None)
			{
				if (IUAFAnimNodeTimeline* SourceTimeline = InSource->FindInterface<IUAFAnimNodeTimeline>())
				{
					FUAFAnimNodeTimelineState SourceTimelineState;
					SourceTimeline->GetTimelineState(SourceTimelineState);
					
					if (IUAFAnimNodeTimeline* TargetTimeline = InTarget->FindInterface<IUAFAnimNodeTimeline>())
					{
						if (SourceTimelineState.CurrentPhase.IsValid())
						{
							// ensure the target animation starts phase synced with the source
							FUAFAnimNodeTimelineInitParams InitParams = { EUAFAnimNodeTimelineInitType::Phase, SourceTimelineState.CurrentPhase.GetValue() };
							TargetTimeline->SetTimelineInitParams(InitParams);
						}
					}

					if (PhaseSync == EUAFTimedTransitionPhaseSync::Continuous)
					{
						// we only implement IUAFAnimNodeTimeline in continuous mode, so no need to copy state otherwise
						TimelineState = SourceTimelineState;
					}
				}
			}
		}
		else if (InTarget)
		{
			// We only have a target or our duration is zero, we'll snap to it
			SetTarget(InTarget);

			Duration = 0.0f;
			TimeRemaining = 0.0f;
		}
		else
		{
			// We have no target, we cannot transition meaningfully
			// We do not track the source, we'll pop to the bind pose
			Duration = 0.0f;
			TimeRemaining = 0.0f;
		}
	}

	void FUAFTimedTransitionNode::SetSource(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& NewSource)
	{
		if (!NewSource)
		{
			ClearSource();
			return;
		}

		if (FUAFBlendOutModifierNode* SourceModifier = GetSourceModifier())
		{
			SourceModifier->SetWrappedNode(NewSource);
			return;
		}

		// A modifier without a pose to wrap produces no output, so we only create one with a source
		FUAFAnimNodePtr NewSourceModifier = MakeAnimNode<FUAFBlendOutModifierNode>(Context);
		FUAFBlendOutModifierNode* SourceModifier = static_cast<FUAFBlendOutModifierNode*>(NewSourceModifier.GetReference());
		SourceModifier->SetIsBlendingOut(bSourceIsBlendingOut);
		SourceModifier->SetWrappedNode(NewSource);

		SetChildAt(SourceChildIndex, NewSourceModifier);
	}

	void FUAFTimedTransitionNode::NotifyTransitionComplete(const IUAFTransitionNode& TransitionNode)
	{
		bNestedTransitionComplete = true;
	}

	FUAFAnimNodePtr FUAFTimedTransitionNode::ReleaseSource()
	{
		checkf(IsComplete(), TEXT("Attempting to release ownership of the transition source before it has completed."));

		FUAFAnimNodePtr Source = GetSource();
		ClearSource();

		return Source;
	}

	FUAFAnimNodePtr FUAFTimedTransitionNode::ReleaseTarget()
	{
		checkf(IsComplete(), TEXT("Attempting to release ownership of the transition target before it has completed."));

		FUAFAnimNodePtr Target = GetTarget();
		SetTarget(nullptr);

		return Target;
	}

	float FUAFTimedTransitionNode::GetChildBlendWeight(int32 ChildIndex) const
	{
		if (IsComplete() || Duration <= 0.0f)
		{
			return (ChildIndex == SourceChildIndex) ? 0.0f : 1.0f;
		}
		
		const float SourceWeight = FMath::Clamp(TimeRemaining / Duration, 0.0f, 1.0f);
		return (ChildIndex == SourceChildIndex) ? SourceWeight : (1.0f - SourceWeight);
	}

	void FUAFTimedTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFBasocTransitionNode, FColor::Blue);

		if (!IsComplete())
		{
			TimeRemaining -= GetTransitionDeltaTime(Context);

			if (TimeRemaining <= 0.0f)
			{
				// Transition is done
				TimeRemaining = 0.0f;

				// Prune our source and stop blending
				ClearSource();
				SetPostAnimOp(nullptr);

				// Skip modifiers, otherwise the search walks back down into us and we notify ourself
				if (FUAFAnimNode* ParentNode = GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier))
				{
					// if our parent implements IUAFTransitionContainerNode notify it that we can be pruned
					if (IUAFTransitionContainerNode* ParentContainer = ParentNode->FindInterface<IUAFTransitionContainerNode>())
					{
						ParentContainer->NotifyTransitionComplete(*this);
					}
				}
			}
			else
			{
				// Nested transition has notified us that it is complete
				if (bNestedTransitionComplete)
				{
					if (FUAFAnimNode* SourceChild = GetSource())
					{
						// If we have a nested transition as our source, prune it when it completes
						if (IUAFTransitionNode* NestedTransition = Cast<IUAFTransitionNode>(SourceChild))
						{
							if (NestedTransition->IsComplete())
							{
								FUAFAnimNodePtr NewSource = NestedTransition->Prune();
								SetSource(Context, NewSource);
							}
						}
					}
					bNestedTransitionComplete = false;
				}

				const float TargetWeight = GetTargetWeight();
				
				if (PhaseSync == EUAFTimedTransitionPhaseSync::Continuous && TargetWeight < 1.0f)
				{
					float TargetPhase;
					if (!Context.GetTargetPhase(TargetPhase)) //  if TargetPhase is already set, a parent node is driving sync, and we don't have to
					{
						ComputePhaseVelocity(Context.GetDeltaTime());						
						if (TimelineState.AdvancePhase(Context.GetDeltaTime()))
						{
							Context.SetTargetPhase(TimelineState.CurrentPhase.GetValue());
							bPushedTargetPhase = true;
						}
					}
				}

				UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "TransitionTargetWeight", TargetWeight);
			}
		}
		else
		{
			// verify that the post anim op was cleared when we became complete
			ensure(GetPostAnimOp() == nullptr);
			
			// Skip modifiers, otherwise the search walks back down into us and we notify ourself
			if (FUAFAnimNode* ParentNode = GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier))
			{
				// if we are here, we've already notified our parent that we can be pruned, but have not been pruned.
				// notify again, as this can happen if this node was re-parented before it's parent had a chance to prune it.

				if (IUAFTransitionContainerNode* ParentContainer = ParentNode->FindInterface<IUAFTransitionContainerNode>())
				{
					ParentContainer->NotifyTransitionComplete(*this);
				}
			}
		}
	}

	void* FUAFTimedTransitionNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFTransitionNode::InterfaceId)
		{
			return static_cast<IUAFTransitionNode*>(this);
		}

		if (Id == IUAFTransitionContainerNode::InterfaceId)
		{
			return static_cast<IUAFTransitionContainerNode*>(this);
		}
		
		if (PhaseSync == EUAFTimedTransitionPhaseSync::Continuous && Id == IUAFAnimNodeTimeline::InterfaceId)
		{
			// only implement the timeline interface in continuous sync mode... otherwise, pass through to Target Node
			return static_cast<IUAFAnimNodeTimeline*>(this);
		}

		VisitorStack.Add(GetTarget());

		return nullptr;
	}
	
	void FUAFTimedTransitionNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		if (bPushedTargetPhase)
		{
			// we were driving syncronization, clear the target phase
			Context.ClearTargetPhase();
			bPushedTargetPhase = false;
		}
		
		// bubble up timeline state (this is possible to move into the Blending Op, but adds some complexity)
		if (PhaseSync == EUAFTimedTransitionPhaseSync::Continuous)
		{
			// in Phase Synced mode, blend the timeline states from child nodes
			// outside of Phase Synced mode we don't implement the timeline interface so we don't need to do anything
			
			IUAFAnimNodeTimeline* TimelineA;
			IUAFAnimNodeTimeline* TimelineB;
			GetChildTimelines(TimelineA, TimelineB);
		
			if (TimelineA && TimelineB)
			{
				// we have two active children, blend up phase data from our children
				FUAFAnimNodeTimelineState TimelineStateA;
				TimelineA->GetTimelineState(TimelineStateA);
			
				FUAFAnimNodeTimelineState TimelineStateB;
				TimelineB->GetTimelineState(TimelineStateB);
				
				float AlphaValue = GetTargetWeight(); // todo: make this an overridable virtual function so it can be a proper curve
				FUAFAnimNodeTimelineState::Combine(TimelineStateA, TimelineStateB, AlphaValue, TimelineState);
			}
			else if (TimelineA)
			{
				TimelineA->GetTimelineState(TimelineState);
			}
			else if (TimelineB)
			{
				TimelineB->GetTimelineState(TimelineState);
			}
		}
	}
	
	void FUAFTimedTransitionNode::GetChildTimelines(IUAFAnimNodeTimeline*& TimelineA, IUAFAnimNodeTimeline*& TimelineB)
	{
		const FUAFAnimNodePtr& ChildA = GetSource();
		const FUAFAnimNodePtr& ChildB = GetTarget();
		TimelineA = nullptr;
		TimelineB = nullptr;
		
		if (ChildA.IsValid())
		{
			TimelineA = ChildA->FindInterface<IUAFAnimNodeTimeline>();
		}
		if (ChildB.IsValid())
		{
			TimelineB = ChildB->FindInterface<IUAFAnimNodeTimeline>();
		}	
	}
	
	FPhaseValue FUAFTimedTransitionNode::ComputePhaseVelocity(float DeltaTime)
	{
		IUAFAnimNodeTimeline* TimelineA;
		IUAFAnimNodeTimeline* TimelineB;
		GetChildTimelines(TimelineA, TimelineB);
		
		if (TimelineA && TimelineB)
		{
			// we have two active children, blend up phase data from our children
			FPhaseValue PhaseVelocityA = TimelineA->ComputePhaseVelocity(DeltaTime);
			FPhaseValue PhaseVelocityB = TimelineB->ComputePhaseVelocity(DeltaTime);
			float AlphaValue = GetTargetWeight(); // todo: make this an overridable virtual function so it can be a proper curve
			TimelineState.PhaseVelocity = FPhaseValue::Lerp(PhaseVelocityA, PhaseVelocityB, AlphaValue);
		}
		else if (TimelineA)
		{
			TimelineState.PhaseVelocity = TimelineA->ComputePhaseVelocity(DeltaTime);
		}
		else if (TimelineB)
		{
			TimelineState.PhaseVelocity = TimelineB->ComputePhaseVelocity(DeltaTime);
		}	
		
		return TimelineState.PhaseVelocity;
	}

	void FUAFTimedTransitionNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState = TimelineState;
	}

	float FUAFTimedTransitionNode::GetSourceWeight() const
	{
		return Duration > 0.0f && !IsComplete() ? TimeRemaining / Duration : 0.0f;
	}

	float FUAFTimedTransitionNode::GetTargetWeight() const
	{
		return Duration > 0.0f && !IsComplete() ? 1.0f - TimeRemaining / Duration : 1.0f;
	}

#if UAF_TRACE_ENABLED
	FString FUAFTimedTransitionNode::GetDebugName() const
	{
		static FString TimedTransitionName("Timed Transition");
		return TimedTransitionName;
	}

	UStruct* FUAFTimedTransitionNode::GetDebugStruct() const
	{
		return FUAFTransitionDesc::StaticStruct();
	}
#endif
	
	void FUAFTimedTransitionNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFAnimNode::NetSerialize(NetAr);

		FUAFMemoryArchive& Ar = NetAr;

		Ar << Duration;
		Ar << BlendOption;
		Ar << PhaseSync;

		Ar << TimeRemaining;
		Ar << bNestedTransitionComplete;

		// The source modifier carries its own copy, this one is for the next source we get
		Ar << bSourceIsBlendingOut;
	}

	void FUAFTimedTransitionNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PostNetSerialize(Context);

		// The snapshot holds the children of a transition, which reserves both slots, and GetSource assumes
		// the type of the source slot
		checkf(GetNumChildren() == 2, TEXT("A transition needs two child slots, the snapshot holds %d"), GetNumChildren());
		checkf(!GetChildAt(SourceChildIndex) || GetChildAt(SourceChildIndex)->GetTypeId() == FUAFBlendOutModifierNode::AnimNodeTypeId,
			TEXT("A transition source slot must hold a blend out modifier"));
	}

}