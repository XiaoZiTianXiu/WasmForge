// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFBlendOutModifierNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFBlendOutModifierNode);

namespace UE::UAF
{
	FUAFBlendOutModifierNode::FUAFBlendOutModifierNode(FUAFAnimGraphUpdateContext& Context)
		: FUAFModifierAnimNode(Context)
	{
		InitializeAs<FUAFBlendOutModifierNode>(Context);
	}

	void FUAFBlendOutModifierNode::SetWrappedNode(const FUAFAnimNodePtr& Node)
	{
		if (!Node)
		{
			// Our owner takes us out of the traversal when we wrap nothing, so we need no pose to stand in for
			// the missing one. An empty slot also keeps GetChild() honest about whether we hold a pose.
			ClearChild();
			return;
		}

		FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
		checkf(UpdateContext != nullptr, TEXT("Setting the wrapped pose requires a live update context."));

		SetChild(*UpdateContext, Node);
	}

	void FUAFBlendOutModifierNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Pushing when we aren't blending out would be a no-op, the flag is sticky
		bPushedIsBlendingOut = bIsBlendingOut;

		if (bPushedIsBlendingOut)
		{
			Context.PushIsBlendingOut(true);
		}
	}

	void FUAFBlendOutModifierNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFModifierAnimNode::NetSerialize(NetAr);

		FUAFMemoryArchive& Ar = NetAr;
		Ar << bIsBlendingOut;
	}

	void FUAFBlendOutModifierNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PostNetSerialize(Context);

		// The EForceInit constructor skips this, and clusters only run a node's PostUpdate, where the
		// pushed blend out flag is popped, when InitializeAs has recorded that it has one
		InitializeAs<FUAFBlendOutModifierNode>(Context);
	}

	void FUAFBlendOutModifierNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		if (bPushedIsBlendingOut)
		{
			Context.PopIsBlendingOut();
			bPushedIsBlendingOut = false;
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFBlendOutModifierNode::GetDebugName() const
	{
		static FString Name(TEXT("Blend Out Modifier"));
		return Name;
	}
#endif
}
