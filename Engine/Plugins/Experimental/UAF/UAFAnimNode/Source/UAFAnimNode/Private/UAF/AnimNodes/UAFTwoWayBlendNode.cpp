// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"

#include "Module/AnimNextModuleInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFTwoWayBlendNode)

namespace UE::UAF
{
	FUAFTwoWayBlendNode::FUAFTwoWayBlendNode(FUAFAnimGraphUpdateContext& Context, const FUAFTwoWayBlendDesc& InDesc)
		: FUAFAnimNode(Context), Desc(InDesc)
	{
		InitializeAs<FUAFTwoWayBlendNode>(Context);
		
		BlendAnimOp.SetDebugOwner(this);

		// always have two chilren (sometimes one or the other may be null if it is inactive)
		AddChild(nullptr);
		AddChild(nullptr);
		
		AlphaValue = Desc.Alpha.GetValue(Context.GetVariablesOwner());

		CreateChildren(Context);
	}

	FUAFAnimNodePtr FUAFTwoWayBlendNode::CreateChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodeDesc* ChildData) const
	{
		if (ChildData)
		{
			FUAFAnimNodePtr NewChild = ChildData->CreateInstance(Context);
			
			if (Desc.bSyncPhase)
				{
				if (IUAFAnimNodeTimeline* Timeline = NewChild->FindInterface<IUAFAnimNodeTimeline>())
				{
					if (TimelineState.CurrentPhase.IsValid())
					{
						// when syncing phase, initialize child timelines to match the current phase.
						Timeline->SetTimelineInitParams({EUAFAnimNodeTimelineInitType::Phase, TimelineState.CurrentPhase.GetValue()});
					}
				}
			}
			return NewChild;
		}
		
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}

	void FUAFTwoWayBlendNode::CreateChildren(FUAFAnimGraphUpdateContext& Context)
	{
		bool bFirstChildActive = AlphaValue < 1;
		bool bSecondChildActive = AlphaValue > 0;

		// create/destroy children based on AlphaValue (we could also have a mode where we pre-allocate children and never destroy them)
		// Alpha <= 0 : only first child is non-null
		// Alpha >= 1 : only second child is non-null
		
		if (bFirstChildActive)
		{
			if (!GetChildAt(ChildAIndex))
			{
				SetChildAt(ChildAIndex,CreateChild(Context, Desc.InputA.Get().GetPtr()));
			}
		}
		else
		{
			if (GetChildAt(ChildAIndex))
			{
				SetChildAt(ChildAIndex, nullptr);
			}		
		}
		
		if (bSecondChildActive)
		{
			if (!GetChildAt(ChildBIndex))
			{
				SetChildAt(ChildBIndex,CreateChild(Context, Desc.InputB.Get().GetPtr()));
			}
		}
		else
		{
			if (GetChildAt(ChildBIndex))
			{
				SetChildAt(ChildBIndex, nullptr);
			}		
		}
	}

	void FUAFTwoWayBlendNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		const float PreviousAlphaValue = AlphaValue;
#endif

		if (!Context.IsBlendingOut() || Desc.bUpdateAlphaOnBlendOut)
		{
			AlphaValue = Desc.Alpha.GetValue(Context.GetVariablesOwner());
		}

		CreateChildren(Context);
		
		bool bFirstChildActive = GetChildAt(0).IsValid();
		bool bSecondChildActive = GetChildAt(1).IsValid();

		if (bFirstChildActive && bSecondChildActive)
		{
			// Both children active, setup post anim op
			BlendAnimOp.SetInterpolationAlpha(AlphaValue);
			BlendAnimOp.SetRotationSpace(Desc.BlendRotationSpace.GetValue<EUAFBlendRotationSpace>(Context.GetVariablesOwner()));
			if (!GetPostAnimOp())
			{
				SetPostAnimOp(&BlendAnimOp);
			}
		}
		else
		{
			if (GetPostAnimOp())
			{
				SetPostAnimOp(nullptr);
			}
		}
		
		if (Desc.bSyncPhase)
		{
			float TargetPhase;
			if (!Context.GetTargetPhase(TargetPhase)) //  if TargetPhase is already set, a parent node is driving sync, and we don't have to
			{
				// we don't have to do any syncing when only one child is active
				if (bFirstChildActive && bSecondChildActive)
				{
					ComputePhaseVelocity(Context.GetDeltaTime());						
					
					if (TimelineState.AdvancePhase(Context.GetDeltaTime()))
					{
						Context.SetTargetPhase(TimelineState.CurrentPhase.GetValue());
						bPushedTargetPhase = true;
					}
				}
			}
		}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		if ((PreviousAlphaValue < 0.5f) != (AlphaValue < 0.5f))
		{
			// Our alpha value passed the midpoint threshold which invalidates any cached queries
			Context.InvalidateInterfaceCaches(*this);
		}
