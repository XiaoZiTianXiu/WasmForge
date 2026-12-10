// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTree_EditorData.h"
#include "BindableValue/UAFBindableOutputTypes.h"

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "AnimNode/UAFAnimTreeController.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTreeGraphLayout.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AnimNode/UAFAnimTreeWorkspaceAssetUserData.h"
#include "BindingPropertyUtils.h"
#include "CoreGlobals.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/ITransaction.h"
#include "Templates/UnrealTemplate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAFCompilationScope.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTree_EditorData)

#define LOCTEXT_NAMESPACE "UAFAnimTree_EditorData"

DEFINE_LOG_CATEGORY_STATIC(LogUAFAnimTreeGraph, Log, All);

UUAFAnimTree_EditorData::UUAFAnimTree_EditorData()
{
}

void UUAFAnimTree_EditorData::CreateNewGraph()
{
	Graph = NewObject<UUAFAnimTreeEdGraph>(this, TEXT("AnimTreeGraph"), RF_Transactional);
	Graph->Schema = UUAFAnimTreeEdGraphSchema::StaticClass();
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
}
	

UUAFAnimTreeEdGraph* UUAFAnimTree_EditorData::GetOrCreateGraph()
{
	// if we don't have a graph, it's an old asset that needs one created from the Desc
	if (Graph == nullptr)
	{
		// The first access can come inside a transaction, such as a script's undo bracket.
		// Recording the migration there would let an undo empty the new graph, and the recompile that follows would bake
		// that over the NodeDesc, the only copy of the authored tree.
		TGuardValue<ITransaction*> UndoGuard(GUndo, nullptr);

		CreateNewGraph();

		const UE::UAF::UUAFAnimTree* Asset = GetTypedOuter<UE::UAF::UUAFAnimTree>();
		if (Asset != nullptr && Asset->NodeDesc.IsValid())
		{
			UE::UAF::UncookedOnly::AnimTreeGraph::InitializeGraphFromNodeDesc(*Graph, *Asset);

			// Migration builds the nodes at the origin.
			// Laying them out here covers a migration with no graph editor open, which would otherwise save them stacked.
			if (UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph->FindOutputNode())
			{
				UE::UAF::UncookedOnly::AnimTreeGraph::Layout::LayoutFrom(*OutputNode, UE::UAF::UncookedOnly::AnimTreeGraph::Layout::FLayoutRequest());
			}
		}
	}

	return Graph;
}

void UUAFAnimTree_EditorData::NotifyAnimTreeGraphModified()
{
	RequestAutoVMRecompilation();
}

UUAFAnimTreeController* UUAFAnimTree_EditorData::GetOrCreateAnimTreeController()
{
	if (Controller == nullptr)
	{
		// RF_Transient keeps the object out of saves; the NonTransactional property keeps undo from clearing the pointer.
		Controller = NewObject<UUAFAnimTreeController>(this, TEXT("AnimTreeController"), RF_Transient);
	}

	return Controller;
}

void UUAFAnimTree_EditorData::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	Super::PreSave(ObjectSaveContext);

	// A cook must ship whatever was already baked; a procedural save must not change the asset's contents.
	if (ObjectSaveContext.IsCooking() || ObjectSaveContext.IsProceduralSave())
	{
		return;
	}

	// Saving without compiling would otherwise leave the runtime reading a NodeDesc that no longer matches the graph.
	// This log is local so the bake does not leave stray messages in the compiler results tab.
	FCompilerResultsLog Log;
	Log.SetSilentMode(true);
	BakeGraphToNodeDesc(Log, UE::UAF::UncookedOnly::AnimTreeGraph::ECompileReason::Save);

	if (Log.NumErrors > 0)
	{
		UE_LOGF(LogUAFAnimTreeGraph, Warning,
			"Anim tree graph for '%ls' has %d error(s); the saved tree is incomplete. Compile the asset to see them.",
			*GetOutermost()->GetName(), Log.NumErrors);
	}
}

