// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFBlendByBoolNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBlendByBoolNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFBlendByBoolNode);

namespace UE::UAF
{
FUAFBlendByBoolNode::FUAFBlendByBoolNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendByBoolNodeDesc& InDesc)
	: FUAFBlendStackNode(Context)
	, Desc(&InDesc)
{
	InitializeAs<FUAFBlendByBoolNode>(Context);

	// Read the initial bool value, preferring a binding over the data's literal value.
	bCurrentValue = Desc->BoolValue.GetValue(Context.GetVariablesOwner());

	if (bCurrentValue)
	{
		if (Desc->TrueNode.IsValid())
		{
			TransitionTo(Context, Desc->TrueNode.Get()->CreateInstance(Context));
		}
	}
	else
	{
		if (Desc->FalseNode.IsValid())
		{
			TransitionTo(Context, Desc->FalseNode.Get()->CreateInstance(Context));
		}
	}
}

void FUAFBlendByBoolNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	FUAFBlendStackNode::PreUpdate(Context);

	bool bNewValue = Desc->BoolValue.GetValue(Context.GetVariablesOwner());

	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Bool", bNewValue);

	if (bCurrentValue != bNewValue)
	{
		bCurrentValue = bNewValue;
		if (bCurrentValue)
		{
			if (Desc->TrueNode.IsValid())
			{
				TransitionTo(Context, Desc->TrueNode.Get()->CreateInstance(Context), Desc->Transition.GetPtr());
			}
		}
		else
		{
			if (Desc->FalseNode.IsValid())
			{
				TransitionTo(Context, Desc->FalseNode.Get()->CreateInstance(Context), Desc->Transition.GetPtr());
			}
		}
	}

	ValidateSingleChild();
}

void FUAFBlendByBoolNode::NetSerialize(FUAFNetArchive& NetAr)
{
	FUAFBlendStackNode::NetSerialize(NetAr);

	NetAr.SerializeDescriptor(Desc);

	FUAFMemoryArchive& Ar = NetAr;

	// The branch the child was built from. Without it a clone compares the bool against false and starts a
	// second transition to the branch it is already on. The child itself is carried by the tree walk.
	Ar << bCurrentValue;
}

void FUAFBlendByBoolNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
{
	FUAFBlendStackNode::NetCollectDescriptors(NetAr);

	if (Desc.IsInitialized())
	{
		NetAr.CollectDescriptor(*Desc);
	}
}

void FUAFBlendByBoolNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
{
	FUAFBlendStackNode::PostNetSerialize(Context);

	// Unlike the constructor this must not pick a branch: the tree walk already attached the child
	InitializeAs<FUAFBlendByBoolNode>(Context);
}

#if UAF_TRACE_ENABLED

FString FUAFBlendByBoolNode::GetDebugName() const
{
	static FString BlendByBoolName("Blend By Bool");
	return BlendByBoolName;
}

UStruct* FUAFBlendByBoolNode::GetDebugStruct() const
{
	return FUAFBlendByBoolNodeDesc::StaticStruct();
}

#endif


FUAFAnimNodePtr FUAFBlendByBoolNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	if (EvaluationFrequency == EBlendStackEvaluationFrequency::OnCreate || !BoolValue.HasBinding())
	{
		bool bValue = BoolValue.GetValue(Context.GetVariablesOwner());

		if (bValue)
		{
			if (TrueNode.IsValid())
			{
				return TrueNode.Get()->CreateInstance(Context);
			}
		}
		else
		{
			if (FalseNode.IsValid())
			{
				return FalseNode.Get()->CreateInstance(Context);
			}
		}

		// The selected branch has no node.
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}

	return MakeAnimNode<FUAFBlendByBoolNode>(Context, *this);
}
}
