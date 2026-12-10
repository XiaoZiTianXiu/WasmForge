// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeEditorModule.h"

#include "Features/IModularFeatures.h"
#include "IAnimNextEditorModule.h"
#include "IDetailsView.h"
#include "IWorkspaceEditorModule.h"
#include "IWorkspaceEditor.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RewindDebugger/UAFAnimNodeTraceModule.h"
#include "RewindDebugger/UAFAnimOpTrack.h"
#include "RewindDebugger/UAFAnimStructDebugProperties.h"
#include "RewindDebugger/UAFAssetInfoTrack.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescExDetails.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindingsDetails.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFCompositePlayerNode.h"
#include "RewindDebugger/UAFAnimNodeTrack.h"
#include "Styling/SlateIconFinder.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "Styling/SlateIconFinder.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "Workspace/AnimNextWorkspaceEditorMode.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphUtilities.h"
#include "GraphEditor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "SGraphEditorActionMenu.h"
#include "ScopedTransaction.h"
#include "ToolMenuSection.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Factory/SystemFactory.h"
#include "Factory/UAFSystemFactoryParams.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/Viewport/UAFAnimNodePreviewAssetData.h"
#include "UAF/Viewport/UAFAnimNodeViewportController.h"
#include "UAF/AnimTree/UAFAnimTreeCompilationHandler.h"
#include "UAF/AnimTree/UAFAnimTreeDetails.h"
#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"
#include "UAF/AnimTree/UAFAnimTreeNodeDetails.h"
#include "UAF/AnimTree/View/UAFAnimTreeGraphFactories.h"
#include "UncookedOnlyUtils.h"

#define LOCTEXT_NAMESPACE "UAFAnimNodeEditorModule"

namespace
{
	FUAFAnimNodeTraceModule GUAFAnimNodeTraceModule;
	UE::UAF::Editor::FUAFAnimOpTrackCreator GUAFAnimOpTrackCreator;
	UE::UAF::Editor::FUAFAssetInfoTrackCreator GUAFAssetInfoTrackCreator;
	UE::UAF::Editor::FUAFAnimNodeTrackCreator GUAFAnimNodeTrackCreator;
}

namespace UE::UAF::AnimNodeEditor
{

namespace Private
{
	/** Deletes every deletable anim tree node and comment in Selection, keeping the chains the anim nodes sat in intact. */
	static void DeleteSelectedAnimTreeNodes(const FGraphPanelSelectionSet& Selection)
	{
		UUAFAnimTreeEdGraph* Graph = nullptr;
		bool bRemovedAnimNode = false;

		for (UObject* SelectedObject : Selection)
		{
			UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject);
			if (Node == nullptr || !Node->CanUserDeleteNode())
			{
				continue;
			}

			if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
			{
				Graph = AnimNode->GetAnimTreeGraph();
				UncookedOnly::AnimTreeGraph::RemoveNodePreservingConnections(*AnimNode);
				bRemovedAnimNode = true;
			}
			else if (UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
			{
				if (UUAFAnimTreeEdGraph* CommentGraph = Cast<UUAFAnimTreeEdGraph>(Comment->GetGraph()))
				{
					Graph = CommentGraph;
					UncookedOnly::AnimTreeGraph::RemoveNodeFromGraph(*Comment);
				}
			}
		}

		if (Graph != nullptr)
		{
			// A comment has no effect on the compiled tree
			if (bRemovedAnimNode)
			{
				Graph->MarkModifiedForCompile();
			}
			Graph->NotifyGraphChanged();
		}
	}

	/** Whether the factory makes a graph node for Asset. A graph takes modifiers, so only an asset refused everywhere fails. */
	static bool CanMakeGraphNodeFromAsset(const UObject* Asset)
	{
		return FUAFAnimNodeDataFactory::IsAssetAllowed(Asset, FUAFAnimNodeDataFactory::FAssetFilterContext());
	}

	// Makes the desc of the node that plays the anim tree in Object.
	// A modifier tree plays in the Modifier Tree node, because that node gives the tree an input pose.
	// The factory refuses the Modifier Tree node for a slot that gives no input pose.
	// The asset registry tag that the pickers read can be older than the loaded asset, for example after an undo.
	// So the kind of the loaded asset decides here.
	static TInstancedStruct<FUAFAnimNodeDesc> MakeAnimTreeDesc(UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext&)
	{
		UUAFAnimTree* AnimTree = CastChecked<UUAFAnimTree>(Object);

		TInstancedStruct<FUAFAnimNodeDesc> NodeDesc;
		switch (GetAnimTreePlayer(AnimTree->InputKind))
		{
		case EUAFAnimTreePlayer::AnimTreeNode:
			NodeDesc.InitializeAs<FUAFAnimTreeNodeDesc>().AnimTree = AnimTree;
			break;

		case EUAFAnimTreePlayer::ModifierTreeNode:
			NodeDesc.InitializeAs<FUAFModifierTreeNodeDesc>().AnimTree.SetConstantValue(AnimTree);
			break;

		case EUAFAnimTreePlayer::None:
		default:
			break;
		}

		return NodeDesc;
	}

