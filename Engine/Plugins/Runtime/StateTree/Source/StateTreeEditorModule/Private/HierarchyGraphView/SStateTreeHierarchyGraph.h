// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWidget.h"
#include "EdGraph/EdGraph.h"
#include "GraphEditor.h"

class FStateTreeViewModel;
class FUICommandList;
class SGraphEditor;
class UStateTreeEditorData;
class UStateTreeState;

namespace UE::StateTree::Editor::GraphView
{
	class UHierarchyGraph;
	class UHierarchyGraphNode_State;

	class SHierarchyGraph : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SHierarchyGraph) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TNotNull<UHierarchyGraph*> Graph);
		virtual ~SHierarchyGraph();

	private:
		void RebuildGraph();
		void MarkGraphDirty();
		EActiveTimerReturnType HandleRebuildTimer(double InCurrentTime, float InDeltaTime);

		void ComputeLayout(const TConstArrayView<TObjectPtr<UHierarchyGraphNode_State>> RootNodes);
		float MeasureSubtreeWidth(TNotNull<const UStateTreeState*> State);
		void PlaceSubtree(TNotNull<const UStateTreeState*> State, float CenterX, float Y);

		void HandleViewModelSelectionChanged(const TArray<TWeakObjectPtr<UStateTreeState>>& SelectedStates);
		void HandleViewModelStatesChanged(const TSet<UStateTreeState*>& InStates, const FPropertyChangedEvent& InPropertyChangedEvent);
		void HandleViewModelStateAdded(UStateTreeState* ParentState, UStateTreeState* NewState);
		void HandleViewModelStatesRemoved(const TSet<UStateTreeState*>& AffectedParents);
		void HandleViewModelStatesMoved(const TSet<UStateTreeState*>& AffectedParents, const TSet<UStateTreeState*>& MovedStates);
		void HandleViewModelAssetChanged();
		void HandleGraphEditorSelectionChanged(const FGraphPanelSelectionSet& NewSelection);

	private:
		TSharedPtr<SGraphEditor> GraphEditor;
		TSharedPtr<FStateTreeViewModel> ViewModel;
		TWeakObjectPtr<UHierarchyGraph> Graph;

		bool bGraphDirty = false;
		bool bRebuildTimerActive = false;
		bool bUpdatingSelection = false;
	};
}
