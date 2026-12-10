// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"

namespace UE::UAF
{
	FUAFModifierAnimNode::FUAFModifierAnimNode(FUAFAnimGraphUpdateContext& Context)
		: FUAFAnimNode(Context)
	{
		// We reserve a child pointer to simplify the API into get/set
		// InitializeModifier fills the slot, with the null pose node when nothing describes a child
		AddChild(nullptr);
		SetIsModifier(true);
	}

	void FUAFModifierAnimNode::InitializeModifier(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& ModifierData, const FUAFAnimNodePtr& Child)
	{
		InitializeModifier(Context, ModifierData.Input, Child);
	}

	void FUAFModifierAnimNode::InitializeModifier(FUAFAnimGraphUpdateContext& Context, const TInstancedStruct<FUAFAnimNodeDesc>& ChildDesc, const FUAFAnimNodePtr& Child)
	{
		if (Child)
		{
			// Only one of the two can describe the child. The child the caller built wins, because it can
			// already hold state the desc cannot describe.
			ensureMsgf(!ChildDesc.IsValid(), TEXT("A modifier received a child and a desc Input. The child wins and the desc Input is ignored."));

			SetChild(Context, Child);
			return;
		}

		if (const FUAFAnimNodeDesc* ChildData = ChildDesc.GetPtr())
		{
			SetChild(Context, ChildData->CreateInstance(Context));
			return;
		}

		// We don't have a child, set an empty one
		SetChild(Context, nullptr);
	}

	void* FUAFModifierAnimNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == FUAFModifierAnimNode::InterfaceId)
		{
			return this;
		}

		VisitorStack.Add(GetChild());

		return nullptr;
	}

	void FUAFModifierAnimNode::InitializeModifier(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child)
	{
		// Always set our child, including when it is null. A null value releases the current child for a new parent.
		SetChild(Context, Child);
	}

	void FUAFModifierAnimNode::SetChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& NewChild)
	{
#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("SetChild(..) cannot be used after the node's PreUpdate has been called this frame."));
#endif

		if (NewChild)
		{
			SetChildAt(0, NewChild);
			return;
		}

		// A modifier AnimOp consumes the child pose. With nothing connected, the null pose node produces
		// the empty pose that AnimOp reads, so no modifier has to test for a missing child.
		SetChildAt(0, MakeAnimNode<FUAFNullPoseNode>(Context));
	}

	void FUAFModifierAnimNode::ClearChild()
	{
#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("ClearChild(..) cannot be used after the node's PreUpdate has been called this frame."));
#endif

		SetChildAt(0, nullptr);
	}
}
