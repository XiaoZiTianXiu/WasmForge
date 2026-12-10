// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyGraphView/SStateTreeHierarchyGraph.h"
#include "HierarchyGraphView/StateTreeHierarchyGraph.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphNode_State.h"
#include "StateTreeViewModel.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "StateTreeGraph"

namespace UE::StateTree::Editor::GraphView
{
	void SHierarchyGraph::Construct(const FArguments& InArgs, TNotNull<UHierarchyGraph*> InGraph)
	{
		Graph = InGraph;
		InGraph->RebuildNodes();

		// Subscribe to ViewModel changes
		ViewModel = InGraph->GetViewModel();
		if (ViewModel)
		{
			ViewModel->GetOnSelectionChanged().AddSP(this, &SHierarchyGraph::HandleViewModelSelectionChanged);
			ViewModel->GetOnStatesChanged().AddSP(this, &SHierarchyGraph::HandleViewModelStatesChanged);
			ViewModel->GetOnStateAdded().AddSP(this, &SHierarchyGraph::HandleViewModelStateAdded);
			ViewModel->GetOnStatesRemoved().AddSP(this, &SHierarchyGraph::HandleViewModelStatesRemoved);
			ViewModel->GetOnStatesMoved().AddSP(this, &SHierarchyGraph::HandleViewModelStatesMoved);
			ViewModel->GetOnAssetChanged().AddSP(this, &SHierarchyGraph::HandleViewModelAssetChanged);
		}

		// Setup graph editor events
		SGraphEditor::FGraphEditorEvents Events;
		Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &SHierarchyGraph::HandleGraphEditorSelectionChanged);

		// Create the graph editor widget
		GraphEditor = SNew(SGraphEditor)
			.IsEditable(true)
			.ShowGraphStateOverlay(false)
			.AllowConnectionSlicing(false)
			.GraphToEdit(InGraph)
			.GraphEvents(Events);

		ChildSlot
		[
			GraphEditor.ToSharedRef()
		];
	}

	SHierarchyGraph::~SHierarchyGraph()
	{
		if (ViewModel)
		{
			ViewModel->GetOnSelectionChanged().RemoveAll(this);
			ViewModel->GetOnStatesChanged().RemoveAll(this);
			ViewModel->GetOnStateAdded().RemoveAll(this);
			ViewModel->GetOnStatesRemoved().RemoveAll(this);
			ViewModel->GetOnStatesMoved().RemoveAll(this);
			ViewModel->GetOnAssetChanged().RemoveAll(this);
		}
	}

	void SHierarchyGraph::MarkGraphDirty()
	{
		bGraphDirty = true;
		if (!bRebuildTimerActive)
		{
			bRebuildTimerActive = true;
			RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SHierarchyGraph::HandleRebuildTimer));
		}
	}

	EActiveTimerReturnType SHierarchyGraph::HandleRebuildTimer(double InCurrentTime, float InDeltaTime)
	{
		bRebuildTimerActive = false;
		if (bGraphDirty)
		{
			bGraphDirty = false;
			RebuildGraph();
		}
		return EActiveTimerReturnType::Stop;
	}

	void SHierarchyGraph::RebuildGraph()
	{
		if (UHierarchyGraph* GraphPin = Graph.Get())
		{
			GraphPin->RebuildNodes();
		}

		// Refresh the graph editor
		GraphEditor->NotifyGraphChanged();
	}

	void SHierarchyGraph::HandleViewModelSelectionChanged(const TArray<TWeakObjectPtr<UStateTreeState>>& SelectedStates)
	{
		const UHierarchyGraph* GraphPtr = Graph.Get();
		if (bUpdatingSelection || GraphPtr == nullptr)
		{
			return;
		}

		TGuardValue<bool> Guard(bUpdatingSelection, true);

		FGraphPanelSelectionSet NewSelection;
		for (const TWeakObjectPtr<UStateTreeState>& State : SelectedStates)
		{
			if (UStateTreeState* StatePtr = State.Get())
			{
				if (UHierarchyGraphNode_State* Node = GraphPtr->GetNode(StatePtr->ID))
				{
					NewSelection.Add(Node);
				}
			}
		}

		GraphEditor->ClearSelectionSet();
		for (UObject* SelectedNode : NewSelection)
		{
			GraphEditor->SetNodeSelection(Cast<UEdGraphNode>(SelectedNode), true);
		}
	}

	void SHierarchyGraph::HandleViewModelStatesChanged(const TSet<UStateTreeState*>& InStates, const FPropertyChangedEvent& InPropertyChangedEvent)
	{
		MarkGraphDirty();
	}

	void SHierarchyGraph::HandleViewModelStateAdded(UStateTreeState* ParentState, UStateTreeState* NewState)
	{
		MarkGraphDirty();
	}

	void SHierarchyGraph::HandleViewModelStatesRemoved(const TSet<UStateTreeState*>& AffectedParents)
	{
		MarkGraphDirty();
	}

	void SHierarchyGraph::HandleViewModelStatesMoved(const TSet<UStateTreeState*>& AffectedParents, const TSet<UStateTreeState*>& MovedStates)
	{
		MarkGraphDirty();
	}

	void SHierarchyGraph::HandleViewModelAssetChanged()
	{
		MarkGraphDirty();
	}

	void SHierarchyGraph::HandleGraphEditorSelectionChanged(const FGraphPanelSelectionSet& NewSelection)
	{
		const UHierarchyGraph* GraphPtr = Graph.Get();
		if (bUpdatingSelection || ViewModel == nullptr || GraphPtr == nullptr)
		{
			return;
		}

		TGuardValue Guard(bUpdatingSelection, true);

		TArray<TWeakObjectPtr<UStateTreeState>> SelectedStates;
		for (UObject* SelectedNode : NewSelection)
		{
			if (UHierarchyGraphNode_State* GraphNode = Cast<UHierarchyGraphNode_State>(SelectedNode))
			{
				if (UStateTreeState* State = GraphPtr->GetState(GraphNode->StateID))
				{
					SelectedStates.Add(State);
				}
			}
		}

		ViewModel->SetSelection(SelectedStates);
	}
}

#undef LOCTEXT_NAMESPACE
