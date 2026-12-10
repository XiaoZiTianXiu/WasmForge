// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeEdGraphSchema.h"

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AssetRegistry/AssetData.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "Editor.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Layout/SlateRect.h"
#include "ScopedTransaction.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeEdGraphSchema)

#define LOCTEXT_NAMESPACE "UAFAnimTreeEdGraphSchema"

const FName UUAFAnimTreeEdGraphSchema::PC_Pose("UAFPose");

UEdGraphNode* FUAFAnimTreeSchemaAction_NewNode::PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	UUAFAnimTreeEdGraph* Graph = Cast<UUAFAnimTreeEdGraph>(ParentGraph);
	if (Graph == nullptr || DescStruct == nullptr)
	{
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddAnimNode", "Add Anim Node"));
	Graph->Modify();

	FGraphNodeCreator<UUAFAnimTreeEdGraphNode> NodeCreator(*Graph);
	UUAFAnimTreeEdGraphNode* Node = NodeCreator.CreateUserInvokedNode(bSelectNewNode);
	Node->NodeData.InitializeAsScriptStruct(DescStruct);
	NodeCreator.Finalize();

	Node->NodePosX = FMath::RoundToInt(Location.X);
	Node->NodePosY = FMath::RoundToInt(Location.Y);

	if (FromPin != nullptr)
	{
		Node->AutowireNewNode(FromPin);
	}

	Node->MarkGraphModifiedForCompile();
	Graph->NotifyGraphChanged();

	return Node;
}

FUAFAnimTreeSchemaAction_NewComment::FUAFAnimTreeSchemaAction_NewComment()
	: FEdGraphSchemaAction(FText(), LOCTEXT("AddComment", "Add Comment..."), LOCTEXT("AddCommentTooltip", "Create a resizable comment box around the selected nodes."), /*Grouping*/ 0)
{
}

UEdGraphNode* FUAFAnimTreeSchemaAction_NewComment::PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	// Checked here rather than by each caller, since not every route to this gates itself: the workspace graph document
	// maps the Create Comment command with no can-execute check.
	if (ParentGraph == nullptr || !ParentGraph->bEditable)
	{
		return nullptr;
	}

	UEdGraphNode_Comment* CommentTemplate = NewObject<UEdGraphNode_Comment>();

	FVector2f SpawnLocation = Location;
	FSlateRect Bounds;
	if (FUAFAnimTreeGraphEditorHooks::GetSelectionBounds.IsBound() && FUAFAnimTreeGraphEditorHooks::GetSelectionBounds.Execute(*ParentGraph, Bounds))
	{
		CommentTemplate->SetBounds(Bounds);
		SpawnLocation = FVector2f(static_cast<float>(CommentTemplate->NodePosX), static_cast<float>(CommentTemplate->NodePosY));
	}

	// The template spawn opens a transaction of its own, which this one names. A comment has no effect on the compiled
	// tree, so the graph is not marked for compile.
	const FScopedTransaction Transaction(LOCTEXT("AddCommentTransaction", "Add Comment"));
	return FEdGraphSchemaAction_NewNode::SpawnNodeFromTemplate<UEdGraphNode_Comment>(ParentGraph, CommentTemplate, SpawnLocation, bSelectNewNode);
}

FEdGraphPinType UUAFAnimTreeEdGraphSchema::MakePosePinType()
{
	FEdGraphPinType PinType;
	PinType.PinCategory = PC_Pose;
	PinType.PinSubCategoryObject = UE::UAF::FUAFAnimNodeDesc::StaticStruct();
	return PinType;
}

