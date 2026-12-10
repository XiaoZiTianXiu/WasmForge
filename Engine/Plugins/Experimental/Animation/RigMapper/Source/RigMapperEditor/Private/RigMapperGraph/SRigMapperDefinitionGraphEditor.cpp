// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SRigMapperDefinitionGraphEditor.h"

#include "SRigMapperValidationBanner.h"
#include "RigMapperDefinitionEditorGraph.h"
#include "RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperDefinitionEditorGraphSchema.h"
#include "RigMapperGraphCommands.h"
#include "RigMapperDefinition.h"
#include "ScopedTransaction.h"

#include "SGraphPanel.h"
#include "SlateOptMacros.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"

#if WITH_EDITOR
#include "Editor/EditorEngine.h"
extern UNREALED_API UEditorEngine* GEditor;
#endif
BEGIN_SLATE_FUNCTION_BUILD_OPTIMIZATION

#define LOCTEXT_NAMESPACE "SRigMapperDefinitionGraphEditor"

SRigMapperDefinitionGraphEditor::~SRigMapperDefinitionGraphEditor()
{
	if (!GExitPurge)
	{
		if (ensure(GraphObj))
		{
			GraphObj->RemoveFromRoot();
		}		
	}
}

void SRigMapperDefinitionGraphEditor::Construct(const FArguments& InArgs, URigMapperDefinition* InDefinition)
{
	check(InDefinition);

	FGraphAppearanceInfo AppearanceInfo;
	AppearanceInfo.CornerText = LOCTEXT("GraphEditorRigMapperDefinition", "Rig Mapper Definition");

	SGraphEditor::FGraphEditorEvents GraphEvents;
	// GraphEvents.OnCreateActionMenu = SGraphEditor::FOnCreateActionMenu::CreateSP(this, &SPhysicsAssetGraph::OnCreateGraphActionMenu);
	GraphEvents.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &SRigMapperDefinitionGraphEditor::HandleSelectionChanged);
	GraphEvents.OnTextCommitted = FOnNodeTextCommitted::CreateLambda(
		[](const FText& InText, ETextCommit::Type CommitInfo, UEdGraphNode* InNode)
		{
			if (InNode && CommitInfo != ETextCommit::OnCleared)
			{
				InNode->OnRenameNode(InText.ToString());
			}
		});
	// GraphEvents.OnNodeDoubleClicked = FSingleNodeEvent::CreateSP(this, &SPhysicsAssetGraph::HandleNodeDoubleClicked);	

	GraphObj = Cast<URigMapperDefinitionEditorGraph>(InDefinition->EditorGraph);
	check(GraphObj);
	GraphObj->AddToRoot();
	GraphObj->OnFocusNodeRequested.BindSP(this, &SRigMapperDefinitionGraphEditor::SetFocusOnNode);
	GraphObj->OnGraphStructureUpdated.AddSP(this, &SRigMapperDefinitionGraphEditor::HandleGraphStructureUpdated);
	BindCommands();

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(ValidationBanner, SRigMapperValidationBanner)
		]
		+SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SAssignNew(GraphEditor, SGraphEditor)
			.GraphToEdit(GraphObj)
			.GraphEvents(GraphEvents)
			.Appearance(AppearanceInfo)
			.ShowGraphStateOverlay(false)
			.IsEditable(true)
			.AutoExpandActionMenu(true)
			.AdditionalCommands(UICommandList)
			.DisplayAsReadOnly(false)				
		]
	];
}

