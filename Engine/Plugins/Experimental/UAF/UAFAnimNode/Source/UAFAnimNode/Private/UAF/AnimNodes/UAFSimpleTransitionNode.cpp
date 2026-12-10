// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSimpleTransitionNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFSimpleTransitionNode);

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFSimpleTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		float ResolvedDuration = Duration.GetValue(VariablesOwner);
		if (ResolvedDuration <= 0.0f)
		{
			return Target;
		}

		return MakeAnimNode<FUAFSimpleTransitionNode>(Context, Source, Target, ResolvedDuration, static_cast<EAlphaBlendOption>(BlendOption.GetValue(VariablesOwner)), static_cast<EUAFTimedTransitionPhaseSync>(PhaseSync.GetValue(VariablesOwner)));
	}

	FUAFSimpleTransitionNode::FUAFSimpleTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, float InDuration, EAlphaBlendOption InBlendOption, EUAFTimedTransitionPhaseSync PhaseSync)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, InDuration, InBlendOption, PhaseSync)
	{
		InitializeAs<FUAFSimpleTransitionNode>(Context);

		if (InSource && InTarget && InDuration > 0.0f)
		{
			BlendAnimOp.SetDebugOwner(this);
			BlendAnimOp.SetBlendOption(InBlendOption);
			
			SetPostAnimOp(&BlendAnimOp);
		}
	}

	void FUAFSimpleTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFSimpleTransitionNode, FColor::Blue);

		FUAFTimedTransitionNode::PreUpdate(Context);
		
		if (!IsComplete())
		{
			BlendAnimOp.SetInterpolationAlpha(GetTargetWeight());
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFSimpleTransitionNode::GetDebugName() const
	{
		static FString SimpleTransitionName("Simple Transition");
		return SimpleTransitionName;
	}

	UStruct* FUAFSimpleTransitionNode::GetDebugStruct() const
	{
		return FUAFSimpleTransitionDesc::StaticStruct();
	}
#endif

	void FUAFSimpleTransitionNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFTimedTransitionNode::NetSerialize(NetAr);
	}

	void FUAFSimpleTransitionNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFTimedTransitionNode::PostNetSerialize(Context);

		// A completed transition has already cleared its op and pruned its source
		InitializeAs<FUAFSimpleTransitionNode>(Context);

		if (!IsComplete() && GetSource() && GetTarget())
		{
			BlendAnimOp.SetDebugOwner(this);
			BlendAnimOp.SetBlendOption(BlendOption);
			BlendAnimOp.SetInterpolationAlpha(GetTargetWeight());

			SetPostAnimOp(&BlendAnimOp);
		}
	}

}