	// Returns whether a slot can hold an anim tree of the specified kind.
	// Writes the reason for a refusal to OutReason, which can be null.
	static bool IsAnimTreeKindAllowedInSlot(EUAFAnimTreeInputKind InputKind, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
	{
		switch (GetAnimTreePlayer(InputKind))
		{
		case EUAFAnimTreePlayer::AnimTreeNode:
			return true;

		case EUAFAnimTreePlayer::ModifierTreeNode:
			// The Modifier Tree node is a modifier.
			// A modifier needs a slot that gives it an input pose.
			if (Context.bAllowModifiers)
			{
				return true;
			}

			if (OutReason != nullptr)
			{
				*OutReason = LOCTEXT("ModifierTreeNeedsInput", "This anim tree modifies an input pose, and this slot gives no input pose. Play it with a Modifier Tree node.");
			}

			return false;

		case EUAFAnimTreePlayer::None:
		default:
			if (OutReason != nullptr)
			{
				*OutReason = LOCTEXT("InvalidTreeRefused", "This anim tree has Modifier Input nodes but is not a chain of modifiers that ends at one of them, so no node can play it. Correct the tree, then compile it.");
			}

			return false;
		}
	}

	// The AssetFilter of the anim tree class.
	// A picker reads the asset registry data of each asset in its list.
	static bool IsAnimTreeAllowedInSlot(const FAssetData& AssetData, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
	{
		return IsAnimTreeKindAllowedInSlot(UUAFAnimTree::GetInputKind(AssetData), Context, OutReason);
	}

	// The LoadedAssetFilter of the anim tree class, for example for a drag hover.
	// The kind of the loaded asset can be more recent than its asset registry tag.
	static bool IsLoadedAnimTreeAllowedInSlot(const UObject* Asset, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
	{
		return IsAnimTreeKindAllowedInSlot(CastChecked<UUAFAnimTree>(Asset)->InputKind, Context, OutReason);
	}

	static void RefreshAnimTreeRegistryTags(UUAFAnimTree& AnimTree)
	{
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			// Do a full update, as a save does, so that the update keeps the expensive tags of the asset.
			AssetRegistry->AssetUpdateTags(&AnimTree, EAssetRegistryTagsCaller::FullUpdate);
		}
	}

}

void FModule::HandleInputKindChanged(UUAFAnimTree& AnimTree, UncookedOnly::AnimTreeGraph::ECompileReason Reason)
{
	// A transient object has no asset registry entry.
	if (!AnimTree.IsAsset())
	{
		return;
	}

	// A compile from RecompileVM writes the tags when the compile ends.
	// A save writes the tags after it writes the package, but an autosave does not.
	// A direct call of CompileGraphToNodeDesc writes no tags.
	// So the next tick checks the tag for every reason, and refreshes only a stale tag.
	AnimTreesToCheck.AddUnique(&AnimTree);
	if (!RegistryTagCheckHandle.IsValid())
	{
		RegistryTagCheckHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FModule::CheckAnimTreeRegistryTags));
	}
}

bool FModule::CheckAnimTreeRegistryTags(float DeltaTime)
{
	RegistryTagCheckHandle.Reset();

	// The loop works on a moved copy, so a check that a refresh queues runs on the next tick.
	const TArray<TWeakObjectPtr<UUAFAnimTree>> AnimTrees = MoveTemp(AnimTreesToCheck);
	for (const TWeakObjectPtr<UUAFAnimTree>& WeakAnimTree : AnimTrees)
	{
		UUAFAnimTree* AnimTree = WeakAnimTree.Get();
		if (AnimTree != nullptr && UncookedOnly::AnimTreeGraph::IsRegistryInputKindStale(*AnimTree))
		{
			Private::RefreshAnimTreeRegistryTags(*AnimTree);
		}
	}

	return false;
}

void FModule::CancelAnimTreeRegistryTagChecks()
{
	if (RegistryTagCheckHandle.IsValid())
	{
		FTSTicker::RemoveTicker(RegistryTagCheckHandle);
		RegistryTagCheckHandle.Reset();
	}

	AnimTreesToCheck.Reset();
}

void FModule::StartupModule()
{
	AnimSequenceClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFSequencePlayerNodeDesc, UAnimSequence>(
		[](UAnimSequence* AnimSequence)
			{
				FUAFSequencePlayerNodeDesc SequencePlayer;
				SequencePlayer.Sequence = AnimSequence;
				return SequencePlayer;
			});
	
	AnimCompositeClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFCompositePlayerNodeDesc, UAnimComposite>(
		[](UAnimComposite* AnimComposite)
			{
				FUAFCompositePlayerNodeDesc CompositePlayer;
				CompositePlayer.Composite = AnimComposite;
				return CompositePlayer;
			});

	BlendSpaceClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFBlendSpacePlayerNodeDesc, UBlendSpace>(
		[](UBlendSpace* BlendSpace)
			{
				FUAFBlendSpacePlayerNodeDesc BlendSpacePlayer;
				BlendSpacePlayer.BlendSpace.SetConstantValue(BlendSpace);
				return BlendSpacePlayer;
			});
	
	// A standalone tree plays in the Anim Tree node, and a modifier tree plays in the Modifier Tree node.
	// The two descs share only FUAFAnimNodeDesc, so the registration declares FUAFAnimNodeDesc for the class.
	// MakeAnimTreeDesc picks the desc for each asset, and the filters pick the slots for each asset.
	UAFAnimTreeClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
		FUAFAnimNodeDesc::StaticStruct(),
		UUAFAnimTree::StaticClass(),
		&Private::MakeAnimTreeDesc,
		&Private::IsAnimTreeAllowedInSlot,
		&Private::IsLoadedAnimTreeAllowedInSlot);