void SRigMapperDefinitionGraphEditor::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	if (GraphObj->NeedsRefreshLayout())
	{
		// New node widgets are only created a frame after the graph changes (Slate timer in paint), so a
		// layout requested by RebuildGraph would otherwise run against default node sizes and overlap
		// long titles. Wait until every node has a widget whose measured size LayoutNodes can pull, with
		// a retry cap so a stuck panel cannot starve the layout forever.
		bool bAllNodesMeasured = true;
		if (SGraphPanel* GraphPanel = GraphEditor ? GraphEditor->GetGraphPanel() : nullptr)
		{
			for (const UEdGraphNode* Node : GraphObj->Nodes)
			{
				if (!GraphPanel->GetNodeWidgetFromGuid(Node->NodeGuid).IsValid())
				{
					bAllNodesMeasured = false;
					break;
				}
			}
		}

		constexpr int32 MaxLayoutRetries = 10;
		if (bAllNodesMeasured || ++LayoutRetryCount >= MaxLayoutRetries)
		{
			LayoutRetryCount = 0;
			GraphObj->LayoutNodes();
			GraphObj->RequestRefreshLayout(false);
		}

		//const FGraphPanelSelectionSet& Selection = GraphEditor->GetSelectedNodes();

		//TArray<URigMapperDefinitionEditorGraphNode*> SelectedNodes;
		//SelectedNodes.Reserve(Selection.Num());

		//for (UObject* Obj : Selection)
		//{
		//	if (URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(Obj))
		//	{
		//		SelectedNodes.Add(Node);
		//	}
		//}

		//ZoomToFitNodes(SelectedNodes);
	}

	// Linking pins in the panel raises no structure update, and a new node's widget only appears a frame after
	// the update, so the focus is refreshed here too, once the nodes, links or widgets have changed.
	if (bFocusMode)
	{
		const uint32 Signature = ComputeFocusGraphSignature();
		if (Signature != FocusGraphSignature)
		{
			HandleGraphStructureUpdated();
			// Taken after the update, which changes the opacities the signature includes.
			FocusGraphSignature = ComputeFocusGraphSignature();
		}
	}
}

uint32 SRigMapperDefinitionGraphEditor::ComputeFocusGraphSignature() const
{
	// Pointers and opacities only, with no widget lookups or allocation, so it is cheap enough to compute every frame.
	// A refresh can recreate node widgets, at default opacity, without changing their count or even their addresses.
	uint32 Signature = 0;
	if (SGraphPanel* Panel = GraphEditor.IsValid() ? GraphEditor->GetGraphPanel() : nullptr)
	{
		// Every node widget, not only the visible ones, which change whenever the graph is panned.
		FChildren* Children = Panel->GetManagedChildren();
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			const SWidget& Child = Children->GetChildAt(ChildIndex).Get();
			Signature = HashCombineFast(Signature, PointerHash(&Child));
			Signature = HashCombineFast(Signature, GetTypeHash(Child.GetRenderOpacity()));
		}
	}
	for (const UEdGraphNode* Node : GraphObj->Nodes)
	{
		Signature = HashCombineFast(Signature, PointerHash(Node));
		if (!Node)
		{
			continue;
		}
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin)
			{
				continue;
			}
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				Signature = HashCombineFast(Signature, PointerHash(Linked));
			}
		}
	}
	return Signature;
}

void SRigMapperDefinitionGraphEditor::SelectNodes(const TArray<FString>& Inputs, const TArray<FString>& Features, const TArray<FString>& Outputs, const TArray<FString>& NullOutputs)
{
	if (!bSelectingNodes)
	{
		bSelectingNodes = true;
		
		GraphEditor->ClearSelectionSet();

		const TArray<URigMapperDefinitionEditorGraphNode*>& SelectedNodes = GraphObj->GetNodesByName(Inputs, Features, Outputs, NullOutputs); 
		
		for (URigMapperDefinitionEditorGraphNode* Node : SelectedNodes)
		{
			GraphEditor->SetNodeSelection(Node, true);
		}
		ZoomToFitNodes(SelectedNodes);
		
		bSelectingNodes = false;
	}
}

void SRigMapperDefinitionGraphEditor::RebuildGraph()
{
	GraphObj->RebuildGraph();
}

void SRigMapperDefinitionGraphEditor::RefreshGraphNode(URigMapperDefinitionEditorGraphNode* InNode)
{
	if (InNode)
	{
		InNode->Modify();
		GraphEditor->RefreshNode(*InNode);
	}
}

