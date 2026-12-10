// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFModifierInputNode.h"

#include "EngineLogs.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UObject/UObjectBaseUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFModifierInputNode)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFModifierInputNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFModifierInputNode>(Context, *this);
	}

	FUAFModifierInputNode::FUAFModifierInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierInputNodeDesc& InDesc)
		: FUAFAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFModifierInputNode>(Context);

		// FUAFAnimNode is non-copyable, so the view can point at members of this node.
		InputCopyAnimOps[0] = &DuplicateAnimOp;
		InputCopyAnimOps[1] = &CacheAnimOp;
		InputCopyAnimOpsView = FUAFAnimOpArrayView::Make(InputCopyAnimOps);

		DuplicateAnimOp.SetDebugOwner(this);
		CacheAnimOp.SetDebugOwner(this);
		InputCopyAnimOpsView.SetDebugOwner(this);
		ExitSkipAnimOp.SetDebugOwner(this);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// This node reads GetNumAnimOps.
		// GetNumAnimOps is correct only for a node that is not in a cluster.
		// This node does not support anim node clusters.
		// The cluster traversal does not set CurrentActiveNode, so the scoped stack cannot track who pushed an entry.
		// The cluster traversal also has no weight stack, and it does not restore its previous cluster when it leaves a subtree.
		SetTopologyChangeRate(EUAFAnimNodeChangeRate::Always);
