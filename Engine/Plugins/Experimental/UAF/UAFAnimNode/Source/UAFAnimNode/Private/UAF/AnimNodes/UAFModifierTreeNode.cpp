// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFModifierTreeNode.h"

#include "AlphaBlend.h"
#include "Animation/AnimTypes.h"
#include "EngineLogs.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimOps/UAFPopPoseAnimOp.h"
#include "UObject/UObjectBaseUtility.h"

#if WITH_EDITORONLY_DATA
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFModifierTreeNode)

#define LOCTEXT_NAMESPACE "UAFModifierTreeNode"

namespace UE::UAF
{
	namespace Private
	{
		// Why a Modifier Tree node cannot play a resolved asset.
		enum class EUnusableTreeReason : uint8
		{
			// The Modifier Tree node can play the asset.
			None,
			NoTree,
			NotATree,
			NoModifierInput,
			InvalidTree,
			NotAModifierChain,
		};

		// Returns why a Modifier Tree node cannot play Asset, or None when it can play Asset.
		// For any other reason, the Modifier Tree node passes its input through at runtime, and Validate reports an error.
		// It reads only the input kind, so the Modifier Tree node can call it in every update.
		// The editor also checks the nodes of the tree, see GetChainReason.
		static EUnusableTreeReason GetUnusableTreeReason(const UObject* Asset, const UUAFAnimTree* Tree)
		{
			if (Asset == nullptr)
			{
				return EUnusableTreeReason::NoTree;
			}

			if (Tree == nullptr)
			{
				return EUnusableTreeReason::NotATree;
			}

			switch (GetAnimTreePlayer(Tree->InputKind))
			{
			case EUAFAnimTreePlayer::ModifierTreeNode:
				return EUnusableTreeReason::None;

			case EUAFAnimTreePlayer::AnimTreeNode:
				return EUnusableTreeReason::NoModifierInput;

			case EUAFAnimTreePlayer::None:
			default:
				return EUnusableTreeReason::InvalidTree;
			}
		}

		// Returns the text of Reason for the runtime log.
		static const TCHAR* GetUnusableTreeReasonText(EUnusableTreeReason Reason)
		{
			switch (Reason)
			{
			case EUnusableTreeReason::None:
				return TEXT("none");

			case EUnusableTreeReason::NoTree:
				return TEXT("no anim tree is set");

			case EUnusableTreeReason::NotATree:
				return TEXT("the asset is not an anim tree");

			case EUnusableTreeReason::NoModifierInput:
				return TEXT("the anim tree has no Modifier Input node");

			case EUnusableTreeReason::NotAModifierChain:
				return TEXT("the anim tree is not a chain of modifiers that ends at one Modifier Input node");

			case EUnusableTreeReason::InvalidTree:
			default:
				return TEXT("the anim tree has Modifier Input nodes but is not a chain of modifiers that ends at one of them");
			}
		}

#if WITH_EDITOR
		// Returns NotAModifierChain when the input kind is Modifier but the nodes are not a modifier chain.
		// Returns Reason in all other cases.
		// In the editor, the input kind and the nodes of a tree can disagree, for example in a tree that is not compiled after an edit.
		// Cooked builds trust the input kind, see UUAFAnimTree::InputKind.
		static EUnusableTreeReason GetChainReason(EUnusableTreeReason Reason, const UUAFAnimTree* Tree)
		{
			if (Reason == EUnusableTreeReason::None && !IsModifierChain(Tree->NodeDesc.Get()))
			{
				return EUnusableTreeReason::NotAModifierChain;
			}

			return Reason;
		}
#endif
	}

#if WITH_EDITOR
	bool IsModifierChain(const TInstancedStruct<FUAFAnimNodeDesc>& OutputDesc)
	{
		const TInstancedStruct<FUAFAnimNodeDesc>* Desc = &OutputDesc;
		while (const FUAFModifierAnimNodeDesc* ModifierDesc = Desc->GetPtr<FUAFModifierAnimNodeDesc>())
		{
			Desc = &ModifierDesc->Input;
		}

		// A Modifier Input node is not a modifier, so the walk ends there.
		// A nested Modifier Tree node is a modifier, and the walk continues into its Input.
		// That Input holds the Modifier Input node of this tree.
		return Desc->GetPtr<FUAFModifierInputNodeDesc>() != nullptr;
	}
#endif