TSet<UObject*> SRigMapperDefinitionGraphEditor::GetSelectedNodes() const
{
	if (!GraphEditor.IsValid())
	{
		return TSet<UObject*>();
	}

	// FGraphPanelSelectionSet is already a TSet<UObject*>; returned by value because the caller usually
	// filters it, and because handing out a reference into the graph editor's live selection invites use
	// after the panel rebuilds it.
	return GraphEditor->GetSelectedNodes();
}

void SRigMapperDefinitionGraphEditor::FocusNode(URigMapperDefinitionEditorGraphNode* InNode)
{
	SetFocusOnNode(InNode);
}

void SRigMapperDefinitionGraphEditor::ClearFocus()
{
	ClearFocusMode();
}

TArray<FString> SRigMapperDefinitionGraphEditor::GetFocusedNodeNames() const
{
	TArray<FString> Names;
	if (!bFocusMode || !GraphObj || !GraphObj->Nodes.Contains(FocusRoot) || !IsValid(FocusRoot))
	{
		return Names;
	}
	// Followed now rather than read from FocusedNodes, which a link edit leaves stale until the next tick.
	const TArray<URigMapperDefinitionEditorGraphNode*> Chain = CollectFocusChain(FocusRoot);
	Names.Reserve(Chain.Num());
	for (const URigMapperDefinitionEditorGraphNode* Node : Chain)
	{
		// Membership compares addresses only and must come first: a node the graph still holds is alive, and
		// only then is it safe to dereference.
		if (GraphObj && GraphObj->Nodes.Contains(Node) && IsValid(Node))
		{
			// Case-sensitive, unlike AddUnique: a feature and an output may have names differing only by case.
			const bool bListed = Names.ContainsByPredicate([Node](const FString& InName)
			{
				return InName.Equals(Node->NodeName, ESearchCase::CaseSensitive);
			});
			if (!bListed)
			{
				Names.Add(Node->NodeName);
			}
		}
	}
	Names.Sort([](const FString& InA, const FString& InB)
	{
		return InA.Compare(InB, ESearchCase::CaseSensitive) < 0;
	});
	return Names;
}

void SRigMapperDefinitionGraphEditor::CaptureKeyboard()
{
#if WITH_EDITOR
	FTimerHandle TimerHandle;
	GEditor->GetTimerManager()->SetTimer(TimerHandle, [WeakGraphEditor = GraphEditor.ToWeakPtr()]()
		{
			if (WeakGraphEditor.IsValid())
			{
				SGraphPanel* GraphPanel = WeakGraphEditor.Pin()->GetGraphPanel();
				if (GraphPanel)
				{
					FWidgetPath SlatePath;
					if (FSlateApplication::Get().GeneratePathToWidgetUnchecked(GraphPanel->AsShared(), SlatePath))
					{
						FSlateApplication::Get().SetKeyboardFocus(SlatePath, EFocusCause::SetDirectly);
					}
					else
					{
						WeakGraphEditor.Pin()->CaptureKeyboard();
					}
				}
			}
		}, 0.01f, false);
#endif
}