void UUAFAnimTree_EditorData::OnPreCompileAsset(FRigVMCompileSettings& InSettings)
{
	Super::OnPreCompileAsset(InSettings);

	const UE::UAF::UUAFAnimTree* Asset = GetTypedOuter<UE::UAF::UUAFAnimTree>();
	if (Asset == nullptr)
	{
		return;
	}

	FCompilerResultsLog& Log = UE::UAF::UncookedOnly::FCompilationScope::GetLogForObject(Asset);

	// Pick up Parameter variables added, removed or retyped on the instanced assets since the graph's nodes were last edited.
	if (Graph != nullptr)
	{
		bool bAnyRefreshed = false;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
			{
				TArray<FName> DroppedBindings;
				if (AnimNode->RefreshParameterBindingsForCompile(&DroppedBindings))
				{
					// The asset the node plays renamed, retyped or removed these parameters, so their bindings are gone.
					for (const FName DroppedBinding : DroppedBindings)
					{
						const FText Message = FText::Format(LOCTEXT("DroppedParameterBinding", "@@ lost its binding for parameter '{0}', because the parameter changed on the asset the node plays."), FText::FromName(DroppedBinding));
						Log.Warning(*Message.ToString(), AnimNode);
					}

					// The asset is already compiling, so flag the rebake directly rather than request another compile.
					Graph->bModifiedSinceCompile = true;

					// The refresh changed the descriptor outside the property system, so details panels that show the node still hold the old layout.
					// PostEditChange reports a change with no property, which the node itself ignores.
					AnimNode->PostEditChange();
					bAnyRefreshed = true;
				}
			}
		}

		if (bAnyRefreshed)
		{
			// The node widgets build their inline rows from the descriptor, so rebuild them for the new layout.
			Graph->NotifyGraphChanged();
		}
	}

	BakeGraphToNodeDesc(Log, UE::UAF::UncookedOnly::AnimTreeGraph::ECompileReason::Compile);
}

void UUAFAnimTree_EditorData::ForEachBindingProperty(const UStruct* InMatchType, UE::UAF::UncookedOnly::FBindableVisitor InVisitor) const
{
	// The base walks RigVM pin defaults. An anim tree keeps its bindings in anim node descs instead, so
	// without the walk below they stay invisible to binding validation, to function wrapper generation,
	// and to variable rename and replace.
	Super::ForEachBindingProperty(InMatchType, InVisitor);

	if (Graph != nullptr)
	{
		// The graph holds the authored descs. Walk those rather than the asset's baked NodeDesc, so a
		// mutation lands on the data the user edits and survives the next bake.
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (const UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
			{
				UE::UAF::UncookedOnly::BindingPropertyUtils::Visit(*AnimNode, InMatchType, InVisitor, AnimNode);
			}
		}

		return;
	}

	// An asset predating the graph editor has no graph until GetOrCreateGraph migrates it, so its baked
	// NodeDesc is the only copy of the authored data.
	if (const UE::UAF::UUAFAnimTree* Asset = GetTypedOuter<UE::UAF::UUAFAnimTree>())
	{
		UE::UAF::UncookedOnly::BindingPropertyUtils::Visit(*Asset, InMatchType, InVisitor, Asset);
	}
}

namespace UE::UAF::UncookedOnly::Private
{

// Sites the base class declines belong to the graph node or the asset holding the authored desc.
template<typename TBindable>
bool MutateAnimTreeBindableAtSite(
	const FUAFBindingSite& InSite,
	UUAFAnimTree* InOwnedAsset,
	TBindable* (*InResolve)(void*, const UStruct*, const FString&),
	TFunctionRef<void(TBindable*)> InMutate,
	bool bSetupUndoRedo)
{
	UObject* OwningObject = const_cast<UObject*>(InSite.GetOwningObject());

	// The graph half of ForEachBindingProperty reports sites owned by the node holding the authored desc
	if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(OwningObject))
	{
		TBindable* Bindable = InResolve(AnimNode, AnimNode->GetClass(), InSite.PropertyPath);
		if (Bindable == nullptr)
		{
			return false;
		}

		if (bSetupUndoRedo)
		{
			AnimNode->Modify();
		}

		InMutate(Bindable);

		// The baked NodeDesc no longer matches the authored desc
		AnimNode->MarkGraphModifiedForCompile();

		return true;
	}

	// The no-graph half reports sites owned by the asset. Those have to be writable here as well, or a
	// rename would report a binding on a never-migrated asset and then fail to update it.
	UUAFAnimTree* Asset = Cast<UUAFAnimTree>(OwningObject);
	if (Asset == nullptr || Asset != InOwnedAsset)
	{
		return false;
	}

	// Returns false for a path the resolver cannot express, such as one running through the NodeDesc
	// modifier array. That matches the base class, which also declines pin shapes it cannot resolve.
	TBindable* Bindable = InResolve(Asset, Asset->GetClass(), InSite.PropertyPath);
	if (Bindable == nullptr)
	{
		return false;
	}

	if (bSetupUndoRedo)
	{
		Asset->Modify();
	}

	InMutate(Bindable);