#endif

		FUAFHostInputScope* HostScope = Context.FindScoped<FUAFHostInputScope>();
		if (HostScope == nullptr || HostScope->IsBarrier())
		{
			// This node is a leaf and must produce an output.
			// PreUpdate warns about the missing host.
			SetPostAnimOp(FUAFNullAnimOp::Get());
			return;
		}

		// The host reads the input of this node after the build of its tree.
		ClaimHost(*HostScope);

		// The input reads the variables of the host, and constructors read the variables owner.
		// The context does not accept a null owner, so a host without a variables owner leaves the owner of the tree in place.
		if (HostScope->HostVariablesOwner != nullptr)
		{
			Context.PushVariablesOwner(HostScope->HostVariablesOwner);
		}

		{
			// A Modifier Input node inside the input must reach the next host out, as during the update of this node.
			TUAFScopedTypeGuard InputScopeGuard(Context, GetInputScope(*HostScope));

			const FUAFAnimNodeDesc* InputDesc = HostScope->InputDesc->GetPtr();
			FUAFAnimNodePtr Input = InputDesc != nullptr ? InputDesc->CreateInstance(Context) : FUAFAnimNodePtr();
			if (!Input.IsValid())
			{
				// The host has nothing connected to its input.
				Input = MakeAnimNode<FUAFNullPoseNode>(Context);
			}

			AddChild(Input);
		}

		if (HostScope->HostVariablesOwner != nullptr)
		{
			Context.PopVariablesOwner();
		}
	}

	void FUAFModifierInputNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PreUpdate(Context);

		if (!HasChildren())
		{
			UE_CLOGFMT(!bHasWarnedMissingHost, LogAnimation, Warning,
				"A Modifier Input found no Modifier Tree node that plays its anim tree. It outputs the empty pose. Play its anim tree through a Modifier Tree node. Host Object: [{HostObject}]",
				GetNameSafe(Context.GetHostObject()));
			bHasWarnedMissingHost = true;
			return;
		}

		// The host pushes its scope during its update whenever it plays the tree of this node.
		FUAFHostInputScope* HostScope = Context.FindScoped<FUAFHostInputScope>();
		checkf(HostScope != nullptr && !HostScope->IsBarrier(), TEXT("A Modifier Input updates without the host that it built its input for."));

		ClaimHost(*HostScope);

		// The input reads the variables of the host.
		// The context does not accept a null owner, so a host that updates without a variables owner leaves the owner of the tree in place.
		if (HostScope->HostVariablesOwner != nullptr)
		{
			Context.PushVariablesOwner(HostScope->HostVariablesOwner);
			bPushedVariablesOwner = true;
		}

		// Expose the scope that the host found, not the scope of the host.
		// A lookup from inside the input then finds the next host out, and never the host that published the input.
		PushedScope = GetInputScope(*HostScope);
		Context.PushScoped(PushedScope);

		// The input reaches the host output through the host blend with the weight 1 - w, and through the tree with the weight w.
		// No modifier of the chain changes the weight, so the share of the input is the host weight.
		// In Curve mode, w is unknown here, but the share of the input is still the host weight.
		Context.PushAbsoluteWeight(HostScope->HostWeight);

		if (HostScope->bSkipsTree)
		{
			// The host jumps over the AnimOps of its tree, but its output is the pose of the input.
			// This node has no PreAnimOp, so the first AnimOp of the input lands at the current count.
			HostScope->InputStartIndex = Context.GetNumAnimOps();
			HostScope->ExitSkipAnimOp = &ExitSkipAnimOp;
			SkippingHostScope = HostScope;

			SetPostAnimOp(&ExitSkipAnimOp);
		}
		else if (HostScope->bNeedsInputCopy)
		{
			if (InputCopyCachedPoseKey != HostScope->InputCopyCachedPoseKey)
			{
				// SetCachedPoseKey resets the invalid key warning of CacheAnimOp, so set the key only when it changes.
				InputCopyCachedPoseKey = HostScope->InputCopyCachedPoseKey;
				CacheAnimOp.SetCachedPoseKey(InputCopyCachedPoseKey);
			}

			SetPostAnimOp(&InputCopyAnimOpsView);
		}
		else
		{
			// This node passes the pose of its input through.
			SetPostAnimOp(nullptr);
		}
	}

	void FUAFModifierInputNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		if (SkippingHostScope != nullptr)
		{
			// The traversal appends the PostAnimOp of this node, the exit skip, right after this call.
			SkippingHostScope->ExitIndex = Context.GetNumAnimOps();
			SkippingHostScope = nullptr;
		}

		// Pop in the reverse order of the pushes.
		if (PushedScope != nullptr)
		{
			Context.PopWeight();
			Context.PopScoped(PushedScope);
			PushedScope = nullptr;
		}

		if (bPushedVariablesOwner)
		{
			Context.PopVariablesOwner();
			bPushedVariablesOwner = false;
		}

		FUAFAnimNode::PostUpdate(Context);
	}

	void FUAFModifierInputNode::ClaimHost(FUAFHostInputScope& HostScope)
	{
		// A modifier tree is a chain of modifiers that ends at one Modifier Input node, see UUAFAnimTree::InputKind and IsModifierChain.
		// So no other Modifier Input node reads this host.
		// This node can claim the host twice in one frame.
		// A nested host can swap its tree during the update of the host and build this node, and then this node updates.
		checkf(HostScope.ModifierInput == nullptr || HostScope.ModifierInput == this, TEXT("A Modifier Tree node plays a tree with more than one Modifier Input. A modifier tree must be a chain of modifiers."));
		HostScope.ModifierInput = this;
	}

	FUAFHostInputScope* FUAFModifierInputNode::GetInputScope(const FUAFHostInputScope& HostScope)
	{
		return HostScope.Parent != nullptr ? HostScope.Parent : &BarrierScope;
	}

	void* FUAFModifierInputNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == FUAFModifierInputNode::InterfaceId)
		{
			return this;
		}

		return FUAFAnimNode::GetInterface(Id, VisitorStack);
	}

#if UAF_TRACE_ENABLED
	FString FUAFModifierInputNode::GetDebugName() const
	{
		static const FString ModifierInputName(TEXT("Modifier Input"));
		return ModifierInputName;
	}

	UStruct* FUAFModifierInputNode::GetDebugStruct() const
	{
		return FUAFModifierInputNodeDesc::StaticStruct();
	}
#endif
}