void SRigMapperDefinitionGraphEditor::ZoomToFitNodes(const TArray<URigMapperDefinitionEditorGraphNode*>& SelectedNodes) const
{
	if (GraphObj->NeedsRefreshLayout())
	{
		return;
	}
	if (!bFocusLinkedNodes)
	{
		GraphEditor->ZoomToFit(true);
	}
	else
	{
		if (!SelectedNodes.IsEmpty() && !GraphEditor->GetGraphPanel()->HasDeferredZoomDestination())
		{
			FVector2D MinCorner(MAX_FLT, MAX_FLT);
			FVector2D MaxCorner(-MAX_FLT, -MAX_FLT);

			const FVector2D MaxLinkedNodeOffset(600, 400);
			
			for (UObject* Obj : SelectedNodes)
			{
				URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(Obj);

				FVector2D NodeTopLeft;
				FVector2D NodeBottomRight;
				Node->GetRect(NodeTopLeft, NodeBottomRight);
				
				TArray<URigMapperDefinitionEditorGraphNode*> LinkedNodes = { Node };
				GetAllLinkedNodes(Node, LinkedNodes, true);
				GetAllLinkedNodes(Node, LinkedNodes, false);

				for (URigMapperDefinitionEditorGraphNode* LinkedNode : LinkedNodes)
				{
					FVector2D LinkedNodeTopLeft;
					FVector2D LinkedNodeBottomRight;
					LinkedNode->GetRect(LinkedNodeTopLeft, LinkedNodeBottomRight);
					
					MinCorner.X = FMath::Min(MinCorner.X, FMath::Max(LinkedNodeTopLeft.X, NodeTopLeft.X - MaxLinkedNodeOffset.X));
					MinCorner.Y = FMath::Min(MinCorner.Y, FMath::Max(LinkedNodeTopLeft.Y, NodeTopLeft.Y - MaxLinkedNodeOffset.Y));
					MaxCorner.X = FMath::Max(MaxCorner.X, FMath::Min(LinkedNodeBottomRight.X, NodeBottomRight.X + MaxLinkedNodeOffset.X));
					MaxCorner.Y = FMath::Max(MaxCorner.Y, FMath::Min(LinkedNodeBottomRight.Y, NodeBottomRight.Y + MaxLinkedNodeOffset.Y));			
				}
			}
			GraphEditor->GetGraphPanel()->JumpToRect(MinCorner, MaxCorner);
		}
	}
}

void SRigMapperDefinitionGraphEditor::GetAllLinkedNodes(const URigMapperDefinitionEditorGraphNode* BaseNode, TArray<URigMapperDefinitionEditorGraphNode*>& LinkedNodes, bool bDescend)
{
	
	TArray<UEdGraphPin*> Pins;
	if (bDescend)
	{
		Pins = BaseNode->GetInputPins();
	}
	else
	{
		Pins = { BaseNode->GetOutputPin() };
	}
	
	for (const UEdGraphPin* PinA : Pins)
	{
		if (PinA)
		{
			for (const UEdGraphPin* PinB : PinA->LinkedTo)
			{
				if (PinB)
				{
					URigMapperDefinitionEditorGraphNode* LinkedNode = Cast<URigMapperDefinitionEditorGraphNode>(PinB->GetOwningNode());

					if (LinkedNode && !LinkedNodes.Contains(LinkedNode))
					{
						LinkedNodes.Add(LinkedNode);
						GetAllLinkedNodes(LinkedNode, LinkedNodes, bDescend);
					}
				}
			}
		}
	}
}

void SRigMapperDefinitionGraphEditor::HandleSelectionChanged(const TSet<UObject*>& Nodes)
{
	if (!bSelectingNodes)
	{
		bSelectingNodes = true;
		
		if (OnSelectionChanged.IsBound())
		{
			OnSelectionChanged.Execute(Nodes);
		}
		
		bSelectingNodes = false;
	}
}

FReply SRigMapperDefinitionGraphEditor::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	return UICommandList->ProcessCommandBindings(InKeyEvent) ? FReply::Handled() : FReply::Unhandled();
}

void SRigMapperDefinitionGraphEditor::BindCommands()
{
	// This should not be called twice on the same instance
	check(!UICommandList.IsValid());

	UICommandList = MakeShareable(new FUICommandList);

	FUICommandList& CommandList = *UICommandList;

	// ...and bind them all
	CommandList.MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &SRigMapperDefinitionGraphEditor::OnDeleteSelectedNodes),
		FCanExecuteAction::CreateSP(this, &SRigMapperDefinitionGraphEditor::CanDeleteNodes));

	CommandList.MapAction(
		FRigMapperGraphCommands::Get().FocusConnectedNodes,
		FExecuteAction::CreateSP(this, &SRigMapperDefinitionGraphEditor::OnToggleFocusMode),
		FCanExecuteAction());

	CommandList.MapAction(
		FRigMapperGraphCommands::Get().CreateComment,
		FExecuteAction::CreateSP(this, &SRigMapperDefinitionGraphEditor::OnCreateComment),
		FCanExecuteAction());
}

