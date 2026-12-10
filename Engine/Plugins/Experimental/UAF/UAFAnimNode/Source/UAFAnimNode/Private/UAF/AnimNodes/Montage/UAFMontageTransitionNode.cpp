// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/Montage/UAFMontageTransitionNode.h"

#include "Animation/AnimTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

namespace UE::UAF
{
	FUAFMontageTransitionNodeBase::FUAFMontageTransitionNodeBase(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, /*InDuration*/ 1.0f, EAlphaBlendOption::Custom, EUAFTimedTransitionPhaseSync::None)
		, MontageInstanceID(InMontageInstanceID)
	{
		checkf(InSource && InTarget, TEXT("A montage transition always wraps an existing source and a montage pose target."));
	}

	bool FUAFMontageTransitionNodeBase::IsComplete() const
	{
		return TransitionState != EUAFMontageTransitionState::BlendActive;
	}

	bool FUAFMontageTransitionNodeBase::IsAdditive() const
	{
		return false;
	}

	FUAFAnimNodePtr FUAFMontageTransitionNodeBase::SetSourceNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr NewSource)
	{
		FUAFAnimNodePtr Source = GetSource();
		SetSource(Context, NewSource);
		return Source;
	}

	void FUAFMontageTransitionNodeBase::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFMontageTransitionNode, FColor::Blue);

		// Check if any nested transitions are complete
		if (FUAFAnimNode* SourceChild = GetSource())
		{
			const IUAFTransitionNode* NestedTransition = Cast<IUAFTransitionNode>(SourceChild);
			if (NestedTransition && NestedTransition->IsComplete())
			{
				if (IUAFMontageTransitionNode* NestedMontageTransition = Cast<IUAFMontageTransitionNode>(SourceChild))
				{
					const FUAFAnimNodePtr NewSource = (NestedMontageTransition->GetMontageTransitionState() == EUAFMontageTransitionState::BlendCompleteToSource)
						? NestedMontageTransition->PruneSource()
						: NestedMontageTransition->PruneTarget();

					SetSource(Context, NewSource);
				}
			}
		}

		const FMontageBlendData* BlendDataPtr = nullptr;
		if (const FUAFMontageSlotData* SlotData = Context.FindScoped<FUAFMontageSlotData>())
		{
			BlendDataPtr = SlotData->FindBlendData(MontageInstanceID);
		}

		if (BlendDataPtr)
		{
			const FMontageBlendData& BlendData = *BlendDataPtr;
			MontageWeight = BlendData.NormalizedMontageWeight;
			bIsMontageBlendingOut = BlendData.bIsBlendingOut;
			UpdateBlendOp(BlendData);
			// If actively blending, check if we are now done
			if (TransitionState == EUAFMontageTransitionState::BlendActive)
			{
				if (CanCompleteTransitionToTarget(BlendData))
				{
					// Montage covers everything below: keep the montage (target), drop the source.
					CompleteToTarget();
				}
				else if (CanCompleteTransitionToSource(BlendData))
				{
					// Montage faded away: keep the source, drop the montage (target).
					CompleteToSource();
				}
			}
		}
		else
		{
			ResetBlendOp();
			CompleteToSource();
			MontageWeight = 0.0f;
			bIsMontageBlendingOut = false;
		}

		UpdateSourceIsBlendingOut();

		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "NormalizedMontageWeight", MontageWeight);
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "IsBlendingOut", bIsMontageBlendingOut);
	}

	void FUAFMontageTransitionNodeBase::UpdateSourceIsBlendingOut()
	{
		// Once the blend resolves one way or the other, neither pose fades away anymore
		const bool bIsBlendActive = TransitionState == EUAFMontageTransitionState::BlendActive;

		// A montage that blends out hands the pose back to the source, so the source stops fading away.
		//
		// We mark only the source, never the target, even though a montage that blends out is the pose that
		// fades. Two things make that safe. FUAFMontageSlotNode owns montage notifies and stamps their blend
		// out state from the montage blend data directly, so the target does not need the flag to filter them.
		// And FUAFMontageSlotNode::UpdateNodeTree only ever builds a target out of montage players and other
		// montage transitions, so no node that reads the flag can sit below one. Authored graph content always
		// arrives as the source, including the slot input pose.
		SetSourceIsBlendingOut(bIsBlendActive && !bIsMontageBlendingOut);
	}
	
	void FUAFMontageTransitionNodeBase::CompleteToTarget()
	{
		TransitionState = EUAFMontageTransitionState::BlendCompleteToTarget;
		NotifyParentComplete();
	}
	
	void FUAFMontageTransitionNodeBase::CompleteToSource()
	{
		TransitionState = EUAFMontageTransitionState::BlendCompleteToSource;
		NotifyParentComplete();
	}

	bool FUAFMontageTransitionNodeBase::CanCompleteTransitionToTarget(const FMontageBlendData& BlendData) const
	{
		return BlendData.NormalizedMontageWeight >= 1.0f - ZERO_ANIMWEIGHT_THRESH && !BlendData.bIsBlendingOut;
	}

	bool FUAFMontageTransitionNodeBase::CanCompleteTransitionToSource(const FMontageBlendData& BlendData) const
	{
		return BlendData.NormalizedMontageWeight <= ZERO_ANIMWEIGHT_THRESH && BlendData.bIsBlendingOut;
	}

	void FUAFMontageTransitionNodeBase::NotifyParentComplete() const
	{
		// Skip modifiers, otherwise the search walks back down into us and we notify ourself
		if (FUAFAnimNode* ParentNode = GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier))
		{
			if (IUAFTransitionContainerNode* ParentContainer = ParentNode->FindInterface<IUAFTransitionContainerNode>())
			{
				ParentContainer->NotifyTransitionComplete(*this);
			}
		}
	}

	void* FUAFMontageTransitionNodeBase::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFMontageTransitionNode::InterfaceId)
		{
			return static_cast<IUAFMontageTransitionNode*>(this);
		}

		if (Id == IUAFMontageDataNode::InterfaceId)
		{
			return static_cast<IUAFMontageDataNode*>(this);
		}

		return FUAFTimedTransitionNode::GetInterface(Id, VisitorStack);
	}

	float FUAFMontageTransitionNodeBase::GetChildBlendWeight(int32 ChildIndex) const
	{
		if (ChildIndex == SourceChildIndex)
		{
			return 1.0f - MontageWeight;
		}
		
		return MontageWeight;
	}

	EUAFMontageTransitionState FUAFMontageTransitionNodeBase::GetMontageTransitionState() const
	{
		return TransitionState;
	}

	int32 FUAFMontageTransitionNodeBase::GetMontageInstanceID() const
	{
		return MontageInstanceID;
	}

#if UAF_TRACE_ENABLED
	FString FUAFMontageTransitionNodeBase::GetDebugName() const
	{
		return FString::Printf(TEXT("Montage Transition")); 
	}

	UStruct* FUAFMontageTransitionNodeBase::GetDebugStruct() const
	{
		return FUAFTransitionDesc::StaticStruct();
	}

#endif
}