	FUAFAnimNodePtr FUAFModifierTreeNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFModifierTreeNode>(Context, *this);
	}

	void* FUAFModifierTreeNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		// The modifier base wraps Input, so a search continues there.
		return FUAFOverlayModifierAnimNodeDesc::GetInterface(Id, VisitorStack);
	}

	UObject* FUAFModifierTreeNodeDesc::GetAsset() const
	{
		return AnimTree.GetConstantValue();
	}

	FName FUAFModifierTreeNodeDesc::GetAssetPropertyName() const
	{
		return GET_MEMBER_NAME_CHECKED(FUAFModifierTreeNodeDesc, AnimTree);
	}

#if WITH_EDITORONLY_DATA
	void FUAFModifierTreeNodeDesc::Validate(IUAFAnimNodeDescValidationSink& Sink) const
	{
		FUAFOverlayModifierAnimNodeDesc::Validate(Sink);

		if (AnimTree.HasBinding())
		{
			return;
		}

		const UObject* Asset = AnimTree.GetConstantValue();
		const UUAFAnimTree* Tree = ::Cast<UUAFAnimTree>(Asset);
		if (Tree != nullptr && Tree->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
		{
			// A compile does not load the tree, and a tree that is still loading holds the default input kind.
			// A compile can run during a load, and it clears the flag for a recompile of the graph.
			// No other compile follows on its own, so the warning must say why this compile checked nothing.
			Sink.AddWarning(FText::Format(
				LOCTEXT("ModifierTreeIsLoading", "@@ plays '{0}', which is still loading, so its input kind is not checked. Compile again after the load."),
				FText::FromString(GetNameSafe(Tree))));
			return;
		}

		Private::EUnusableTreeReason Reason = Private::GetUnusableTreeReason(Asset, Tree);
#if WITH_EDITOR
		Reason = Private::GetChainReason(Reason, Tree);
#endif

		switch (Reason)
		{
		case Private::EUnusableTreeReason::None:
			break;

		case Private::EUnusableTreeReason::NoTree:
			Sink.AddError(LOCTEXT("ModifierTreeNoTree", "@@ has no anim tree, so it passes its input through. Set an anim tree that has a Modifier Input node."));
			break;

		case Private::EUnusableTreeReason::NotATree:
			Sink.AddError(FText::Format(
				LOCTEXT("ModifierTreeNotATree", "@@ plays '{0}', which is not an anim tree, so it passes its input through."),
				FText::FromString(GetNameSafe(Asset))));
			break;

		case Private::EUnusableTreeReason::NoModifierInput:
			Sink.AddError(FText::Format(
				LOCTEXT("ModifierTreeStandalone", "@@ plays '{0}', which has no Modifier Input node, so it passes its input through. Use an Anim Tree node, or add a Modifier Input node to the tree."),
				FText::FromString(GetNameSafe(Asset))));
			break;

		case Private::EUnusableTreeReason::NotAModifierChain:
			Sink.AddError(FText::Format(
				LOCTEXT("ModifierTreeNotAChain", "@@ plays '{0}', which is not a chain of modifiers that ends at one Modifier Input node, so it passes its input through. Compile that anim tree again."),
				FText::FromString(GetNameSafe(Asset))));
			break;

		case Private::EUnusableTreeReason::InvalidTree:
		default:
			Sink.AddError(FText::Format(
				LOCTEXT("ModifierTreeInvalid", "@@ plays '{0}', which has Modifier Input nodes but is not a chain of modifiers that ends at one of them, so it passes its input through. Correct the Modifier Input nodes in that tree."),
				FText::FromString(GetNameSafe(Asset))));
			break;
		}
	}
#endif

	FUAFModifierTreeNode::FUAFModifierTreeNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierTreeNodeDesc& InDesc)
		: FUAFModifierAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFModifierTreeNode>(Context);

		OverlayWeight.Initialize(Context, InDesc);

		// The desc outlives this node and its tree.
		Scope.InputDesc = &InDesc.Input;

		// A private key keeps other hosts from reading or writing the input copy of this node.
		// This node owns its tree, so it outlives the Modifier Input node that caches the copy.
		Scope.InputCopyCachedPoseKey = FUAFCachedPoseKey::Private(this, 0, TEXT("ModifierTreeInput"));
		PushInputCopyAnimOp.SetCachedPoseKey(Scope.InputCopyCachedPoseKey);

		// The overlay weight is final, so the blend must not ease it again, see FUAFOverlayModifierAnimNode.
		BlendAnimOp.SetBlendOption(EAlphaBlendOption::Linear);

		if (OverlayWeight.IsWeightEvaluationOnly())
		{
			// The blend pops B first, and its alpha is the weight of B.
			// The stack holds the tree output, with the input copy on top, so the alpha is 1 - w.
			// The curve is on the input, and the input copy is input B.
			static constexpr int8 AlphaSourceInputIndex = 1;
			const FName AlphaAttributeName = OverlayWeight.GetAlphaAttributeName();

			BlendAnimOp.SetInterpolationCurve(AlphaAttributeName, AlphaSourceInputIndex, [](float Alpha) { return 1.0f - Alpha; });

			if (AlphaAttributeName.IsNone())
			{
				// FUAFOverlayModifierWeight::Initialize reported the missing curve name.
				// Output the input, as an inactive overlay does.
				BlendAnimOp.SetInterpolationAlpha(1.0f);
			}
		}

		OutputAnimOpsView = FUAFAnimOpArrayView::Make(OutputAnimOps);

		PushInputCopyAnimOp.SetDebugOwner(this);
		BlendAnimOp.SetDebugOwner(this);
		PopPoseAnimOp.SetDebugOwner(this);
		OutputAnimOpsView.SetDebugOwner(this);
		EntrySkipAnimOp.SetDebugOwner(this);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// This node reads GetNumAnimOps.
		// GetNumAnimOps is correct only for a node that is not in a cluster.
		// This node does not support anim node clusters.
		// The cluster traversal does not set CurrentActiveNode, so the scoped stack cannot track who pushed an entry.
		// The cluster traversal also has no weight stack, and it does not restore its previous cluster when it leaves a subtree.
		SetTopologyChangeRate(EUAFAnimNodeChangeRate::Always);