void SRigMapperDefinitionGraphEditor::OnDeleteSelectedNodes()
{
	UEdGraph* CurrentGraph = GraphEditor->GetCurrentGraph();
	if (!CurrentGraph)
	{
		return;
	}

	const FGraphPanelSelectionSet& Selection = GraphEditor->GetSelectedNodes();
	TSharedPtr<FScopedTransaction> Transaction = MakeShared<FScopedTransaction>(FGenericCommands::Get().Delete->GetDescription());

	TArray<UEdGraphNode*> NodesToDelete;
	NodesToDelete.Reserve(Selection.Num());

	for (UObject* Obj : Selection)
	{
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(Obj))
		{
			NodesToDelete.Add(Node);
		}
	}

	if (URigMapperDefinitionEditorGraph* RigMapperGraph = Cast<URigMapperDefinitionEditorGraph>(CurrentGraph))
	{
		RigMapperGraph->RemoveNodes(NodesToDelete);
	}
	GraphEditor->ClearSelectionSet();
}

bool SRigMapperDefinitionGraphEditor::CanDeleteNodes()
{
	return true;
}

void SRigMapperDefinitionGraphEditor::SetFocusOnNode(URigMapperDefinitionEditorGraphNode* InNode)
{
	bFocusMode = true;
	FocusRoot = InNode;
	GraphEditor->ClearSelectionSet();

	// Collect selected node and nodes connected to it
	const TArray<URigMapperDefinitionEditorGraphNode*> LinkedNodes = CollectFocusChain(InNode);
	FocusedNodes = TSet<URigMapperDefinitionEditorGraphNode*>(LinkedNodes);
	for (URigMapperDefinitionEditorGraphNode* LinkedNode : LinkedNodes)
	{
		GraphEditor->SetNodeSelection(LinkedNode, true);
	}

	// Zoom on selected nodes
	if (!LinkedNodes.IsEmpty() && !GraphEditor->GetGraphPanel()->HasDeferredZoomDestination())
	{
		FVector2D MinCorner(MAX_FLT, MAX_FLT);
		FVector2D MaxCorner(-MAX_FLT, -MAX_FLT);
		FVector2D NodeTopLeft;
		FVector2D NodeBottomRight;
		for (URigMapperDefinitionEditorGraphNode* LinkedNode : LinkedNodes)
		{
			LinkedNode->GetRect(NodeTopLeft, NodeBottomRight);

			MinCorner.X = FMath::Min(MinCorner.X, NodeTopLeft.X);
			MinCorner.Y = FMath::Min(MinCorner.Y, NodeTopLeft.Y);
			MaxCorner.X = FMath::Max(MaxCorner.X, NodeBottomRight.X);
			MaxCorner.Y = FMath::Max(MaxCorner.Y, NodeBottomRight.Y);
		}
		GraphEditor->GetGraphPanel()->JumpToRect(MinCorner, MaxCorner);
	}

	// Apply opacity
	ApplyFocusOpacity();
}

void SRigMapperDefinitionGraphEditor::ClearFocusMode()
{
	if (!bFocusMode) return;

	bFocusMode = false;
	FocusRoot = nullptr;
	FocusedNodes.Reset();

	// Restore all nodes to full opacity
	SGraphPanel* Panel = GraphEditor->GetGraphPanel();
	for (UEdGraphNode* Node : GraphObj->Nodes)
	{
		TSharedPtr<SGraphNode> Widget = Panel->GetNodeWidgetFromGuid(Node->NodeGuid);
		if (Widget.IsValid())
		{
			Widget->SetRenderOpacity(1.0f);
		}
	}
}

void SRigMapperDefinitionGraphEditor::HandleGraphStructureUpdated()
{
	if (!bFocusMode || !GraphObj)
	{
		return;
	}
	// A rebuild recreates every node and an undo or deletion can remove the focused one, leaving no chain to
	// follow, so the focus ends. Membership compares addresses only and comes before any dereference.
	if (!GraphObj->Nodes.Contains(FocusRoot) || !IsValid(FocusRoot))
	{
		ClearFocusMode();
		return;
	}
	// Links may have changed: follow them again from the focused node, without moving the view or selection.
	// Opacity is applied even to an unchanged chain, so nodes added outside it are dimmed as well.
	FocusedNodes = TSet<URigMapperDefinitionEditorGraphNode*>(CollectFocusChain(FocusRoot));
	ApplyFocusOpacity();
}

