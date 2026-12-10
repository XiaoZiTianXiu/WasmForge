// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "EngineLogs.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#if WITH_EDITORONLY_DATA
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#endif

#define LOCTEXT_NAMESPACE "UAFAnimTreeNode"

namespace UE::UAF
{

FUAFAnimNodePtr FUAFAnimTreeNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFAnimTreeNode>(Context, AnimTree, &Parameters);
}

void* FUAFAnimTreeNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
	{
		return static_cast<IUAFAnimNodeDescHasAsset*>(this);
	}

	if (Id == IAnimNodeDescHasParameterBindings::InterfaceId)
	{
		return static_cast<IAnimNodeDescHasParameterBindings*>(this);
	}

	return nullptr;
}

#if WITH_EDITOR
bool FUAFAnimTreeNodeDesc::RefreshParameterBindings(TArray<FName>* OutDroppedBindings)
{
	return Parameters.Refresh(AnimTree, OutDroppedBindings);
}
#endif

UObject* FUAFAnimTreeNodeDesc::GetAsset() const
{
	return AnimTree;
}

FName FUAFAnimTreeNodeDesc::GetAssetPropertyName() const
{
	return GET_MEMBER_NAME_CHECKED(FUAFAnimTreeNodeDesc, AnimTree);
}

#if WITH_EDITORONLY_DATA
void FUAFAnimTreeNodeDesc::Validate(IUAFAnimNodeDescValidationSink& Sink) const
{
	if (AnimTree == nullptr)
	{
		return;
	}

	if (AnimTree->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
	{
		// A compile does not load the tree, and a tree that is still loading holds the default input kind.
		// A compile can run during a load, and it clears the flag for a recompile of the graph.
		// No other compile follows on its own, so the warning must say why this compile checked nothing.
		Sink.AddWarning(FText::Format(
			LOCTEXT("AnimTreeIsLoading", "@@ plays '{0}', which is still loading, so its input kind is not checked. Compile again after the load."),
			FText::FromString(GetNameSafe(AnimTree))));
		return;
	}

	// For any other player, the Anim Tree node does not play the tree and outputs the empty pose.
	switch (GetAnimTreePlayer(AnimTree->InputKind))
	{
	case EUAFAnimTreePlayer::AnimTreeNode:
		break;

	case EUAFAnimTreePlayer::ModifierTreeNode:
		Sink.AddError(FText::Format(
			LOCTEXT("AnimTreeIsAModifier", "@@ plays '{0}', which modifies an input pose (it has a Modifier Input node). Use a Modifier Tree node."),
			FText::FromString(GetNameSafe(AnimTree))));
		break;

	case EUAFAnimTreePlayer::None:
	default:
		Sink.AddError(FText::Format(
			LOCTEXT("AnimTreeIsInvalid", "@@ plays '{0}', which has Modifier Input nodes but is not a chain of modifiers that ends at one of them. Correct the Modifier Input nodes of that anim tree."),
			FText::FromString(GetNameSafe(AnimTree))));
		break;
	}
}
#endif

FUAFAnimTreeNode::FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, const FUAFAssetParameterBindings* InParameterBindings)
	: FUAFAnimTreeNode(Context, InAsset, false, InParameterBindings)
{
}

FUAFAnimTreeNode::FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, FHostedModifierTreeKey)
	: FUAFAnimTreeNode(Context, InAsset, true, nullptr)
{
}

FUAFAnimTreeNode::FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, bool bInIsHostedModifierTree, const FUAFAssetParameterBindings* InParameterBindings)
	: FUAFAnimNode(Context)
	, Asset(InAsset)
	, AssetInstance(InAsset, Context.GetVariablesOwner())
	, ParameterBindings(InParameterBindings)
	, bIsHostedModifierTree(bInIsHostedModifierTree)
{
	InitializeAs<FUAFAnimTreeNode>(Context);

	BuildChild(Context);

#if WITH_EDITOR
	if (Asset)
	{
		CompileCounter = InAsset->GetCompileCounter();
	}
#endif
}

