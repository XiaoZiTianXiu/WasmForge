// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/UAFHostInputScope.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFPopPoseAnimOp.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"

#include "UAFModifierTreeNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFModifierTreeNodeDesc
	 *
	 * Plays a modifier tree over its input.
	 * The Modifier Input node of the tree outputs the input of this node.
	 * The overlay settings fade the tree output in and out over that input.
	 *
	 * This node cannot play a tree that is not a modifier tree, and then passes its input through.
	 */
	USTRUCT(DisplayName = "Modifier Tree")
	struct FUAFModifierTreeNodeDesc : public FUAFOverlayModifierAnimNodeDesc
#if CPP
		, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()

		/** The modifier tree to play over the input. */
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, RequiredAssetDataTags = "InputKind=Modifier"))
		FBindableObject AnimTree = FBindableObject(UUAFAnimTree::StaticClass());

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IUAFAnimNodeDescHasAsset impl
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		/**
		 * Rejects a constant anim tree that is missing or is not a modifier tree.
		 * A bound tree is known only at runtime.
		 * At runtime, the node passes its input through when it cannot play the tree.
		 */
		UE_API virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override;
#endif
	};

#if WITH_EDITOR
	/**
	 * Returns whether the output desc of an anim tree is a modifier chain.
	 * A modifier chain is a list of modifier descs, each one the Input of the one before.
	 * The chain ends at a Modifier Input node, which reads the "Input" of its host.
	 * A Modifier Tree node plays only a modifier chain.
	 *
	 * A modifier wraps its input, so the Modifier Input node updates in every frame.
	 * The AnimOps of its input also run when the tree runs.
	 * The Modifier Tree node and the Modifier Input node rely on both facts.
	 *
	 * Cooked builds do not check the nodes, and trust UUAFAnimTree::InputKind.
	 * So the anim tree compile must set the Modifier input kind only for a modifier chain.
	 * In the editor, a tree can be stale.
	 * So the Modifier Tree node checks the tree again when it builds the tree, and after each recompile of the tree.
	 */
	[[nodiscard]] UE_API bool IsModifierChain(const TInstancedStruct<FUAFAnimNodeDesc>& OutputDesc);