TArray<URigMapperDefinitionEditorGraphNode*> SRigMapperDefinitionGraphEditor::CollectFocusChain(URigMapperDefinitionEditorGraphNode* InRoot)
{
	// As GetAllLinkedNodes follows them, downstream through input pins then upstream through output pins, sharing
	// one visited set; iterative with a set, as it runs on every change to a focused graph.
	TArray<URigMapperDefinitionEditorGraphNode*> LinkedNodes = { InRoot };
	TSet<URigMapperDefinitionEditorGraphNode*> Visited = { InRoot };
	for (const bool bDescend : { true, false })
	{
		TArray<URigMapperDefinitionEditorGraphNode*> Pending = { InRoot };
		while (!Pending.IsEmpty())
		{
			const URigMapperDefinitionEditorGraphNode* Node = Pending.Pop(EAllowShrinking::No);
			const TArray<UEdGraphPin*> Pins = bDescend ? Node->GetInputPins() : TArray<UEdGraphPin*>({ Node->GetOutputPin() });
			for (const UEdGraphPin* Pin : Pins)
			{
				if (!Pin)
				{
					continue;
				}
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					URigMapperDefinitionEditorGraphNode* LinkedNode = Linked ? Cast<URigMapperDefinitionEditorGraphNode>(Linked->GetOwningNode()) : nullptr;
					bool bAlreadyVisited = false;
					if (LinkedNode)
					{
						Visited.Add(LinkedNode, &bAlreadyVisited);
					}
					if (LinkedNode && !bAlreadyVisited)
					{
						LinkedNodes.Add(LinkedNode);
						Pending.Add(LinkedNode);
					}
				}
			}
		}
	}
	return LinkedNodes;
}

void SRigMapperDefinitionGraphEditor::ApplyFocusOpacity()
{
	SGraphPanel* Panel = GraphEditor->GetGraphPanel();
	for (UEdGraphNode* Node : GraphObj->Nodes)
	{
		if (URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node))
		{
			TSharedPtr<SGraphNode> Widget = Panel->GetNodeWidgetFromGuid(RigMapperNode->NodeGuid);
			if (Widget.IsValid())
			{
				Widget->SetRenderOpacity(FocusedNodes.Contains(RigMapperNode) ? 1.0f : 0.15f);
			}
		}
	}
}

void SRigMapperDefinitionGraphEditor::OnToggleFocusMode()
{
	if (bFocusMode)
	{
		ClearFocusMode();
		return;
	}

	// Get currently selected node
	const FGraphPanelSelectionSet& Selection = GraphEditor->GetSelectedNodes();
	for (UObject* Obj : Selection)
	{
		if (URigMapperDefinitionEditorGraphNode* Node =
			Cast<URigMapperDefinitionEditorGraphNode>(Obj))
		{
			SetFocusOnNode(Node);
			return;
		}
	}
}

void SRigMapperDefinitionGraphEditor::OnCreateComment()
{
	UEdGraph* CurrentGraph = GraphEditor->GetCurrentGraph();
	if (!CurrentGraph)
	{
		return;
	}

	const FGraphPanelSelectionSet& Selection = GraphEditor->GetSelectedNodes();
	TArray<UEdGraphNode*> SelectedNodes;
	SelectedNodes.Reserve(Selection.Num());
	for (UObject* Obj : Selection)
	{
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(Obj))
		{
			SelectedNodes.Add(Node);
		}
	}

	const FVector2D PasteLocation = GraphEditor->GetPasteLocation2f();
	URigMapperDefinitionEditorGraphSchema::CreateCommentNode(
		CurrentGraph,
		FVector2f(static_cast<float>(PasteLocation.X), static_cast<float>(PasteLocation.Y)),
		SelectedNodes,
		/*bSelectNewNode=*/true);
}

#undef LOCTEXT_NAMESPACE

END_SLATE_FUNCTION_BUILD_OPTIMIZATION