void FUAFAnimTreeNode::BuildChild(FUAFAnimGraphUpdateContext& Context)
{
	// Parameters resolve against the enclosing variables owner, and are in place before the subtree is built.
	if (ParameterBindings != nullptr)
	{
		ParameterBindingsInstance.Initialize(*ParameterBindings, AssetInstance, Context.GetVariablesOwner());
	}

	// A tree with a Modifier Input node needs a Modifier Tree node to give it a pose.
	// When no Modifier Tree node plays this node, this node does not build such a tree.
	// Its Modifier Input node then cannot read the input of a host further out.
	const EUAFAnimTreePlayer TreePlayer = Asset ? GetAnimTreePlayer(Asset->InputKind) : EUAFAnimTreePlayer::AnimTreeNode;
	const bool bCanPlayTree = bIsHostedModifierTree || TreePlayer == EUAFAnimTreePlayer::AnimTreeNode;
	if (!bCanPlayTree)
	{
		UE_LOGFMT(LogAnimation, Warning,
			"An Anim Tree node cannot play its anim tree: {Reason}. It outputs the empty pose. Asset: [{Asset}] Host Object: [{HostObject}]",
			TreePlayer == EUAFAnimTreePlayer::ModifierTreeNode
				? TEXT("the anim tree modifies an input pose, play it through a Modifier Tree node")
				: TEXT("the anim tree has Modifier Input nodes but is not a chain of modifiers that ends at one of them"),
			GetPathNameSafe(Asset), GetNameSafe(Context.GetHostObject()));
	}

	// The asset can reference itself, and a build of the asset inside itself would recurse without end.
	if (bCanPlayTree && Asset && Asset->NodeDesc.IsValid() && Context.CanUseAsset(Asset))
	{
		// Build the subtree inside the variable scope of AssetInstance.
		Context.PushVariablesOwner(&AssetInstance);
		AddChild(Asset->NodeDesc.Get()->CreateInstance(Context));
		Context.PopVariablesOwner();
	}
	else
	{
		AddChild(MakeAnimNode<FUAFNullPoseNode>(Context));
	}
}

void FUAFAnimTreeNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
{
	FUAFAnimTreeNode* That = static_cast<FUAFAnimTreeNode*>(This);
	Collector.AddReferencedObject(That->Asset);
	Collector.AddPropertyReferencesWithStructARO(FUAFAssetInstance::StaticStruct(), &That->AssetInstance);
}

void FUAFAnimTreeNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
#if WITH_EDITOR
	if (Asset && CompileCounter != Asset->GetCompileCounter())
	{
		CompileCounter = Asset->GetCompileCounter();
		// Anim Tree has been recompiled 
		ResetChildren();

		// The recompiled asset's variable bags have a new layout, so the instance is rebuilt too
		AssetInstance.InitializeFromAsset(Asset, Context.GetVariablesOwner());

		// A recompile can change the input kind, and this node can then be unable to play the recompiled tree.
		BuildChild(Context);
	}
	else
#endif // WITH_EDITOR
	{
		// Bound parameters track their sources every update, and constants were applied once on creation.
		ParameterBindingsInstance.Update(AssetInstance, Context.GetVariablesOwner());
	}
	
	// Trace the asset on the node so asset-based nodes consistently surface their "Asset" row in the rewind
	// debugger, and list it in the asset info track.
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(Asset)));
	UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), Asset, Context.GetTotalWeight(), "Asset");

	Context.PushVariablesOwner(&AssetInstance);
	
	TRACE_UAF_VARIABLES(&AssetInstance, Context.GetHostObject());
}

void FUAFAnimTreeNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	FUAFAnimNode::PostUpdate(Context);
	Context.PopVariablesOwner();
}

#if UAF_TRACE_ENABLED
FString FUAFAnimTreeNode::GetDebugName() const
{
	static FString AnimTreeNodeName("Anim Tree");
	if (Asset)
	{
		return Asset->UObject::GetName();
	}
	return AnimTreeNodeName;
}

UStruct* FUAFAnimTreeNode::GetDebugStruct() const
{
	return FUAFAnimTreeNodeDesc::StaticStruct();
}

#endif // UAF_TRACE_ENABLED

}

#undef LOCTEXT_NAMESPACE