bool UUAFAnimTreeEdGraphSchema::WouldConnectionCauseLoop(const UEdGraphPin& OutputPin, const UEdGraphPin& InputPin)
{
	const UEdGraphNode* SourceNode = OutputPin.GetOwningNodeUnchecked();
	const UEdGraphNode* TargetNode = InputPin.GetOwningNodeUnchecked();
	if (SourceNode == nullptr || TargetNode == nullptr)
	{
		return false;
	}

	// Walk down the source node's existing subtree. Reaching the target means the target already feeds the source,
	// so making the target depend on the source in turn would close a cycle.
	TArray<const UEdGraphNode*, TInlineAllocator<16>> Pending;
	TSet<const UEdGraphNode*, DefaultKeyFuncs<const UEdGraphNode*>, TInlineSetAllocator<16>> Visited;
	Pending.Add(SourceNode);

	while (!Pending.IsEmpty())
	{
		const UEdGraphNode* Node = Pending.Pop(EAllowShrinking::No);
		if (Node == TargetNode)
		{
			return true;
		}

		bool bAlreadyVisited = false;
		Visited.Add(Node, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			continue;
		}

		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin == nullptr || Pin->Direction != EGPD_Input)
			{
				continue;
			}

			for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
			{
				if (LinkedPin != nullptr)
				{
					if (const UEdGraphNode* LinkedNode = LinkedPin->GetOwningNodeUnchecked())
					{
						Pending.Add(LinkedNode);
					}
				}
			}
		}
	}

	return false;
}

void UUAFAnimTreeEdGraphSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
	FGraphNodeCreator<UUAFAnimTreeEdGraphOutputNode> NodeCreator(Graph);
	UUAFAnimTreeEdGraphOutputNode* OutputNode = NodeCreator.CreateNode();
	NodeCreator.Finalize();

	SetNodeMetaData(OutputNode, FNodeMetadata::DefaultGraphNode);
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Private
{
	/** The type that the child entry behind InputPin is declared to hold, or nullptr if it takes any descriptor. */
	static const UScriptStruct* FindEntryBaseStruct(const UEdGraphPin& InputPin)
	{
		const UUAFAnimTreeEdGraphNode* InputNode = Cast<UUAFAnimTreeEdGraphNode>(InputPin.GetOwningNodeUnchecked());
		if (InputNode == nullptr)
		{
			return nullptr;
		}

		for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(InputNode->NodeData.GetScriptStruct()))
		{
			if (Entry.Name == InputPin.PinName)
			{
				// A DescEx entry takes any descriptor, and its BaseStruct is null
				return Entry.BaseStruct;
			}
		}

		return nullptr;
	}

	/** The descriptor type of the anim node that owns Pin, or nullptr for the output node or a node with no type chosen. */
	static const UScriptStruct* FindNodeDescStruct(const UEdGraphPin& Pin)
	{
		const UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(Pin.GetOwningNodeUnchecked());
		return Node != nullptr ? Node->NodeData.GetScriptStruct() : nullptr;
	}

	/**
	 * Whether an entry declared to hold EntryBaseStruct can hold a descriptor of type SourceStruct. A null on either
	 * side passes: a null base takes any descriptor, and a node with no type chosen gets its own compile error.
	 */
	static bool CanEntryHold(const UScriptStruct* EntryBaseStruct, const UScriptStruct* SourceStruct)
	{
		return EntryBaseStruct == nullptr || SourceStruct == nullptr || SourceStruct->IsChildOf(EntryBaseStruct);
	}

	/**
	 * Whether AutowireNewNode can link FromPin to a new node of type DescStruct. The menu and a drop on a pin offer only
	 * the nodes that pass, because a refused link leaves the new node unconnected. Only the link to FromPin is checked:
	 * AutowireNewNode can drop the link that the new node displaces, as it does for a new node with no input.
	 */
	static bool CanAutowireNewNode(const UScriptStruct* DescStruct, const UEdGraphPin& FromPin)
	{
		if (FromPin.Direction == EGPD_Input)
		{
			return CanEntryHold(FindEntryBaseStruct(FromPin), DescStruct);
		}

		// AutowireNewNode links FromPin to the first input of the new node
		const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(DescStruct);
		return Entries.IsEmpty() || CanEntryHold(Entries[0].BaseStruct, FindNodeDescStruct(FromPin));
	}
}

void UUAFAnimTreeEdGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	// Dragging from an output pose means looking for something to consume it, so only nodes that take a pose are
	// useful. Dragging from an input accepts any node whose type that input can hold, since every node produces a pose.
	const UEdGraphPin* FromPin = ContextMenuBuilder.FromPin;
	const bool bRequireChildEntry = FromPin != nullptr && FromPin->Direction == EGPD_Output;

	for (const UScriptStruct* DescStruct : GetInstantiableDescStructs())
	{
		if (bRequireChildEntry && GetChildNodeEntries(DescStruct).IsEmpty())
		{
			continue;
		}

		if (FromPin != nullptr && !Private::CanAutowireNewNode(DescStruct, *FromPin))
		{
			continue;
		}

		ContextMenuBuilder.AddAction(MakeShared<FUAFAnimTreeSchemaAction_NewNode>(
			GetDescStructCategory(DescStruct),
			DescStruct->GetDisplayNameText(),
			DescStruct->GetToolTipText(),
			/*Grouping*/ 0,
			DescStruct));
	}

	// A comment takes no pose, so it has no place at the end of a pin drag
	if (FromPin == nullptr)
	{
		ContextMenuBuilder.AddAction(MakeShared<FUAFAnimTreeSchemaAction_NewComment>());
	}
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Private
{
	/** Whether anything feeds Node, which is what decides if laying out its children would do anything. */
	static bool HasConnectedInput(const UEdGraphNode& Node)
	{
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin != nullptr && Pin->Direction == EGPD_Input && !Pin->LinkedTo.IsEmpty())
			{
				return true;
			}
		}

		return false;
	}
}