#endif

	/**
	 * FUAFModifierTreeNode
	 *
	 * Plays a modifier tree as its only child.
	 * This node publishes its input desc to the Modifier Input node of the tree through a FUAFHostInputScope.
	 * This node pushes the scope around the build of the tree, so the Modifier Input node builds the input in its constructor.
	 * See FUAFModifierInputNode.
	 *
	 * A modifier tree is a chain of modifiers that ends at its only Modifier Input node (see IsModifierChain).
	 * So the input updates in every frame in which this node plays the tree.
	 *
	 * While this node plays the tree, the tree updates in every frame at the total weight of this node times the overlay weight w.
	 * In Curve mode, w is unknown during the update, so the tree updates at the total weight of this node.
	 * The overlay settings select the output:
	 *
	 *     w = 1           the tree output
	 *     0 < w < 1       a blend from a copy of the input towards the tree output. Curve mode blends too
	 *     w = 0, Skip     the pose of the input. The evaluation jumps over the rest of the tree
	 *     w = 0, Discard  the pose of the input. The tree output is evaluated and discarded
	 *
	 * In some cases, this node holds its input as its child and passes it through:
	 *     - The node has no anim tree.
	 *     - The asset is not an anim tree.
	 *     - The tree is not a modifier tree.
	 *     - The tree is already in use above this node.
	 * This node then publishes no scope.
	 * It keeps the same input instance when the asset changes to another asset that it cannot play.
	 *
	 * For SkipAnimOp, the PreAnimOp of this node is a FUAFSkipAnimOp that jumps to the first AnimOp of the input.
	 * The PostAnimOp of the Modifier Input node is a FUAFSkipAnimOp that jumps to the AnimOp after this node.
	 * PostUpdate sets both counts from the AnimOp indices that this node and the Modifier Input node record.
	 *
	 * Interface queries forward to the input that the Modifier Input node built.
	 * This node does not support interface caching.
	 * A cache records only nodes that are not modifiers, so it cannot see a change of the forward target of this node.
	 */
	class FUAFModifierTreeNode : public FUAFModifierAnimNode
	{
	public:
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FUAFModifierTreeNode"));

		UE_API FUAFModifierTreeNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierTreeNodeDesc& InDesc);

		/** Returns true when this node plays its tree, and false when it passes its input through. */
		[[nodiscard]] bool IsPlayingTree() const;

		/**
		 * Returns the overlay weight of the last update.
		 * Returns an unset value in Curve mode.
		 */
		[[nodiscard]] TOptional<float> GetOverlayWeight() const;

		/**
		 * Returns the input that the Modifier Input node of the tree built.
		 * Returns nullptr while this node passes its input through.
		 */
		[[nodiscard]] FUAFAnimNode* GetTreeInput() const;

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
		UE_API virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override;

	private:
		// What this node outputs during the current update
		enum class EOutputMode : uint8
		{
			// This node cannot play the tree, and the input passes through.
			PassThrough,

			// The tree output, at full weight.
			TreeOutput,

			// A blend of the input copy and the tree output.
			Blend,

			// The pose of the input.
			// The evaluation jumps over the rest of the tree.
			SkipTree,

			// The pose of the input.
			// The tree output is discarded.
			DiscardTree,
		};

		// Resolves the anim tree.
		// Replaces the child when the asset, its usability or its compile counter changes.
		// Keeps the child when this node passes its input through before and after the change.
		void UpdateChildNode(FUAFAnimGraphUpdateContext& Context);

		// Selects the PostAnimOp for the output mode.
		void SelectPostAnimOp();

		// Sets the jump counts of SkipTree.
		// Call it after the tree and the Modifier Input node append their AnimOps.
		void SetSkipCounts(FUAFAnimGraphUpdateContext& Context);

		// Shared data.
		// It outlives every node instance built from it.
		const FUAFModifierTreeNodeDesc& Desc;

		// Produces the overlay weight w.
		FUAFOverlayModifierWeight OverlayWeight;

		// The asset that the last UpdateChildNode call resolved.
		// This node only compares it, so it does not keep the asset alive.
		TWeakObjectPtr<UObject> CurrentAsset;

		// This node pushes it around the build of its tree, and during its update when it plays the tree.
		FUAFHostInputScope Scope;

		// The input that the Modifier Input node of the tree built, for interface queries.
		FUAFAnimNodePtr TreeInput;

		// The PostAnimOp of this node.
		// The entries change with the output mode, and the view stays the same.
		FUAFPushCachedPoseAnimOp PushInputCopyAnimOp;
		FUAFBlendTwoAnimOp BlendAnimOp;
		FUAFPopPoseAnimOp PopPoseAnimOp;
		FUAFAnimOp* OutputAnimOps[2] = {};
		FUAFAnimOpArrayView OutputAnimOpsView;

		// The PreAnimOp of this node in SkipTree.
		// It jumps over the tree to the first AnimOp of the input.
		FUAFSkipAnimOp EntrySkipAnimOp;

		// The index of EntrySkipAnimOp in the AnimOp list of the current update.
		int32 EntrySkipIndex = INDEX_NONE;

		EOutputMode OutputMode = EOutputMode::PassThrough;

#if WITH_EDITOR
		// The compile counter of CurrentAsset at the last check.
		// A new counter makes UpdateChildNode check the tree again.
		int32 TreeCompileCounter = 0;
#endif

		// True when the input kind of CurrentAsset was Modifier at the last check.
		// This node can still pass its input through.
		// It does so when the tree is not a modifier chain, is in use above this node, or builds no Modifier Input node.
		bool bIsTreeUsable = false;

		bool bIsPlayingTree = false;

		// True while the scope and the tree weight of this node are pushed.
		bool bPushedScope = false;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline bool FUAFModifierTreeNode::IsPlayingTree() const
	{
		return bIsPlayingTree;
	}

	inline TOptional<float> FUAFModifierTreeNode::GetOverlayWeight() const
	{
		if (OverlayWeight.IsWeightEvaluationOnly())
		{
			return TOptional<float>();
		}

		return OverlayWeight.GetWeight();
	}

	inline FUAFAnimNode* FUAFModifierTreeNode::GetTreeInput() const
	{
		return TreeInput.GetReference();
	}
}

#undef UE_API