	// BaseNode and ModifierNodes are the authored halves; BakedNode is derived from them and is what the
	// runtime reads. Rebuild it, or the write would not take effect until the asset is saved and reloaded.
	const TInstancedStruct<FUAFAnimNodeDesc> AuthoredBase = Asset->NodeDesc.GetBase();
	const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> AuthoredModifiers = Asset->NodeDesc.GetModifiers();
	Asset->NodeDesc.Build(AuthoredBase, AuthoredModifiers);

	return true;
}

} // namespace UE::UAF::UncookedOnly::Private

bool UUAFAnimTree_EditorData::MutateBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableValueBase*)> InMutate, bool bSetupUndoRedo)
{
	// Base owns RigVM-pin bindings; only non-base sites fall through to the graph node that hosts the desc.
	return Super::MutateBindableAtSite(InSite, InMutate, bSetupUndoRedo)
		|| UE::UAF::UncookedOnly::Private::MutateAnimTreeBindableAtSite<FBindableValueBase>(
			InSite, GetTypedOuter<UE::UAF::UUAFAnimTree>(), &UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable, InMutate, bSetupUndoRedo);
}

bool UUAFAnimTree_EditorData::MutateOutputBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableOutputBase*)> InMutate, bool bSetupUndoRedo)
{
	return Super::MutateOutputBindableAtSite(InSite, InMutate, bSetupUndoRedo)
		|| UE::UAF::UncookedOnly::Private::MutateAnimTreeBindableAtSite<FBindableOutputBase>(
			InSite, GetTypedOuter<UE::UAF::UUAFAnimTree>(), &UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToOutputBindable, InMutate, bSetupUndoRedo);
}

TConstArrayView<EUAFVariableScope> UUAFAnimTree_EditorData::GetAllowedVariableScopes() const
{
	// Derived asset types opt in to Parameter with their own override.
	if (GetClass() == UUAFAnimTree_EditorData::StaticClass())
	{
		// Only the Anim Tree node binds parameters, and the Modifier Tree node that plays a modifier tree has no bindings.
		const UE::UAF::UUAFAnimTree* Asset = GetTypedOuter<UE::UAF::UUAFAnimTree>();
		if (Asset != nullptr && UE::UAF::GetAnimTreePlayer(Asset->InputKind) == UE::UAF::EUAFAnimTreePlayer::ModifierTreeNode)
		{
			static const EUAFVariableScope ModifierTreeScopes[] = { EUAFVariableScope::Internal, EUAFVariableScope::Local };
			return ModifierTreeScopes;
		}

		static const EUAFVariableScope AnimTreeScopes[] = { EUAFVariableScope::Internal, EUAFVariableScope::Parameter, EUAFVariableScope::Local };
		return AnimTreeScopes;
	}
	return Super::GetAllowedVariableScopes();
}

TSubclassOf<UAssetUserData> UUAFAnimTree_EditorData::GetAssetUserDataClass() const
{
	return UUAFAnimTreeWorkspaceAssetUserData::StaticClass();
}

void UUAFAnimTree_EditorData::InitializeAssetUserData()
{
	// remove any old UAnimNextAssetWorkspaceAssetUserData for old assets
	if (IInterface_AssetUserData* OuterUserData = Cast<IInterface_AssetUserData>(GetOuter()))
	{
		if (!OuterUserData->HasAssetUserDataOfClass(GetAssetUserDataClass()))
		{
			OuterUserData->RemoveUserDataOfClass(UAnimNextAssetWorkspaceAssetUserData::StaticClass());
		}
	}

	Super::InitializeAssetUserData();
}

void UUAFAnimTree_EditorData::BakeGraphToNodeDesc(FCompilerResultsLog& Log, UE::UAF::UncookedOnly::AnimTreeGraph::ECompileReason Reason)
{
	// An asset predating the graph editor has no graph until it is migrated
	if (Graph)
	{
		if (Graph->bModifiedSinceCompile)
		{
			UE::UAF::UUAFAnimTree* Asset = GetTypedOuter<UE::UAF::UUAFAnimTree>();
			if (ensure(Asset))
			{
				const int32 WarningsBefore = Log.NumWarnings;
				const bool bCompiled = UE::UAF::UncookedOnly::AnimTreeGraph::CompileGraphToNodeDesc(*Graph, *Asset, Log, Reason);

				bErrorsDuringCompilation |= !bCompiled;
				bWarningsDuringCompilation |= Log.NumWarnings > WarningsBefore;
	
				Asset->IncrementCompileCounter();
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
