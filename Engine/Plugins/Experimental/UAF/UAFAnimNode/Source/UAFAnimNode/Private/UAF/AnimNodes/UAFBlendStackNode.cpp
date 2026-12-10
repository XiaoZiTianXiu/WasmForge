// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFBlendStackNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

namespace UE::UAF
{
FUAFBlendStackNode::FUAFBlendStackNode(FUAFAnimGraphUpdateContext& Context)
	: FUAFAnimNode(Context)
{
	InitializeAs<FUAFBlendStackNode>(Context);

	// Reserve a child entry
	AddChild(nullptr);
}

void FUAFBlendStackNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(AnimNode_BlendStack_PreUpdate, FColor::Red);

	PruneTransitions();

	ValidateSingleChild();
}

void FUAFBlendStackNode::PruneTransitions()
{
	if (bTransitionCompleted)
	{
		if (const FUAFAnimNodePtr& Child = GetChild())
		{
			if (IUAFTransitionNode* TransitionInstance = Cast<IUAFTransitionNode>(Child))
			{
				if (TransitionInstance->IsComplete())
				{
					// Our transition is complete, prune it
					FUAFAnimNodePtr Target = TransitionInstance->Prune();
					SetChildAt(0, Target);
				}
			}
		}

		bTransitionCompleted = false;
	}
}
	
void FUAFBlendStackNode::TransitionTo(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* TargetChild, const FUAFTransitionDesc* Transition)
{
	if (ensure(TargetChild))
	{
		if (const FUAFAnimNodePtr SourceChild = ReleaseChild())
		{
			// A caller can give no transition. Data saved before transitions became required can also hold
			// none. Use the default transition, so that all data blends in the same way.
			const FUAFTransitionDesc& TransitionDesc = Transition ? *Transition : GetDefaultTransitionDesc();
			SetChild(TransitionDesc.CreateInstance(Context, SourceChild, TargetChild));
		}
		else
		{
			SetChild(TargetChild);
		}
	}
}

#if UAF_TRACE_ENABLED
	
FString FUAFBlendStackNode::GetDebugName() const
{
	static FString BlendStackName("Blend Stack");
	return BlendStackName;
}

UStruct* FUAFBlendStackNode::GetDebugStruct() const
{
	return FUAFAnimNodeDesc::StaticStruct();
}

#endif

void FUAFBlendStackNode::ValidateSingleChild(FUAFAnimOp* ChildAnimOp)
{
	if (GetChild())
	{
		// We have a valid child, we'll pass-through or let the derived type modify its pose
		SetPostAnimOp(ChildAnimOp);
	}
	else if (GetPostAnimOp() != FUAFNullAnimOp::Get())
	{
		// We have no valid child, we'll output an empty AnimOp
		SetPostAnimOp(FUAFNullAnimOp::Get());
	}
}

void* FUAFBlendStackNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
{
	if (Id == IUAFTransitionContainerNode::InterfaceId)
	{
		return static_cast<IUAFTransitionContainerNode*>(this);
	}

	return FUAFAnimNode::GetInterface(Id, VisitorStack);
}

void FUAFBlendStackNode::NotifyTransitionComplete(const IUAFTransitionNode& TransitionNode)
{
	bTransitionCompleted = true;
}

void FUAFBlendStackNode::NetSerialize(FUAFNetArchive& NetAr)
{
	FUAFAnimNode::NetSerialize(NetAr);

	FUAFMemoryArchive& Ar = NetAr;

	// Consumed by the next update to prune the stack; dropping it keeps a finished source alive an update longer
	Ar << bTransitionCompleted;
}

void FUAFBlendStackNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
{
	FUAFAnimNode::PostNetSerialize(Context);

	// The snapshot holds the children of a blend stack, which reserves its single slot
	checkf(GetNumChildren() == 1, TEXT("A blend stack needs a single child slot, the snapshot holds %d"), GetNumChildren());

	// The EForceInit constructor skips this, and clusters only run a node's PreUpdate, which prunes the
	// stack and picks its output AnimOp, when InitializeAs has recorded that it has one
	InitializeAs<FUAFBlendStackNode>(Context);
}

}
