// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/Montage/UAFMontageInertialTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

namespace UE::UAF
{
	FUAFMontageInertialTransitionNode::FUAFMontageInertialTransitionNode(
		FUAFAnimGraphUpdateContext& Context,
		FUAFAnimNodePtr InSource,
		FUAFAnimNodePtr InTarget,
		const FPoseValueBundleSnapshot& InPrevSource,
		const float InDuration,
		const float InPoseDeltaTime)
		: FUAFInertialBlendTransitionNode(Context, InSource, InTarget, InDuration)
	{
		InitializeAs<FUAFMontageInertialTransitionNode>(Context);

		// Both source poses were recorded before this update, the target is the rebuilt montage tree and has no history
		if (InSource && InTarget && InDuration > 0.0f)
		{
			SetHistory(InPrevSource, /*InPrevTarget*/ nullptr, InPoseDeltaTime);
		}
	}

	void FUAFMontageInertialTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFMontageInertialTransitionNode, FColor::Blue);

		// The rebuilt montage tree is our target, so completed montage transitions inside it are pruned here.
		// The source is the recorded slot output and holds no transitions.
		if (FUAFAnimNode* TargetChild = GetTarget())
		{
			const IUAFTransitionNode* NestedTransition = Cast<IUAFTransitionNode>(TargetChild);
			if (NestedTransition && NestedTransition->IsComplete())
			{
				if (IUAFMontageTransitionNode* NestedMontageTransition = Cast<IUAFMontageTransitionNode>(TargetChild))
				{
					const FUAFAnimNodePtr NewTarget = (NestedMontageTransition->GetMontageTransitionState() == EUAFMontageTransitionState::BlendCompleteToSource)
						? NestedMontageTransition->PruneSource()
						: NestedMontageTransition->PruneTarget();

					SetTarget(NewTarget);
				}
			}
		}

		FUAFInertialBlendTransitionNode::PreUpdate(Context);
	}

	void* FUAFMontageInertialTransitionNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFMontageTransitionNode::InterfaceId)
		{
			return static_cast<IUAFMontageTransitionNode*>(this);
		}

		if (Id == FUAFMontageInertialTransitionNode::InterfaceId)
		{
			return this;
		}

		return FUAFInertialBlendTransitionNode::GetInterface(Id, VisitorStack);
	}

	float FUAFMontageInertialTransitionNode::GetChildBlendWeight(int32 ChildIndex) const
	{
		// The target is shown at full weight under a decaying offset rather than cross-faded in.
		// Ramping its weight would attenuate everything that reads it, e.g. notifies from the slot input.
		return (ChildIndex == SourceChildIndex) ? 0.0f : 1.0f;
	}

	void FUAFMontageInertialTransitionNode::SetMontageTree(const FUAFAnimNodePtr& NewMontageTree)
	{
		SetTarget(NewMontageTree);
	}

	FUAFAnimNodePtr FUAFMontageInertialTransitionNode::SetSourceNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr NewSource)
	{
		ensureMsgf(false, TEXT("FUAFMontageInertialTransitionNode does not support replacing its source."));
		return nullptr;
	}

	EUAFMontageTransitionState FUAFMontageInertialTransitionNode::GetMontageTransitionState() const
	{
		// One-directional: always resolves to the rebuilt montage tree once the inertialization window has elapsed
		return IsComplete() ? EUAFMontageTransitionState::BlendCompleteToTarget : EUAFMontageTransitionState::BlendActive;
	}

#if UAF_TRACE_ENABLED
	FString FUAFMontageInertialTransitionNode::GetDebugName() const
	{
		static FString MontageInertialTransitionName("Montage Inertial Transition");
		return MontageInertialTransitionName;
	}

	UStruct* FUAFMontageInertialTransitionNode::GetDebugStruct() const
	{
		return FUAFTransitionDesc::StaticStruct();
	}
#endif
}
