// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFHostInputScope.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"
#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"

#include "UAFModifierInputNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFModifierInputNodeDesc
	 *
	 * Outputs the input pose of the host that plays its anim tree.
	 * The host is the Modifier Tree node that plays the tree, and this node is a leaf of the tree.
	 * A modifier tree is a chain of modifiers that ends at one Modifier Input node, see IsModifierChain.
	 * A modifier tree modifies the pose of its host.
	 *
	 * Hidden from the editor, because only a tree that a host plays can read a host input.
	 */
	USTRUCT(DisplayName = "Modifier Input", meta = (Hidden))
	struct FUAFModifierInputNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	/**
	 * FUAFModifierInputNode
	 *
	 * Builds the host input as its only child.
	 * The constructor builds the input desc that the nearest FUAFHostInputScope publishes.
	 * The host pushes its scope around the build of its tree, so the input exists as soon as the tree exists.
	 * This node keeps the same input instance for its whole life.
	 *
	 * The input builds and updates with the variables owner of the host, when the host has one.
	 * The input updates with the weight of the host.
	 * Every other state of the context (play rate, the blending out flag, other scoped data) comes from the tree around this node.
	 *
	 * A modifier tree is a chain of modifiers that ends at its only Modifier Input node (see IsModifierChain).
	 * The host blends against the input of that Modifier Input node and forwards interface queries to that input.
	 *
	 * The host can jump over the AnimOps of its tree (SkipAnimOp at zero weight).
	 * This node then records the index of the first AnimOp of its input.
	 * Its PostAnimOp is then a FUAFSkipAnimOp that jumps to the AnimOp after the host.
	 * The host sets both jump counts in its PostUpdate, so only the input runs.
	 *
	 * When this node finds no host or a barrier at construction, it has no input.
	 * It then outputs the empty pose and warns once.
	 * Its position in the graph does not change, so it never finds a host later.
	 */
	class FUAFModifierInputNode : public FUAFAnimNode
	{
	public:
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FUAFModifierInputNode"));

		UE_API FUAFModifierInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierInputNodeDesc& InDesc);

		/**
		 * Returns the input that this node built.
		 * Returns nullptr when this node found no host at construction.
		 */
		[[nodiscard]] FUAFAnimNode* GetInput() const;

		// FUAFAnimNode impl
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

	private:
		// Records this node as the only Modifier Input node that reads the host.
		void ClaimHost(FUAFHostInputScope& HostScope);

		// Returns the scope to expose to the input.
		// This is the scope that the host found, or BarrierScope when the host found none.
		FUAFHostInputScope* GetInputScope(const FUAFHostInputScope& HostScope);

		// Shared data.
		// It outlives every node instance built from it.
		const FUAFModifierInputNodeDesc& Desc;

		// This node pushes it around the input when the host found no scope above it.
		// A Modifier Input node inside the input then cannot reach the host that published the input.
		FUAFHostInputScope BarrierScope;

		// The scope that this node pushes in PreUpdate and pops in PostUpdate.
		// This node pushes the host weight with it.
		FUAFHostInputScope* PushedScope = nullptr;

		// Copies the input pose and caches the copy for the host.
		// The order is duplicate, then cache.
		FUAFDuplicatePoseAnimOp DuplicateAnimOp;
		FUAFPopAndCachePoseAnimOp CacheAnimOp;
		FUAFAnimOp* InputCopyAnimOps[2] = {};
		FUAFAnimOpArrayView InputCopyAnimOpsView;

		// The cached pose key of CacheAnimOp.
		FUAFCachedPoseKey InputCopyCachedPoseKey;

		// The PostAnimOp of this node while the host skips its tree.
		// It jumps from the end of the input to the AnimOp after the host.
		// The host sets its count.
		FUAFSkipAnimOp ExitSkipAnimOp;

		// The scope of the host while the host skips its tree, set only during the update of this node.
		// PostUpdate records the index of the PostAnimOp of this node in it.
		FUAFHostInputScope* SkippingHostScope = nullptr;

		bool bPushedVariablesOwner = false;

		// Set after the warning about a missing host.
		bool bHasWarnedMissingHost = false;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAnimNode* FUAFModifierInputNode::GetInput() const
	{
		return HasChildren() ? GetChildAt(0).GetReference() : nullptr;
	}
}

#undef UE_API