void UUAFAnimTreeEdGraphSchema::GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	Super::GetContextMenuActions(Menu, Context);

	if (Context->Node == nullptr || Context->Pin != nullptr)
	{
		return;
	}

	// These are the engine's standard edit commands, which the workspace graph document already maps onto the copy,
	// cut, paste, duplicate and delete handlers, and which the graph editor puts in this menu's context. Referencing
	// the commands rather than rolling plain actions means the entries get their enabled state, their keyboard
	// shortcut labels and their behaviour from that one set of bindings, and act on the whole selection.
	{
		FToolMenuSection& EditSection = Menu->FindOrAddSection("UAFAnimTreeNodeEdit", LOCTEXT("NodeEditSection", "Edit"));
		EditSection.AddMenuEntry(FGenericCommands::Get().Cut);
		EditSection.AddMenuEntry(FGenericCommands::Get().Copy);
		EditSection.AddMenuEntry(FGenericCommands::Get().Paste);
		EditSection.AddMenuEntry(FGenericCommands::Get().Duplicate);
		EditSection.AddMenuEntry(FGenericCommands::Get().Delete);
	}

	// Everything below edits the graph; a read only graph gets just the edit commands above, which gate themselves.
	const UUAFAnimTreeEdGraph* ConstGraph = Cast<UUAFAnimTreeEdGraph>(Context->Graph.Get());
	if (ConstGraph == nullptr || !ConstGraph->bEditable)
	{
		return;
	}
	UUAFAnimTreeEdGraph* AnimTreeGraph = const_cast<UUAFAnimTreeEdGraph*>(ConstGraph);

	// The graph editor adds its own Create Comment from Selection entry only for schemas that override
	// GetNodeSelectionCount, which this one does not; overriding it would bring that entry back alongside this one. The
	// graph editor's Create Comment command is mapped by the workspace graph document onto the comment action, which
	// wraps the whole selection, so the entry refers to that like the edit commands above do. The command is looked up
	// by name because it is declared in GraphEditor, which this module does not depend on.
	if (const TSharedPtr<FUICommandInfo> CreateCommentCommand = FInputBindingManager::Get().FindCommandInContext("GraphEditor", "CreateComment"))
	{
		FToolMenuSection& CommentSection = Menu->FindOrAddSection("UAFAnimTreeNodeComment", LOCTEXT("NodeCommentSection", "Comment"));
		CommentSection.AddMenuEntry(
			CreateCommentCommand,
			LOCTEXT("CreateCommentFromSelection", "Create Comment from Selection"),
			LOCTEXT("CreateCommentFromSelectionTooltip", "Create a resizable comment box around the selected nodes."));
	}

	// Laying out children is offered on the output node as well, where it arranges the whole tree.
	const UUAFAnimTreeEdGraphNode* ClickedNode = Cast<UUAFAnimTreeEdGraphNode>(Context->Node);
	const bool bCanLayoutChildren = Private::HasConnectedInput(*Context->Node);
	if (ClickedNode == nullptr && !bCanLayoutChildren)
	{
		return;
	}

	FToolMenuSection& Section = Menu->FindOrAddSection("UAFAnimTreeNodeActions", LOCTEXT("NodeActionsSection", "Anim Node"));

	if (ClickedNode != nullptr)
	{
		// The engine's DisableNodes / EnableNodes_Always commands are not mapped by the workspace graph document, so
		// this has to be a plain action rather than a UI command. Plain actions get no selection from the menu
		// context, so the entry applies to the clicked node only.
		UUAFAnimTreeEdGraphNode* NodeToToggle = const_cast<UUAFAnimTreeEdGraphNode*>(ClickedNode);

		const bool bIsEnabled = ClickedNode->GetDesiredEnabledState() == ENodeEnabledState::Enabled;
		const ENodeEnabledState NewState = bIsEnabled ? ENodeEnabledState::Disabled : ENodeEnabledState::Enabled;

		Section.AddMenuEntry(
			"ToggleNodeEnabled",
			bIsEnabled ? LOCTEXT("DisableNode", "Disable Node") : LOCTEXT("EnableNode", "Enable Node"),
			bIsEnabled
				? LOCTEXT("DisableNodeTooltip", "Skip this node when compiling, passing its first input straight through.")
				: LOCTEXT("EnableNodeTooltip", "Include this node when compiling."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([NodeToToggle, NewState]()
			{
				const FScopedTransaction Transaction(LOCTEXT("ToggleNodeEnabledTransaction", "Toggle Anim Node Enabled"));

				NodeToToggle->Modify();

				// bUserAction must stay at its default of true: a node disabled without it reads as an automatically
				// placed ghost node, and connecting any pin would silently re-enable it.
				NodeToToggle->SetEnabledState(NewState);

				NodeToToggle->MarkGraphModifiedForCompile();

				if (UEdGraph* Graph = NodeToToggle->GetGraph())
				{
					Graph->NotifyGraphChanged();
				}
			})));
	}

	// The layout measures node widgets, so it lives in UAFAnimNodeEditor and is reached through the editor hooks.
	// Plain actions like the toggle above: they apply to the clicked node and carry no keyboard shortcut for now.
	if (bCanLayoutChildren && FUAFAnimTreeGraphEditorHooks::LayoutSubtreeInPlace.IsBound())
	{
		UEdGraphNode* NodeToLayout = const_cast<UEdGraphNode*>(Context->Node.Get());
		Section.AddMenuEntry(
			"AutoLayoutChildren",
			LOCTEXT("AutoLayoutChildren", "Auto-Layout Children"),
			LOCTEXT("AutoLayoutChildrenTooltip", "Arrange everything feeding this node, leaving the node itself where it is."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([NodeToLayout]()
			{
				const FScopedTransaction Transaction(LOCTEXT("AutoLayoutChildrenTransaction", "Auto-Layout Children"));
				FUAFAnimTreeGraphEditorHooks::LayoutSubtreeInPlace.Execute(*NodeToLayout);
			})));
	}

	if (FUAFAnimTreeGraphEditorHooks::LayoutGraph.IsBound())
	{
		Section.AddMenuEntry(
			"AutoLayoutAll",
			LOCTEXT("AutoLayoutAll", "Auto-Layout All"),
			LOCTEXT("AutoLayoutAllTooltip", "Arrange the whole tree, working out from the output node."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([AnimTreeGraph]()
			{
				const FScopedTransaction Transaction(LOCTEXT("AutoLayoutAllTransaction", "Auto-Layout All"));
				FUAFAnimTreeGraphEditorHooks::LayoutGraph.Execute(*AnimTreeGraph);
			})));
	}
}