#endif

		// The child slot holds the tree, or the input when this node passes it through.
		// When the tree is known at construction, its Modifier Input node builds the input now.
		// Interface queries then reach the input at once.
		UpdateChildNode(Context);
	}

	void FUAFModifierTreeNode::UpdateChildNode(FUAFAnimGraphUpdateContext& Context)
	{
		UObject* NewAsset = Desc.AnimTree.GetValue(Context.GetVariablesOwner());

		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", NewAsset);

		// This function reads the input kind in every update.
		// So a recompile that changes the input kind takes effect without the compile counter.
		const UUAFAnimTree* NewTree = ::Cast<UUAFAnimTree>(NewAsset);
		const Private::EUnusableTreeReason UnusableReason = Private::GetUnusableTreeReason(NewAsset, NewTree);
		const bool bIsUsable = UnusableReason == Private::EUnusableTreeReason::None;

#if WITH_EDITOR
		// A recompile can change the nodes of the tree.
		// So a new compile counter makes this function check the new nodes, and rebuild the child when this node plays the tree before or after the recompile.
		const int32 NewTreeCompileCounter = NewTree != nullptr ? NewTree->GetCompileCounter() : 0;
		const bool bIsSameCompile = NewTreeCompileCounter == TreeCompileCounter;
#else
		constexpr bool bIsSameCompile = true;
#endif

		// Compare the weak pointer itself, not the result of Get().
		// Get() returns null for an asset marked as garbage, and the tree would then rebuild in every frame.
		if (GetChild().IsValid() && CurrentAsset == NewAsset && bIsUsable == bIsTreeUsable && bIsSameCompile)
		{
			return;
		}

		const bool bWasPlayingTree = bIsPlayingTree;

		CurrentAsset = NewAsset;
		bIsTreeUsable = bIsUsable;

		// The results of the checks below do not change until the asset or its compile changes.
		// So the checks run only here, and not in every update.
		Private::EUnusableTreeReason BuildReason = UnusableReason;
#if WITH_EDITOR
		TreeCompileCounter = NewTreeCompileCounter;
		BuildReason = Private::GetChainReason(BuildReason, NewTree);
#endif

		if (BuildReason == Private::EUnusableTreeReason::NoTree)
		{
			// A binding that resolves to null is a supported state, and Validate reports a constant with no tree.
			// A graph builds nodes often, for example on every transition, so a warning would repeat.
			UE_LOGFMT(LogAnimation, Verbose,
				"A Modifier Tree node has no anim tree. It passes its input through. Host Object: [{HostObject}]",
				GetNameSafe(Context.GetHostObject()));
		}
		else if (BuildReason != Private::EUnusableTreeReason::None)
		{
			UE_LOGFMT(LogAnimation, Warning,
				"A Modifier Tree node cannot play its anim tree: {Reason}. It passes its input through. Asset: [{Asset}] Host Object: [{HostObject}]",
				Private::GetUnusableTreeReasonText(BuildReason), GetPathNameSafe(NewAsset), GetNameSafe(Context.GetHostObject()));
		}

		// A tree can hold a Modifier Tree node that plays the same tree.
		// A build of the tree inside itself would recurse without end.
		// The Anim Tree node refuses that build, and CanUseAsset logs the reason.
		// This node checks first, so it passes its input through without a build.
		// The position of this node does not change, so the result is the same until the asset changes.
		bIsPlayingTree = BuildReason == Private::EUnusableTreeReason::None && Context.CanUseAsset(NewTree);

		if (GetChild().IsValid() && !bIsPlayingTree && !bWasPlayingTree)
		{
			// This node passes the same input through for any tree that it cannot play.
			// A new input instance would restart the input and fire its notifies again, with no change to the output.
			return;
		}

		// TreeInput belongs to the old child, and goes away with it.
		TreeInput = nullptr;

		FUAFAnimNodePtr NewChild;
		if (bIsPlayingTree)
		{
			// The Modifier Input node builds the input in its constructor, so it must read the scope during the build.
			// Read the outer state before this node pushes its own scope.
			Scope.Parent = Context.FindScoped<FUAFHostInputScope>();
			Scope.HostVariablesOwner = Context.GetVariablesOwner();
			Scope.ModifierInput = nullptr;

			{
				// An Anim Tree node plays a modifier tree only for a host, see FHostedModifierTreeKey.
				TUAFScopedTypeGuard ScopeGuard(Context, &Scope);
				NewChild = MakeAnimNode<FUAFAnimTreeNode>(Context, NewTree, FUAFAnimTreeNode::FHostedModifierTreeKey());
			}

			if (Scope.ModifierInput != nullptr)
			{
				// Interface queries reach the input from now on.
				// The Modifier Input node claims the scope again when it updates, so clear its claim from the build.
				TreeInput = Scope.ModifierInput->GetInput();
				Scope.ModifierInput = nullptr;
			}
			else
			{
				// A cooked build trusts the input kind, so a tree with a node type that failed to load still reaches this point.
				// The tree then builds no Modifier Input node, and PostUpdate cannot play the tree.
				UE_LOGFMT(LogAnimation, Warning,
					"A Modifier Tree node cannot play its anim tree: {Reason}. It passes its input through. Asset: [{Asset}] Host Object: [{HostObject}]",
					Private::GetUnusableTreeReasonText(Private::EUnusableTreeReason::NotAModifierChain), GetPathNameSafe(NewAsset),
					GetNameSafe(Context.GetHostObject()));

				bIsPlayingTree = false;
				NewChild = nullptr;
			}
		}

		if (!bIsPlayingTree)
		{
			const FUAFAnimNodeDesc* InputDesc = Desc.Input.GetPtr();
			NewChild = InputDesc != nullptr ? InputDesc->CreateInstance(Context) : FUAFAnimNodePtr();
		}

		// A modifier always holds a pose, so a missing child becomes the null pose node.
		if (!NewChild.IsValid())
		{
			NewChild = MakeAnimNode<FUAFNullPoseNode>(Context);
		}

		FUAFAnimNode::ReplaceChildren(MakeArrayView(&NewChild, 1));
	}

	void FUAFModifierTreeNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PreUpdate(Context);

		// Clear the records of the Modifier Input node before any return.
		// The tree swap below can release a node of an earlier frame, and the scope must not refer to that node.
		Scope.ModifierInput = nullptr;
		Scope.InputStartIndex = INDEX_NONE;
		Scope.ExitIndex = INDEX_NONE;
		Scope.ExitSkipAnimOp = nullptr;

		// Swap the child before the traversal reaches it.
		UpdateChildNode(Context);

		// The weight advances in every mode, so that a fade continues across a pass-through.
		const float NewWeight = OverlayWeight.Update(Context, Desc);
		const bool bIsCurveMode = OverlayWeight.IsWeightEvaluationOnly();

		if (!bIsCurveMode)
		{
			// Curve mode reports full weight here.
			// FUAFBlendTwoAnimOp traces the weight that it resolves instead.
			UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverlayWeight", NewWeight);
		}

		if (!bIsPlayingTree)
		{
			// Publish no scope.
			// A Modifier Input node inside the input of this node would claim the scope and build the same input again.
			OutputMode = EOutputMode::PassThrough;
			SetPreAnimOp(nullptr);
			SelectPostAnimOp();
			return;
		}

		if (bIsCurveMode)
		{
			// The weight is unknown until evaluation, so both poses must exist.
			OutputMode = EOutputMode::Blend;
		}
		else if (FAnimWeight::IsFullWeight(NewWeight))
		{
			OutputMode = EOutputMode::TreeOutput;
		}
		else if (FAnimWeight::IsRelevant(NewWeight))
		{
			OutputMode = EOutputMode::Blend;
		}
		else if (Desc.DisabledMode == EUAFOverlayDisabledMode::SkipAnimOp)
		{
			OutputMode = EOutputMode::SkipTree;
		}
		else
		{
			OutputMode = EOutputMode::DiscardTree;
		}

		// Read the outer state before this node pushes its own scope.
		Scope.Parent = Context.FindScoped<FUAFHostInputScope>();
		Scope.HostVariablesOwner = Context.GetVariablesOwner();
		Scope.HostWeight = Context.GetTotalWeight();
		Scope.bSkipsTree = OutputMode == EOutputMode::SkipTree;
		Scope.bNeedsInputCopy = OutputMode == EOutputMode::Blend || OutputMode == EOutputMode::DiscardTree;

		if (OutputMode == EOutputMode::Blend && !bIsCurveMode)
		{
			// The blend pops B first, and its alpha is the weight of B.
			// The stack holds the tree output, with the input copy on top, so the alpha is 1 - w.
			BlendAnimOp.SetInterpolationAlpha(1.0f - NewWeight);
		}

		SelectPostAnimOp();

		Context.PushScoped(&Scope);

		// The traversal pushes no edge weight for the only child, so the tree updates at this weight.
		// In Curve mode, w is unknown here, so the tree updates at the host weight.
		Context.PushAbsoluteWeight(bIsCurveMode ? Scope.HostWeight : Scope.HostWeight * NewWeight);
		bPushedScope = true;

		EntrySkipIndex = INDEX_NONE;

		if (OutputMode == EOutputMode::SkipTree)
		{
			// The tree still updates, but the evaluation jumps over its AnimOps, except those of the input.
			// The traversal appends the PreAnimOp of this node right after this call, at the current count.
			EntrySkipIndex = Context.GetNumAnimOps();
			SetPreAnimOp(&EntrySkipAnimOp);
		}
		else
		{
			SetPreAnimOp(nullptr);
		}
	}

	void FUAFModifierTreeNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Pop in the reverse order of the pushes.
		if (bPushedScope)
		{
			Context.PopWeight();
			Context.PopScoped(&Scope);
			bPushedScope = false;
		}

		if (bIsPlayingTree)
		{
			// This node plays only a modifier chain, see IsModifierChain, and only a tree that built its Modifier Input node.
			// The Modifier Input node of a modifier chain updates in every frame.
			checkf(Scope.ModifierInput != nullptr, TEXT("The Modifier Input of a modifier tree did not update. A modifier tree must be a chain of modifiers."));

			// The Modifier Input node updated this frame, so it is alive until the update context ends.
			// An interface cache records only nodes that are not modifiers, so it cannot see this change of the forward target.
			TreeInput = Scope.ModifierInput->GetInput();

			if (OutputMode == EOutputMode::SkipTree)
			{
				SetSkipCounts(Context);
			}
		}

		FUAFModifierAnimNode::PostUpdate(Context);
	}

	void FUAFModifierTreeNode::SetSkipCounts(FUAFAnimGraphUpdateContext& Context)
	{
		checkf(Scope.ExitSkipAnimOp != nullptr, TEXT("The Modifier Input of a skipping Modifier Tree node did not provide its exit skip."));

		// The traversal appends the PostAnimOp of this node right after this call, at the current count.
		// In SkipTree, this node has no PostAnimOp, so the AnimOp after this node lands at that index.
		// The exit jump must go to that index.
		const int32 PostAnimOpIndex = Context.GetNumAnimOps();

		// Jump from the PreAnimOp to the first AnimOp of the input.
		// Then jump from the exit skip at the end of the input to PostAnimOpIndex.
		EntrySkipAnimOp.SetNumAnimOpsToSkip(Scope.InputStartIndex - (EntrySkipIndex + 1));
		Scope.ExitSkipAnimOp->SetNumAnimOpsToSkip(PostAnimOpIndex - (Scope.ExitIndex + 1));
	}

	void FUAFModifierTreeNode::SelectPostAnimOp()
	{
		switch (OutputMode)
		{
		case EOutputMode::PassThrough:
		case EOutputMode::TreeOutput:
		case EOutputMode::SkipTree:
			// The output of the child is the output of this node.
			// In SkipTree, the evaluation jumps to the input, so the stack holds the input pose.
			FUAFAnimNode::SetPostAnimOp(nullptr);
			break;

		case EOutputMode::Blend:
			// The stack holds the tree output.
			// Push the input copy and blend towards the tree output.
			OutputAnimOps[0] = &PushInputCopyAnimOp;
			OutputAnimOps[1] = &BlendAnimOp;
			FUAFAnimNode::SetPostAnimOp(&OutputAnimOpsView);
			break;

		case EOutputMode::DiscardTree:
			// The stack holds the tree output.
			// Discard the tree output and push the input copy.
			OutputAnimOps[0] = &PopPoseAnimOp;
			OutputAnimOps[1] = &PushInputCopyAnimOp;
			FUAFAnimNode::SetPostAnimOp(&OutputAnimOpsView);
			break;

		default:
			checkNoEntry();
			break;
		}
	}

	void* FUAFModifierTreeNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == FUAFModifierTreeNode::InterfaceId || Id == FUAFModifierAnimNode::InterfaceId)
		{
			return this;
		}

		if (!bIsPlayingTree)
		{
			// This node wraps its input, as any modifier does.
			VisitorStack.Add(GetChild());
		}
		else if (TreeInput.IsValid())
		{
			// The tree output is a variation of the input, so a query goes to the input and not to the tree.
			VisitorStack.Add(TreeInput);
		}

		return nullptr;
	}

	void FUAFModifierTreeNode::BeginDestroy(FUAFAnimGraphUpdateContext& Context)
	{
		// TreeInput is not a child of this node.
		// A release in the destructor would trigger an ensure.
		TreeInput = nullptr;

		FUAFModifierAnimNode::BeginDestroy(Context);
	}

#if UAF_TRACE_ENABLED
	FString FUAFModifierTreeNode::GetDebugName() const
	{
		static const FString ModifierTreeName(TEXT("Modifier Tree"));
		return ModifierTreeName;
	}

	UStruct* FUAFModifierTreeNode::GetDebugStruct() const
	{
		return FUAFModifierTreeNodeDesc::StaticStruct();
	}
#endif
}

#undef LOCTEXT_NAMESPACE