	{
		FUAFSystemFactoryParams Params;
		Params.AddComponent<FUAFRunAnimNodeComponent>();
		Params.AddPublicVariablesStruct<FUAFRunAnimNodeData>();

		FSystemFactory::RegisterAsset<FUAFSystemFactoryAsset_AnimNodePreview>(
			MoveTemp(Params),
			[](const FUAFSystemFactoryAsset_AnimNodePreview& AssetData, FUAFSystemFactoryParams& InOutParams)
			{
				ensure(InOutParams.AccessVariablesStruct<FUAFRunAnimNodeData>([&AssetData](FUAFRunAnimNodeData& InData)
				{
					InData.Node = AssetData.Node;
					InData.AttributeSet = AssetData.AttributeSet;
				}));

				// Mirrors what the graph host exposes, so a previewed asset's variable reads resolve against its own
				// declared variables instead of against nothing.
				const FUAFAnimNodeDesc* BaseDesc = AssetData.Node.Get().GetPtr();
				const IUAFAnimNodeDescHasAsset* HasAsset = BaseDesc ? BaseDesc->FindInterface<IUAFAnimNodeDescHasAsset>() : nullptr;
				const UUAFRigVMAsset* VariableAsset = HasAsset ? Cast<UUAFRigVMAsset>(HasAsset->GetAsset()) : nullptr;
				if (VariableAsset)
				{
					InOutParams.AddPublicVariablesAsset(VariableAsset);

					for (const TObjectPtr<const UUAFRigVMAsset>& ReferencedAsset : VariableAsset->GetReferencedVariableAssets())
					{
						InOutParams.AddPublicVariablesAsset(ReferencedAsset);
					}

					for (const TScriptInterface<const IRigVMRuntimeAssetInterface>& ReferencedRigVMAsset : VariableAsset->GetReferencedVariableRigVMAssets())
					{
						InOutParams.AddPublicVariablesRigVMAsset(ReferencedRigVMAsset);
					}

					for (const TObjectPtr<const UScriptStruct>& ReferencedStruct : VariableAsset->GetReferencedVariableStructs())
					{
						InOutParams.AddPublicVariablesStructByType(ReferencedStruct);
					}
				}
			});
	}

	Editor::IAnimNextEditorModule& AnimNextEditorModule = FModuleManager::Get().LoadModuleChecked<Editor::IAnimNextEditorModule>("UAFEditor");
	AnimNextEditorModule.AddWorkspaceSupportedAssetClass(UUAFAnimTree::StaticClass()->GetClassPathName());
	
	Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::Get().LoadModuleChecked<Workspace::IWorkspaceEditorModule>("WorkspaceEditor");

	RegisterAnimTreeGraphEditor();

	// Register UAFAnimNodeDescEx details customization with the Workspace
	WorkspaceEditorModule.OnRegisterWorkspaceDetailsCustomization().AddLambda(
		[](const TWeakPtr<Workspace::IWorkspaceEditor>& InWeakWorkspaceEditor, TSharedPtr<IDetailsView>& InDetailsView)
		{
			if (InDetailsView.IsValid())
			{
				InDetailsView->RegisterInstancedCustomPropertyTypeLayout(FUAFAnimNodeDescEx::StaticStruct()->GetFName(), FOnGetPropertyTypeCustomizationInstance::CreateLambda([InWeakWorkspaceEditor]
					{
						return FUAFAnimNodeDescExDetails::MakeInstance(InWeakWorkspaceEditor);
					}));
			}
		});
	
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	PropertiesToUnregisterOnShutdown.Add(FUAFSequenceTraceInfo::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(
		PropertiesToUnregisterOnShutdown.Last(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFSequenceTraceInfoCustomization>(); }));

	PropertiesToUnregisterOnShutdown.Add(FUAFAssetTraceInfo::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(
		PropertiesToUnregisterOnShutdown.Last(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFAssetTraceInfoCustomization>(); }));

	PropertiesToUnregisterOnShutdown.Add(FUAFBlendSpaceTraceInfo::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(
		PropertiesToUnregisterOnShutdown.Last(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFBlendSpaceTraceInfoCustomization>(); }));

	PropertiesToUnregisterOnShutdown.Add(FUAFAnimNodeDescEx::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FUAFAnimNodeDescExDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FUAFAssetParameterBindings::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FAssetParameterBindingsDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FUAFAnimStructDebugProperties::StaticStruct()->GetFName());
	PropertyModule.RegisterCustomPropertyTypeLayout(
		PropertiesToUnregisterOnShutdown.Last(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFAnimStructDebugPropertiesCustomization>(); }));

	ClassesToUnregisterOnShutdown.Add(UUAFAssetInfoDetailsObject::StaticClass()->GetFName());
	PropertyModule.RegisterCustomClassLayout(
		ClassesToUnregisterOnShutdown.Last(),
		FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFAssetInfoDetailsCustomization>(); }));

	ClassesToUnregisterOnShutdown.Add(UUAFAssetCurveDetailsObject::StaticClass()->GetFName());
	PropertyModule.RegisterCustomClassLayout(
		ClassesToUnregisterOnShutdown.Last(),
		FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FUAFAssetCurveDetailsCustomization>(); }));

	ClassesToUnregisterOnShutdown.Add(UUAFAnimTree::StaticClass()->GetFName());
	PropertyModule.RegisterCustomClassLayout(ClassesToUnregisterOnShutdown.Last(), FOnGetDetailCustomizationInstance::CreateStatic(&FUAFAnimTreeDetails::MakeInstance));

	ClassesToUnregisterOnShutdown.Add(UUAFAnimTreeEdGraphNode::StaticClass()->GetFName());
	PropertyModule.RegisterCustomClassLayout(ClassesToUnregisterOnShutdown.Last(), FOnGetDetailCustomizationInstance::CreateStatic(&FUAFAnimTreeNodeDetails::MakeInstance));

	IModularFeatures::Get().RegisterModularFeature(TraceServices::ModuleFeatureName, &GUAFAnimNodeTraceModule);
	IModularFeatures::Get().RegisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAnimOpTrackCreator);
	IModularFeatures::Get().RegisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAssetInfoTrackCreator);
	IModularFeatures::Get().RegisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAnimNodeTrackCreator);
}