const FPinConnectionResponse UUAFAnimTreeEdGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	if (A == nullptr || B == nullptr)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("PinMissing", "Invalid pin"));
	}

	if (A->GetOwningNodeUnchecked() == B->GetOwningNodeUnchecked())
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("ConnectSameNode", "A node cannot feed itself"));
	}

	if (A->Direction == B->Direction)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("ConnectSameDirection", "Connect an output pose to an input pose"));
	}

	if (A->LinkedTo.Contains(B))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("ConnectAlreadyLinked", "These pins are already connected"));
	}

	const UEdGraphPin* OutputPin = (A->Direction == EGPD_Output) ? A : B;
	const UEdGraphPin* InputPin = (OutputPin == A) ? B : A;

	if (WouldConnectionCauseLoop(*OutputPin, *InputPin))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("ConnectCausesLoop", "Anim trees cannot contain cycles"));
	}

	// The compiler checks again, because a disabled node passes on its child, and that child can be of any type
	const UScriptStruct* EntryBaseStruct = Private::FindEntryBaseStruct(*InputPin);
	if (!Private::CanEntryHold(EntryBaseStruct, Private::FindNodeDescStruct(*OutputPin)))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW,
			FText::Format(LOCTEXT("ConnectWrongTypeFormat", "This input takes a {0}"), EntryBaseStruct->GetDisplayNameText()));
	}

	// A pose feeds exactly one consumer and a child node entry holds exactly one pose, so an existing link on either end
	// is replaced. Replacing the output's link is also what lets a pin drag insert a node into an existing chain.
	const bool bReplaceOutputLink = OutputPin->LinkedTo.Num() > 0;
	const bool bReplaceInputLink = InputPin->LinkedTo.Num() > 0;

	if (bReplaceOutputLink && bReplaceInputLink)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_BREAK_OTHERS_AB, LOCTEXT("ReplaceBothLinks", "Replace existing connections"));
	}

	if (bReplaceOutputLink)
	{
		return FPinConnectionResponse(
			(OutputPin == A) ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			LOCTEXT("ReplaceOutputLink", "Replace the existing use of this pose"));
	}

	if (bReplaceInputLink)
	{
		return FPinConnectionResponse(
			(InputPin == A) ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			LOCTEXT("ReplaceInputLink", "Replace the pose already on this input"));
	}

	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, FText::GetEmpty());
}

FLinearColor UUAFAnimTreeEdGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	// Matches UAnimationGraphSchema's non-additive local space pose, so anim tree wires read like anim graph wires.
	return FLinearColor::White;
}

