// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"
#include "UAF/AnimOpCore/UAFCachedPoseKey.h"

struct FUAFAssetInstance;
template<typename BaseStructT> struct TInstancedStruct;

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;
	struct FUAFSkipAnimOp;
	class FUAFModifierInputNode;
	class FUAFModifierTreeNode;

	/**
	 * FUAFHostInputScope
	 *
	 * Links a host to the Modifier Input node of its tree.
	 *
	 * The host is a Modifier Tree node, and it pushes this scope around the build of its tree.
	 * The Modifier Input node then builds the host input in its constructor.
	 * The host also pushes the scope in its PreUpdate and pops it in its PostUpdate.
	 * A Modifier Input node finds the scope with FindScoped.
	 * It pushes Parent around its input when it builds the input and when it updates the input.
	 * A lookup from inside the input thus finds the next host out, and never the host that published the input.
	 *
	 * A scope with no input desc is a barrier.
	 * A Modifier Input node pushes a barrier around its input when its host found no scope above it.
	 * A Modifier Input node in that input then cannot reach the host that published the input.
	 *
	 * An Anim Tree node needs no barrier.
	 * It plays a tree with a Modifier Input node only for a host (see GetAnimTreePlayer and FUAFAnimTreeNode::FHostedModifierTreeKey).
	 *
	 * A modifier tree is a chain of modifiers that ends at one Modifier Input node (see IsModifierChain).
	 * So that Modifier Input node updates once in each frame in which the host plays the tree.
	 * It records what the host needs in this scope.
	 *
	 * FUAFHostInputScope is not a USTRUCT.
	 * Parent, InputDesc and HostVariablesOwner point at an ancestor of the reader node, or at a member of that ancestor.
	 * ModifierInput and ExitSkipAnimOp point at the Modifier Input node.
	 * That node updated in the current frame, or the host built it in the current update.
	 * Nodes are destroyed only when the update context ends, so each target outlives the update that reads it.
	 *
	 * Only the Modifier Tree node and the Modifier Input node write the fields.
	 * The host relies on the records of the Modifier Input node.
	 * A default scope has no input desc, so it is a barrier.
	 */
	struct FUAFHostInputScope
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FUAFHostInputScope"));

		/**
		 * Returns true when this scope is a barrier.
		 * A barrier publishes no input.
		 */
		[[nodiscard]] bool IsBarrier() const;

	private:
		// The desc of the host input, a member of the host desc.
		// The host desc outlives the host and its tree.
		// Null for a barrier.
		const TInstancedStruct<FUAFAnimNodeDesc>* InputDesc = nullptr;

		// The scope the host found before it pushed this one, or null when there was none.
		FUAFHostInputScope* Parent = nullptr;

		// The variables owner of the host. Null when the host updates without one.
		FUAFAssetInstance* HostVariablesOwner = nullptr;

		// The total weight of the host when it updated.
		// The Modifier Input node pushes it as the weight of its input.
		float HostWeight = 1.0f;

		// Whether the host jumps over the AnimOps of its tree, except the AnimOps of the input.
		// The Modifier Input node then records where its input starts, and uses ExitSkipAnimOp as its PostAnimOp.
		bool bSkipsTree = false;

		// Whether the host outputs a copy of its input this frame, in a blend or in place of the tree output.
		// The Modifier Input node then caches that copy under InputCopyCachedPoseKey.
		bool bNeedsInputCopy = false;

		// The cached pose key of the input copy.
		// It is private to the host instance.
		FUAFCachedPoseKey InputCopyCachedPoseKey;

		// The Modifier Input node of the tree.
		// The Modifier Input node sets it when it is built and when it updates.
		// The host clears it after the build and in its PreUpdate, so it never refers to a node of an earlier frame.
		FUAFModifierInputNode* ModifierInput = nullptr;

		// The Modifier Input node sets these when bSkipsTree is true.
		// They hold the index of the first AnimOp of its input, the index of its PostAnimOp, and that PostAnimOp.
		// The host computes both jumps from them in its PostUpdate.
		int32 InputStartIndex = INDEX_NONE;
		int32 ExitIndex = INDEX_NONE;
		FUAFSkipAnimOp* ExitSkipAnimOp = nullptr;

		friend class FUAFModifierTreeNode;
		friend class FUAFModifierInputNode;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline bool FUAFHostInputScope::IsBarrier() const
	{
		return InputDesc == nullptr;
	}
}