void FModule::RegisterAnimTreeGraphEditor()
{
	Editor::IAnimNextEditorModule& AnimNextEditorModule = FModuleManager::Get().LoadModuleChecked<Editor::IAnimNextEditorModule>("UAFEditor");
	Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::Get().LoadModuleChecked<Workspace::IWorkspaceEditorModule>("WorkspaceEditor");

	UAFAnimTreeAssetPath = UUAFAnimTree::StaticClass()->GetClassPathName();
	UAFAnimTreeEdGraphPath = UUAFAnimTreeEdGraph::StaticClass()->GetClassPathName();
	UAFAnimTreeEdGraphNodePath = UUAFAnimTreeEdGraphNode::StaticClass()->GetClassPathName();

	// The graph and its asset drop handling live in UAFAnimNodeUncookedOnly so hand it the two calls it needs.
	//  todo: the Anim Node Data factory will be moved into the runtime soon for unrelated reasons.  At that point, we can remove this bridge
	using FFactoryBridge = UncookedOnly::AnimTreeGraph::FUAFAnimNodeDescFactoryBridge;
	FFactoryBridge::IsAssetSupported.BindStatic(&Private::CanMakeGraphNodeFromAsset);
	FFactoryBridge::MakeDescFromAsset.BindStatic(&FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings);
	// A graph node allows modifiers, see CreateUAFAnimNodeDescFromObjectWithSettings
	FFactoryBridge::SpawnAssetRefusedNotification.BindLambda([](const UObject* Asset)
		{
			FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(Asset, FUAFAnimNodeDataFactory::FAssetFilterContext());
		});
	FFactoryBridge::GetAssetRefusedReason.BindLambda([](const UObject* Asset)
		{
			return FUAFAnimNodeDataFactory::GetAssetRefusedReason(Asset, FUAFAnimNodeDataFactory::FAssetFilterContext());
		});

	// The compile also lives in uncooked only, and calls this callback to update node widgets
	using FEditorHooks = UncookedOnly::AnimTreeGraph::FUAFAnimTreeGraphEditorHooks;
	FEditorHooks::OnCompilerMessagesChanged.BindStatic(&AnimTreeGraph::RefreshNodeCompilerMessageWidgets);
	InputKindChangedHandle = FEditorHooks::OnInputKindChanged.AddRaw(this, &FModule::HandleInputKindChanged);

	// The schema's auto layout context menu entries reach the layout - which measures node widgets - the same way.
	FEditorHooks::LayoutGraph.BindStatic(&AnimTreeGraph::LayoutGraph);
	FEditorHooks::LayoutSubtreeInPlace.BindStatic(&AnimTreeGraph::LayoutSubtreeInPlace);

	// And the schema's comment action reaches the panel's selection, to wrap a new comment around it.
	FEditorHooks::GetSelectionBounds.BindStatic(&AnimTreeGraph::GetSelectionBounds);

	// The scripting controller lays out with measured sizes when the graph is open, and reaches the clipboard format.
	FEditorHooks::GetMeasuredNodeSize.BindStatic(&AnimTreeGraph::GetMeasuredNodeSize);
	FEditorHooks::ExportNodesToText.BindStatic(&AnimTreeGraph::ExportNodesToText);
	FEditorHooks::PasteText.BindStatic(&AnimTreeGraph::PasteText);
	FEditorHooks::GetSelectedNodes.BindStatic(&AnimTreeGraph::GetRecordedSelection);
	FEditorHooks::FocusNodes.BindStatic(&AnimTreeGraph::FocusNodes);

	// Opening the asset opens its graph. This is also where a tree authored before the graph editor existed gets
	// migrated, so the cost is only paid by assets someone actually edits.
	Workspace::FObjectDocumentArgs AnimTreeDocumentArgs(
		Workspace::FOnRedirectWorkspaceContext::CreateLambda([](const Workspace::FWorkspaceDocument& Document) -> UObject*
		{
			UUAFAnimTree* AnimTree = CastChecked<UUAFAnimTree>(Document.GetObject());
			UUAFAnimTree_EditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFAnimTree_EditorData>(AnimTree);
			if (EditorData == nullptr)
			{
				return nullptr;
			}

			// Migration lays the nodes out with estimated sizes, and the layout with measured sizes lives on this side of the module split.
			const bool bNeedsMigration = EditorData->GetGraph() == nullptr;
			UUAFAnimTreeEdGraph* Graph = EditorData->GetOrCreateGraph();
			if (bNeedsMigration && Graph != nullptr)
			{
				AnimTreeGraph::LayoutGraph(*Graph);
			}

			return Graph;
		}));

	WorkspaceEditorModule.RegisterObjectDocumentType(UAFAnimTreeAssetPath, AnimTreeDocumentArgs);

	Workspace::FGraphDocumentWidgetArgs GraphArgs;

	GraphArgs.OnCreateActionMenu = Workspace::FOnCreateActionMenu::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, UEdGraph* InGraph, const FVector2D& InNodePosition,
			const TArray<UEdGraphPin*>& InDraggedPins, bool bAutoExpand, SGraphEditor::FActionMenuClosed InOnMenuClosed)
		{
			TSharedRef<SGraphEditorActionMenu> ActionMenu = SNew(SGraphEditorActionMenu)
				.GraphObj(InGraph)
				.NewNodePosition(UE::Slate::CastToVector2f(InNodePosition))
				.DraggedFromPins(InDraggedPins)
				.AutoExpandActionMenu(bAutoExpand)
				.OnClosedCallback(InOnMenuClosed);

			TSharedPtr<SWidget> FilterTextBox = StaticCastSharedRef<SWidget>(ActionMenu->GetFilterTextBox());
			return FActionMenuContent(StaticCastSharedRef<SWidget>(ActionMenu), FilterTextBox);
		});
	
	GraphArgs.OnCanDeleteSelectedNodes = Workspace::FOnCanPerformActionOnSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			for (UObject* SelectedObject : SelectedNodes)
			{
				const UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject);
				if (Node != nullptr && Node->CanUserDeleteNode())
				{
					return true;
				}
			}
			return false;
		});

	GraphArgs.OnDeleteSelectedNodes = Workspace::FOnPerformActionOnSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			const FScopedTransaction Transaction(LOCTEXT("DeleteAnimNodes", "Delete Anim Nodes"));
			Private::DeleteSelectedAnimTreeNodes(SelectedNodes);
		});

	GraphArgs.OnCanCopySelectedNodes = Workspace::FOnCanPerformActionOnSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			return !AnimTreeGraph::ExportNodesToText(SelectedNodes).IsEmpty();
		});

	GraphArgs.OnCopySelectedNodes = Workspace::FOnPerformActionOnSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			const FString ExportedText = AnimTreeGraph::ExportNodesToText(SelectedNodes);
			if (!ExportedText.IsEmpty())
			{
				FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
			}
		});

	GraphArgs.OnCanCutSelectedNodes = GraphArgs.OnCanCopySelectedNodes;

	GraphArgs.OnCutSelectedNodes = Workspace::FOnPerformActionOnSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			const FString ExportedText = AnimTreeGraph::ExportNodesToText(SelectedNodes);
			if (ExportedText.IsEmpty())
			{
				return;
			}

			FPlatformApplicationMisc::ClipboardCopy(*ExportedText);

			const FScopedTransaction Transaction(LOCTEXT("CutAnimNodes", "Cut Anim Nodes"));
			Private::DeleteSelectedAnimTreeNodes(SelectedNodes);
		});

	GraphArgs.OnCanPasteNodes = Workspace::FOnCanPasteNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FString& PastedText)
		{
			const UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>();
			return Graph != nullptr && AnimTreeGraph::CanPasteText(*Graph, PastedText);
		});

	GraphArgs.OnPasteNodes = Workspace::FOnPasteNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FVector2D& Location, const FString& PastedText)
		{
			UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>();
			if (Graph == nullptr)
			{
				return;
			}

			const FScopedTransaction Transaction(LOCTEXT("PasteAnimNodes", "Paste Anim Nodes"));
			Graph->Modify();

			const AnimTreeGraph::FGraphBuildResult Result =
				AnimTreeGraph::PasteText(*Graph, UE::Slate::CastToVector2f(Location), PastedText);

			if (!Result.CreatedNodes.IsEmpty())
			{
				Graph->MarkModifiedForCompile();
				Graph->NotifyGraphChanged();
			}
		});

	GraphArgs.OnCanDuplicateSelectedNodes = GraphArgs.OnCanCopySelectedNodes;

	GraphArgs.OnDuplicateSelectedNodes = Workspace::FOnDuplicateSelectedNodes::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FVector2D& Location, const FGraphPanelSelectionSet& SelectedNodes)
		{
			UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>();
			const FString ExportedText = AnimTreeGraph::ExportNodesToText(SelectedNodes);
			if (Graph == nullptr || ExportedText.IsEmpty())
			{
				return;
			}

			// Round-trips through text without touching the clipboard, so duplicating does not clobber what the user
			// had copied.
			const FScopedTransaction Transaction(LOCTEXT("DuplicateAnimNodes", "Duplicate Anim Nodes"));
			Graph->Modify();

			const AnimTreeGraph::FGraphBuildResult Result =
				AnimTreeGraph::PasteText(*Graph, UE::Slate::CastToVector2f(Location), ExportedText);

			// Duplicating only comments leaves the compiled tree as it was
			if (!Result.CreatedNodes.IsEmpty())
			{
				Graph->MarkModifiedForCompile();
			}
			Graph->NotifyGraphChanged();
		});

	// The graph editor's Create Comment command, on C by default. The comment action turns away a read only graph.
	GraphArgs.OnCreateComment = Workspace::FOnCreateComment::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FVector2f& GraphLocation)
		{
			if (UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>())
			{
				FUAFAnimTreeSchemaAction_NewComment CommentAction;
				CommentAction.PerformAction(Graph, nullptr, GraphLocation);
			}
		});

	// A new panel starts with nothing selected and reports no change saying so, so whatever another panel showing the
	// graph had selected - one since closed, say - is forgotten.
	GraphArgs.OnGraphDocumentCreated = Workspace::FOnGraphDocumentCreated::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, TSharedPtr<SWidget> InGraphWidget)
		{
			if (const UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>())
			{
				AnimTreeGraph::ClearRecordedSelection(*Graph);

				// Scripts select and frame nodes in the panels the workspace made, never in another editor of the graph
				if (InGraphWidget.IsValid() && InGraphWidget->GetType() == TEXT("SGraphEditor"))
				{
					AnimTreeGraph::RecordGraphPanel(*Graph, StaticCastSharedRef<SGraphEditor>(InGraphWidget.ToSharedRef()));
				}
			}
		});

	// A comment's title is edited in place on the graph, and the graph editor hands the result here to apply. Comments
	// are the only nodes in an anim tree graph that can be renamed.
	GraphArgs.OnNodeTextCommitted = Workspace::FOnNodeTextCommitted::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FText& NewText, ETextCommit::Type CommitInfo, UEdGraphNode* NodeBeingChanged)
		{
			UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(NodeBeingChanged);
			const FString NewComment = NewText.ToString();
			if (Comment == nullptr || Comment->NodeComment == NewComment)
			{
				return;
			}

			// A comment has no effect on the compiled tree, so the graph is not marked for compile.
			const FScopedTransaction Transaction(LOCTEXT("RenameComment", "Rename Comment"));
			Comment->Modify();
			Comment->OnRenameNode(NewComment);
		});

	GraphArgs.OnGraphSelectionChanged = Workspace::FOnGraphSelectionChanged::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, const FGraphPanelSelectionSet& SelectedNodes)
		{
			// For wrapping a new comment around the selection
			if (const UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>())
			{
				AnimTreeGraph::RecordSelection(*Graph, SelectedNodes);
			}

			// Selecting nothing leaves the last selection in the details panel, which is less jarring than emptying it.
			if (SelectedNodes.IsEmpty())
			{
				return;
			}

			TArray<UObject*> DetailsObjects;
			DetailsObjects.Reserve(SelectedNodes.Num());
			for (UObject* SelectedNode : SelectedNodes)
			{
				// The output node has nothing of its own to edit, and it stands for the tree's result, so show the
				// asset instead - variables, and the compiled NodeDesc for inspection.
				if (const UUAFAnimTreeEdGraphOutputNode* OutputNode = Cast<UUAFAnimTreeEdGraphOutputNode>(SelectedNode))
				{
					if (const UUAFAnimTreeEdGraph* Graph = Cast<UUAFAnimTreeEdGraph>(OutputNode->GetGraph()))
					{
						if (UUAFAnimTree* AnimTree = Graph->GetAnimTree())
						{
							DetailsObjects.AddUnique(AnimTree);
						}
					}

					continue;
				}

				DetailsObjects.Add(SelectedNode);
			}

			if (!DetailsObjects.IsEmpty())
			{
				InContext.WorkspaceEditor->SetDetailsObjects(DetailsObjects);
			}
		});

	Workspace::FObjectDocumentArgs GraphDocumentArgs = WorkspaceEditorModule.CreateGraphDocumentArgs(GraphArgs);
	GraphDocumentArgs.DocumentEditorMode = UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace;
	GraphDocumentArgs.bShouldAutoDismissEditorMode = false;

	GraphDocumentArgs.OnGetTabIcon = Workspace::FOnGetTabIcon::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext) -> const FSlateBrush*
		{
			return FSlateIconFinder::FindIconForClass(UUAFAnimTree::StaticClass()).GetIcon();
		});

	GraphDocumentArgs.OnGetTabName = Workspace::FOnGetTabName::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext) -> FText
		{
			if (const UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>())
			{
				if (const UUAFAnimTree* AnimTree = Graph->GetAnimTree())
				{
					return FText::FromName(AnimTree->GetFName());
				}
			}

			return LOCTEXT("AnimTree_EmptyTabName", "Anim Tree");
		});

	GraphDocumentArgs.OnGetDocumentBreadcrumbTrail = Workspace::FOnGetDocumentBreadcrumbTrail::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, TArray<TSharedPtr<Workspace::FWorkspaceBreadcrumb>>& OutBreadcrumbs)
		{
			const UUAFAnimTreeEdGraph* Graph = InContext.Document.GetTypedObject<UUAFAnimTreeEdGraph>();
			UUAFAnimTree* AnimTree = Graph != nullptr ? Graph->GetAnimTree() : nullptr;
			if (AnimTree == nullptr)
			{
				return;
			}

			const TSharedPtr<Workspace::FWorkspaceBreadcrumb>& Crumb = OutBreadcrumbs.Add_GetRef(MakeShared<Workspace::FWorkspaceBreadcrumb>());

			Crumb->OnGetLabel = Workspace::FWorkspaceBreadcrumb::FOnGetBreadcrumbLabel::CreateLambda([AssetName = AnimTree->GetFName()]
				{
					return FText::FromName(AssetName);
				});

			Crumb->CanSave = Workspace::FWorkspaceBreadcrumb::FCanSaveBreadcrumb::CreateLambda([AnimTree]
				{
					return AnimTree->GetPackage()->IsDirty();
				});
		});

	WorkspaceEditorModule.RegisterObjectDocumentType(UAFAnimTreeEdGraphPath, GraphDocumentArgs);

	// Lets the compiler results log jump to a node by opening its graph and focusing it.
	Workspace::FDocumentSubObjectArgs GraphNodeSubObjectArgs;
	GraphNodeSubObjectArgs.OnGetDocumentForSubObject = Workspace::FOnGetDocumentForSubObject::CreateLambda([](const UObject* InObject) -> UObject*
		{
			if (const UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(InObject))
			{
				return Node->GetTypedOuter<UUAFAnimTreeEdGraph>();
			}
			return nullptr;
		});
	GraphNodeSubObjectArgs.OnPostDocumentOpenedForSubObject = Workspace::FOnPostDocumentOpenedForSubObject::CreateLambda(
		[](const Workspace::FWorkspaceEditorContext& InContext, TSharedRef<SWidget> InWidget, UObject* InObject)
		{
			if (UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(InObject))
			{
				check(InWidget->GetType() == TEXT("SGraphEditor"));
				StaticCastSharedRef<SGraphEditor>(InWidget)->JumpToNode(Node, false);
			}
		});

	WorkspaceEditorModule.RegisterDocumentSubObjectType(UAFAnimTreeEdGraphNodePath, GraphNodeSubObjectArgs);

	AnimNextEditorModule.RegisterAssetCompilationHandler(UAFAnimTreeAssetPath,
		Editor::FAssetCompilationHandlerFactoryDelegate::CreateLambda([](UObject* InAsset)
		{
			return MakeShared<FUAFAnimTreeCompilationHandler>(InAsset);
		}));

	AnimTreeNodeFactory = MakeShared<FUAFAnimTreeGraphNodeFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(AnimTreeNodeFactory);

	AnimTreePinFactory = MakeShared<FUAFAnimTreeGraphPinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(AnimTreePinFactory);

	AnimTreeConnectionFactory = MakeShared<FUAFAnimTreeConnectionDrawingPolicyFactory>();
	FEdGraphUtilities::RegisterVisualPinConnectionFactory(AnimTreeConnectionFactory);

	// The base controller would host this through the asset factory, which exposes no variables
	WorkspaceEditorModule.RegisterViewportControllerFactory(UUAFAnimTree::StaticClass(), []
		{
			return MakeUnique<FUAFAnimNodeViewportController>();
		});
}

