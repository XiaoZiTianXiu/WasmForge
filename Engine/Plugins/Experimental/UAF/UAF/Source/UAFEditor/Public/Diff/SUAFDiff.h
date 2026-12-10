// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DiffResults.h"
#include "Editor/RigVMDetailsViewWrapperObject.h"
#include "GraphEditor.h"
#include "IAssetTypeActions.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "AnimNextRigVMAsset.h"

#define UE_API UAFEDITOR_API

class FAsyncDetailViewDiff;
class FBlueprintDifferenceTreeEntry;
class FUICommandList;
class IDetailsView;
class SBorder;
class SDetailsSplitter;
class UAnimNextVariableEntry;
class UEdGraph;
class URigVMEdGraph;
class UUAFRigVMAsset;
class UUAFRigVMAssetEditorData;
template <typename ItemType> class STreeView;

/**
 * Side-by-side graph diff widget for UAF assets (UUAFSystem, UUAFAnimGraph, and any other
 * UUAFRigVMAsset). UAF is not a UBlueprint, so we can't use SBlueprintDiff directly. We reuse:
 *   - FGraphDiffControl for per-graph structural diffs
 *   - DiffUtils for per-object property diffs (variables, node properties)
 *   - DiffTreeView/FBlueprintDifferenceTreeEntry for the categorized left-strip tree
 *   - SDetailsSplitter + FAsyncDetailViewDiff for side-by-side details with row-highlighting
 *
 * Diff tree layout:
 *   Graphs > <EventGraphName> > <FDiffSingleResult and property diffs>
 *   Shared Variables > Variables > <variable value diffs>
 *   Shared Variables > Functions > <FunctionName> > <FDiffSingleResult and property diffs>
 *
 */
class SUAFDiff : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUAFDiff) {}
		SLATE_ARGUMENT(UUAFRigVMAsset*, AssetOld)
		SLATE_ARGUMENT(UUAFRigVMAsset*, AssetNew)
		SLATE_ARGUMENT(FRevisionInfo, OldRevision)
		SLATE_ARGUMENT(FRevisionInfo, NewRevision)
		SLATE_ARGUMENT(bool, ShowAssetNames)
	SLATE_END_ARGS()

	SUAFDiff() = default;
	virtual ~SUAFDiff() override = default;

	UE_API void Construct(const FArguments& InArgs);

	// Ticks our FAsyncDetailViewDiff so SDetailsSplitter highlighting actually fires.
	UE_API virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/**
	 * Runs the Next and Prev difference shortcuts.
	 * Slate bubbles unhandled key events from children such as the diff tree or a graph panel up to this widget.
	 * Returns Unhandled for keys without a binding, so they keep bubbling.
	 */
	UE_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	/**
	 * Returns the widget that should get keyboard focus when the diff window opens.
	 * SUAFDiff does not support keyboard focus itself, and the Next and Prev shortcuts only reach OnKeyDown when focus is inside it.
	 */
	UE_API TSharedRef<SWidget> GetWidgetToFocusOnOpen() const;

private:
	/** Per-side state: asset, current graph being displayed, graph editor. Details views live on SUAFDiff itself. */
	struct FUAFDiffPanel
	{
		FUAFDiffPanel() = default;

		void GeneratePanel(UEdGraph* Graph, TSharedPtr<TArray<FDiffSingleResult>> DiffResults);
		FText GetTitle() const;

		FGraphPanelSelectionSet GetSelectedNodes() const;

		TStrongObjectPtr<UUAFRigVMAsset> Asset;
		FRevisionInfo RevisionInfo;
		bool bShowAssetName = false;
		bool bIsLeftPanel = false;

		TSharedPtr<SBorder> GraphEditorBorder;
		TWeakPtr<SGraphEditor> GraphEditor;
		TWeakPtr<IDetailsView> DetailsView;
		TWeakPtr<SUAFDiff> OwningDiff;
	};

	// Tree assembly
	void BuildTreeEntries();
	TSharedPtr<FBlueprintDifferenceTreeEntry> BuildGraphsCategory(
		TArray<URigVMEdGraph*>& OldEventGraphs, TArray<URigVMEdGraph*>& NewEventGraphs);
	TSharedPtr<FBlueprintDifferenceTreeEntry> BuildSharedVariablesCategory();
	TSharedPtr<FBlueprintDifferenceTreeEntry> BuildVariablesSubCategory();
	TSharedPtr<FBlueprintDifferenceTreeEntry> BuildFunctionsSubCategory();
	TSharedPtr<FBlueprintDifferenceTreeEntry> BuildGraphSubCategoryFromPair(UEdGraph* OldGraph, UEdGraph* NewGraph, const FText& Label);

	TSharedRef<SWidget> GenerateDiffListWidget();
	void NextDiff();
	void PrevDiff();

	// Panel / navigation
	void EnsurePanelShowingGraph(FUAFDiffPanel& Panel, UEdGraph* Graph);
	SGraphEditor* GetGraphEditorForGraph(UEdGraph* Graph) const;
	void FocusGraphPair(UEdGraph* OldGraph, UEdGraph* NewGraph);
	void FocusDiffResult(const FDiffSingleResult& Result, UEdGraph* OldGraph, UEdGraph* NewGraph);
	void FocusVariablePair(UAnimNextVariableEntry* OldEntry, UAnimNextVariableEntry* NewEntry);

	// Details
	void ApplySelectionToDetailsView(
		const FGraphPanelSelectionSet& NewSelection,
		TWeakPtr<IDetailsView> TargetDetailsView,
		TStrongObjectPtr<URigVMDetailsViewWrapperObject>& OutActiveWrapper);

	// Helpers
	static TArray<URigVMEdGraph*> EnumerateEventGraphs(UUAFRigVMAssetEditorData* EditorData);
	static TArray<URigVMEdGraph*> EnumerateFunctionGraphs(UUAFRigVMAssetEditorData* EditorData);
	static TArray<UAnimNextVariableEntry*> EnumerateVariableEntries(UUAFRigVMAssetEditorData* EditorData);

	FUAFDiffPanel PanelOld;
	FUAFDiffPanel PanelNew;

	TSharedPtr<IDetailsView> LeftDetailsView;
	TSharedPtr<IDetailsView> RightDetailsView;
	TSharedPtr<FAsyncDetailViewDiff> DetailsDiff;
	TSharedPtr<SDetailsSplitter> DetailsSplitter;

	TStrongObjectPtr<URigVMDetailsViewWrapperObject> ActiveLeftWrapper;
	TStrongObjectPtr<URigVMDetailsViewWrapperObject> ActiveRightWrapper;

	/** Tree state */
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> RootEntries;
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> RealDifferences;
	TSharedPtr<STreeView<TSharedPtr<FBlueprintDifferenceTreeEntry>>> DiffTree;

	/** Shared FDiffSingleResult store — also feeds SGraphEditor::DiffResults for in-graph highlighting. */
	TSharedPtr<TArray<FDiffSingleResult>> FoundDiffs;
	TSharedPtr<FUICommandList> KeyCommands;
};

#undef UE_API