bool UUAFAnimTreeEdGraphSchema::ShouldHidePinDefaultValue(UEdGraphPin* Pin) const
{
	return true;
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Private
{
		/**
	 * Assets from Assets that a node can be built for and that this graph is allowed to reference.
	 * OutRejectionReason carries the filter's explanation for the first asset it turned down, for the drag tooltip.
	 */
	static TArray<UObject*> GatherDroppableAssets(const TArray<FAssetData>& Assets, const UEdGraph* Graph, FString& OutRejectionReason)
	{
		TArray<UObject*> Result;

		const TSharedPtr<IAssetReferenceFilter> ReferenceFilter = MakeGraphReferenceFilter(Graph);

		for (const FAssetData& AssetData : Assets)
		{
			FText FailureReason;
			if (!CanReferenceAsset(ReferenceFilter, AssetData, &FailureReason))
			{
				if (OutRejectionReason.IsEmpty())
				{
					OutRejectionReason = FailureReason.ToString();
				}
				continue;
			}

			// Loads the asset, which a hover message would rather avoid, but deciding whether a node can be built for
			// it needs the class, and the registry's class name alone will not resolve a blueprint-generated class.
			UObject* Asset = AssetData.GetAsset();
			if (FUAFAnimNodeDescFactoryBridge::CanMakeNodeFromAsset(Asset))
			{
				Result.Add(Asset);
			}
			else if (OutRejectionReason.IsEmpty() && Asset != nullptr && FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason.IsBound())
			{
				// For example, an anim tree that reads an input that no node provides
				OutRejectionReason = FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason.Execute(Asset).ToString();
			}
		}

		return Result;
	}

	/** The hover message for a drop of Droppable, which GatherDroppableAssets made along with RejectionReason. */
	static void MakeAssetsHoverMessage(const TArray<UObject*>& Droppable, const FString& RejectionReason, FString& OutTooltipText, bool& OutOkIcon)
	{
		OutOkIcon = !Droppable.IsEmpty();
		if (OutOkIcon)
		{
			OutTooltipText.Reset();
		}
		else
		{
			OutTooltipText = RejectionReason.IsEmpty()
				? LOCTEXT("NoAnimNodeForAsset", "No anim node can be made from this asset.").ToString()
				: RejectionReason;
		}
	}
}

void UUAFAnimTreeEdGraphSchema::GetAssetsGraphHoverMessage(const TArray<FAssetData>& Assets, const UEdGraph* HoverGraph, FString& OutTooltipText, bool& OutOkIcon) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	FString RejectionReason;
	const TArray<UObject*> Droppable = Private::GatherDroppableAssets(Assets, HoverGraph, RejectionReason);
	Private::MakeAssetsHoverMessage(Droppable, RejectionReason, OutTooltipText, OutOkIcon);
}

void UUAFAnimTreeEdGraphSchema::DroppedAssetsOnGraph(const TArray<FAssetData>& Assets, const FVector2f& GraphPosition, UEdGraph* Graph) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	UUAFAnimTreeEdGraph* AnimTreeGraph = Cast<UUAFAnimTreeEdGraph>(Graph);
	if (AnimTreeGraph == nullptr)
	{
		return;
	}

	FString RejectionReason;
	const TArray<UObject*> Droppable = Private::GatherDroppableAssets(Assets, Graph, RejectionReason);
	if (Droppable.IsEmpty())
	{
		return;
	}

	// The factory can still refuse a loaded asset that its registry data let through, so the descriptors are made
	// before the transaction. A drop whose assets are all refused then changes and dirties nothing
	TArray<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Descs;
	Descs.Reserve(Droppable.Num());
	const UObject* FirstRefusedAsset = nullptr;
	for (UObject* Asset : Droppable)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(Asset, TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>());
		if (Desc.IsValid())
		{
			Descs.Add(MoveTemp(Desc));
		}
		else if (FirstRefusedAsset == nullptr)
		{
			FirstRefusedAsset = Asset;
		}
	}

	// Tell the author once, because the hover accepted the drop
	if (FirstRefusedAsset != nullptr)
	{
		FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification.ExecuteIfBound(FirstRefusedAsset);
	}

	if (Descs.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DropAssetsOnGraph", "Add Anim Nodes For Assets"));
	AnimTreeGraph->Modify();

	TArray<UUAFAnimTreeEdGraphNode*> CreatedNodes;
	FVector2f NodeLocation = GraphPosition;
	for (const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& Desc : Descs)
	{
		if (UUAFAnimTreeEdGraphNode* Node = CreateNodeForDesc(*AnimTreeGraph, Desc, NodeLocation))
		{
			CreatedNodes.Add(Node);
			NodeLocation.Y += 160.0f;
		}
	}

	AnimTreeGraph->MarkModifiedForCompile();
	AnimTreeGraph->NotifyGraphChanged();
	SelectNodes(*AnimTreeGraph, CreatedNodes);
}