void FModule::UnregisterAnimTreeGraphEditor()
{
	// Everything bound in RegisterAnimTreeGraphEditor points at functions in this module, so unbind before the module
	// goes away or UAFAnimNodeUncookedOnly would call into unloaded code.
	using FFactoryBridge = UncookedOnly::AnimTreeGraph::FUAFAnimNodeDescFactoryBridge;
	FFactoryBridge::IsAssetSupported.Unbind();
	FFactoryBridge::MakeDescFromAsset.Unbind();
	FFactoryBridge::SpawnAssetRefusedNotification.Unbind();
	FFactoryBridge::GetAssetRefusedReason.Unbind();

	using FEditorHooks = UncookedOnly::AnimTreeGraph::FUAFAnimTreeGraphEditorHooks;
	FEditorHooks::OnCompilerMessagesChanged.Unbind();
	FEditorHooks::OnInputKindChanged.Remove(InputKindChangedHandle);
	InputKindChangedHandle.Reset();
	CancelAnimTreeRegistryTagChecks();
	FEditorHooks::LayoutGraph.Unbind();
	FEditorHooks::LayoutSubtreeInPlace.Unbind();
	FEditorHooks::GetSelectionBounds.Unbind();
	FEditorHooks::GetMeasuredNodeSize.Unbind();
	FEditorHooks::ExportNodesToText.Unbind();
	FEditorHooks::PasteText.Unbind();
	FEditorHooks::GetSelectedNodes.Unbind();
	FEditorHooks::FocusNodes.Unbind();

	if (AnimTreeNodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(AnimTreeNodeFactory);
		AnimTreeNodeFactory.Reset();
	}

	if (AnimTreePinFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualPinFactory(AnimTreePinFactory);
		AnimTreePinFactory.Reset();
	}

	if (AnimTreeConnectionFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualPinConnectionFactory(AnimTreeConnectionFactory);
		AnimTreeConnectionFactory.Reset();
	}

	if (Editor::IAnimNextEditorModule* AnimNextEditorModule = FModuleManager::Get().GetModulePtr<Editor::IAnimNextEditorModule>("UAFEditor"))
	{
		AnimNextEditorModule->UnregisterAssetCompilationHandler(UAFAnimTreeAssetPath);
	}

	if (Workspace::IWorkspaceEditorModule* WorkspaceEditorModule = FModuleManager::Get().GetModulePtr<Workspace::IWorkspaceEditorModule>("WorkspaceEditor"))
	{
		WorkspaceEditorModule->UnregisterObjectDocumentType(UAFAnimTreeAssetPath);
		WorkspaceEditorModule->UnregisterObjectDocumentType(UAFAnimTreeEdGraphPath);
		WorkspaceEditorModule->UnregisterDocumentSubObjectType(UAFAnimTreeEdGraphNodePath);
		if (UObjectInitialized())
		{
			WorkspaceEditorModule->UnregisterViewportControllerFactory(UUAFAnimTree::StaticClass());
		}
	}
}