#endif
	}

	void FUAFTwoWayBlendNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		if (bPushedTargetPhase)
		{
			// we were driving syncronization, clear the target phase
			Context.ClearTargetPhase();
			bPushedTargetPhase = false;
		}
		
		// bubble up timeline state (this is possible to move into the Blending Op, but adds some complexity)
		if (Desc.bSyncPhase)
		{
			// in Phase Synced mode, blend the timeline states from child nodes
			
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
		else
		{
			// in non Phase Synced mode, copy up the timeline state from highest weight child
			
			IUAFAnimNodeTimeline* TimelineA;
			IUAFAnimNodeTimeline* TimelineB;
			GetChildTimelines(TimelineA, TimelineB);
			
			if (AlphaValue < 0.5f && TimelineA)
			{
				TimelineA->GetTimelineState(TimelineState);
			}
			else if (TimelineB)
			{
				TimelineB->GetTimelineState(TimelineState);
			}
		}
	}
	
	float FUAFTwoWayBlendNode::GetChildBlendWeight(int32 ChildIndex) const
	{
		return (ChildIndex == ChildBIndex) ? AlphaValue : (1.0f - AlphaValue);
	}

	FPhaseValue FUAFTwoWayBlendNode::ComputePhaseVelocity(float DeltaTime)
	{
		// phase sync:
		// Here we recursively blend timeline state through the tree, including predicted phase velocity based on the passed in DeltaTime
		// - This will need recursion removed
		// - And can also be optimized to skip calling children when it is known their phase velocity will not change from last frame

		IUAFAnimNodeTimeline* TimelineA;
		IUAFAnimNodeTimeline* TimelineB;
		GetChildTimelines(TimelineA, TimelineB);
		
		if (TimelineA && TimelineB)
		{
			// we have two active children, blend up phase data from our children
			FPhaseValue PhaseVelocityA = TimelineA->ComputePhaseVelocity(DeltaTime);
			FPhaseValue PhaseVelocityB = TimelineB->ComputePhaseVelocity(DeltaTime);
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

	void* FUAFTwoWayBlendNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeTimeline::InterfaceId)
		{
			return static_cast<IUAFAnimNodeTimeline* >(this);
		}
		
		const FUAFAnimNodePtr& ChildA = GetChildAt(ChildAIndex);
		const FUAFAnimNodePtr& ChildB = GetChildAt(ChildBIndex);
		
		// push children in reverse priority order (null children are handled during traversal, so simpler to just not check here)
		if (AlphaValue < 0.5f)
		{
			VisitorStack.Add(ChildB);
			VisitorStack.Add(ChildA);
		}
		else
		{
			VisitorStack.Add(ChildA);
			VisitorStack.Add(ChildB);
		}
		
		return nullptr;
	}

#if UAF_TRACE_ENABLED
	FString FUAFTwoWayBlendNode::GetDebugName() const
	{
		static FString TwoWayBlendName("Two Way Blend");
		return TwoWayBlendName;
	}

	UStruct* FUAFTwoWayBlendNode::GetDebugStruct() const
	{
		return FUAFTwoWayBlendDesc::StaticStruct();
	}
#endif
	
	
	void FUAFTwoWayBlendNode::GetChildTimelines(IUAFAnimNodeTimeline*& TimelineA, IUAFAnimNodeTimeline*& TimelineB)
	{
		const FUAFAnimNodePtr& ChildA = GetChildAt(0);
		const FUAFAnimNodePtr& ChildB = GetChildAt(1);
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
	

	void FUAFTwoWayBlendNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState = TimelineState;
	}

	void FUAFTwoWayBlendNode::SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InInitParams)
	{
		IUAFAnimNodeTimeline* TimelineA = nullptr;
		IUAFAnimNodeTimeline* TimelineB = nullptr;
		
		GetChildTimelines(TimelineA, TimelineB);
		if (TimelineA)
		{
			TimelineA->SetTimelineInitParams(InInitParams);
		}
		
		if (TimelineB)
		{
			TimelineB->SetTimelineInitParams(InInitParams);
		}
		
		if (InInitParams.Type == EUAFAnimNodeTimelineInitType::Phase)
		{
			TimelineState.CurrentPhase = InInitParams.Offset;
		}
			
	}

	FUAFAnimNodePtr FUAFTwoWayBlendDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFTwoWayBlendNode>(Context, *this);
	}
}