void UUAFAnimTreeEdGraphSchema::GetAssetsPinHoverMessage(const TArray<FAssetData>& Assets, const UEdGraphPin* HoverPin, FString& OutTooltipText, bool& OutOkIcon) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	UEdGraphNode* OwningNode = HoverPin != nullptr ? HoverPin->GetOwningNodeUnchecked() : nullptr;

	FString RejectionReason;
	const TArray<UObject*> Droppable = Private::GatherDroppableAssets(Assets, OwningNode != nullptr ? OwningNode->GetGraph() : nullptr, RejectionReason);

	// Only the first asset connects to the pin, as in DroppedAssetsOnPin. The type of the node it makes decides whether
	// the link is allowed, so the factory runs here. The asset is already loaded
	if (HoverPin != nullptr && !Droppable.IsEmpty())
	{
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(Droppable[0], TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>());
		if (Desc.IsValid() && !Private::CanAutowireNewNode(Desc.GetScriptStruct(), *HoverPin))
		{
			OutOkIcon = false;
			OutTooltipText = LOCTEXT("AssetNodeDoesNotSuitPin", "The node made from this asset does not suit this pin.").ToString();
			return;
		}
	}

	Private::MakeAssetsHoverMessage(Droppable, RejectionReason, OutTooltipText, OutOkIcon);
}

void UUAFAnimTreeEdGraphSchema::DroppedAssetsOnPin(const TArray<FAssetData>& Assets, const FVector2f& GraphPosition, UEdGraphPin* Pin) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	UEdGraphNode* OwningNode = Pin != nullptr ? Pin->GetOwningNodeUnchecked() : nullptr;
	UUAFAnimTreeEdGraph* AnimTreeGraph = OwningNode != nullptr ? Cast<UUAFAnimTreeEdGraph>(OwningNode->GetGraph()) : nullptr;
	if (AnimTreeGraph == nullptr)
	{
		return;
	}

	FString RejectionReason;
	const TArray<UObject*> Droppable = Private::GatherDroppableAssets(Assets, AnimTreeGraph, RejectionReason);
	if (Droppable.IsEmpty())
	{
		return;
	}

	// Only the first asset can connect to a single pin; the rest would need somewhere else to go, so they are ignored
	// rather than silently piling up unconnected.
	// The descriptor is made before the transaction, as for a drop on the graph, so a refused asset changes nothing
	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(Droppable[0], TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>());
	// A node that the link to the pin would refuse is not added either, because it would sit in the graph unconnected
	if (!Desc.IsValid() || !Private::CanAutowireNewNode(Desc.GetScriptStruct(), *Pin))
	{
		FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification.ExecuteIfBound(Droppable[0]);
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DropAssetOnPin", "Add Anim Node For Asset"));
	AnimTreeGraph->Modify();

	if (UUAFAnimTreeEdGraphNode* Node = CreateNodeForDesc(*AnimTreeGraph, Desc, GraphPosition))
	{
		Node->AutowireNewNode(Pin);
		AnimTreeGraph->MarkModifiedForCompile();
		AnimTreeGraph->NotifyGraphChanged();
		SelectNodes(*AnimTreeGraph, { Node });
	}
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Private
{
	// Whether a link edit can open an undo transaction.
	// The transaction buffer is game thread only, and a load on the async loading thread can break links.
	// This copies UEdGraphSchemaImpl::ShouldActuallyTransact, which EdGraphSchema_K2.cpp keeps private.
	static bool ShouldTransactLinkEdit()
	{
		return !IsInAsyncLoadingThread();
	}
}

void UUAFAnimTreeEdGraphSchema::BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotification) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	// UEdGraphPin::BreakLinkTo calls Modify on the nodes at both ends, so the transaction records both of them.
	const FScopedTransaction Transaction(LOCTEXT("BreakPinLinksTransaction", "Break Pin Links"), Private::ShouldTransactLinkEdit());
	Super::BreakPinLinks(TargetPin, bSendsNodeNotification);
}

void UUAFAnimTreeEdGraphSchema::BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	const FScopedTransaction Transaction(LOCTEXT("BreakSinglePinLinkTransaction", "Break Pin Link"), Private::ShouldTransactLinkEdit());
	Super::BreakSinglePinLink(SourcePin, TargetPin);
}

#undef LOCTEXT_NAMESPACE