void FModule::ShutdownModule()
{
	UnregisterAnimTreeGraphEditor();

	IModularFeatures::Get().UnregisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAssetInfoTrackCreator);
	IModularFeatures::Get().UnregisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAnimOpTrackCreator);
	IModularFeatures::Get().UnregisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GUAFAnimNodeTrackCreator);
	IModularFeatures::Get().UnregisterModularFeature(TraceServices::ModuleFeatureName, &GUAFAnimNodeTraceModule);

	if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		for (const FName& PropertyName : PropertiesToUnregisterOnShutdown)
		{
			PropertyModule->UnregisterCustomPropertyTypeLayout(PropertyName);
		}

		for (const FName& ClassName : ClassesToUnregisterOnShutdown)
		{
			PropertyModule->UnregisterCustomClassLayout(ClassName);
		}
	}

	FUAFAnimNodeDataFactory::UnregisterAsset(AnimSequenceClassPath);
	FUAFAnimNodeDataFactory::UnregisterAsset(AnimCompositeClassPath);
	FUAFAnimNodeDataFactory::UnregisterAsset(BlendSpaceClassPath);
	FUAFAnimNodeDataFactory::UnregisterAsset(UAFAnimTreeClassPath);

	if (UObjectInitialized())
	{
		FSystemFactory::UnregisterAsset<FUAFSystemFactoryAsset_AnimNodePreview>();
	}
}
	
}

IMPLEMENT_MODULE(UE::UAF::AnimNodeEditor::FModule, UAFAnimNodeEditor);

#undef LOCTEXT_NAMESPACE
