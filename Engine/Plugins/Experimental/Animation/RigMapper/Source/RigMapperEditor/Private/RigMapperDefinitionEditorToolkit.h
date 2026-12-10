// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "RigMapperDefinition.h"

#include "Toolkits/AssetEditorToolkit.h"
#include "EditorUndoClient.h"

#define UE_API RIGMAPPEREDITOR_API

enum class ERigMapperFeatureType : uint8;
class URigMapperDefinitionEditorGraphNode;
class SRigMapperDefinitionStructureView;
class SRigMapperDefinitionGraphEditor;
class FRigMapperPoseAuthoringViewModel;
class FRigMapperPreviewScene;
class FRigMapperPreviewViewModel;
class SRigMapperPosePairsPanel;
class SRigMapperPreviewPanel;

/**
 * The toolkit for the URigMapperDefinition asset editor
 */
class FRigMapperDefinitionEditorToolkit : public FAssetEditorToolkit, 
	public FSelfRegisteringEditorUndoClient
{
public:
	UE_API void Initialize(URigMapperDefinition* InDefinition, EToolkitMode::Type InMode, TSharedPtr<IToolkitHost> InToolkitHost);

	//~ FAssetEditorToolkit Interface
	UE_API virtual void RegisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager) override;
	UE_API virtual void UnregisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager) override;
	UE_API virtual FName GetToolkitFName() const override;
	UE_API virtual FText GetBaseToolkitName() const override;
	UE_API virtual FString GetWorldCentricTabPrefix() const override;
	UE_API virtual FLinearColor GetWorldCentricTabColorScale() const override;
	UE_API virtual void SaveAsset_Execute() override;
	//~ FAssetEditorToolkit interface

	//~ FSelfRegisteringEditorUndoClient Interface
	UE_API virtual bool MatchesContext(const FTransactionContext& InContext, const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const override;
	UE_API void PostUndo(bool bSuccess) override;
	UE_API void PostRedo(bool bSuccess) override;
	//~ FSelfRegisteringEditorUndoClient Interface

	/** Shows a validation of the definition in the banner, tracked so resolving a sync conflict can clear it. */
	UE_API void ShowValidationResult(const FRigMapperValidationContext& InContext);

	TSharedPtr<SRigMapperDefinitionGraphEditor> GetGraphEditorWidget() const
	{
		return GraphEditor;
	}

	/** True while the editor graph holds changes that have not been applied to the definition (cleared on save). */
	UE_API bool HasUnappliedChanges() const;

	/**
	 * Open the live Preview tab, or bring it to front if it is already open.
	 *
	 * Public because the toolbar entry that invokes it is registered from FRigMapperEditorModule, whose
	 * tool-menu actions are statics and therefore cannot reach a per-editor-instance FTabManager. Exposing
	 * this one intent keeps the tab id itself private.
	 */
	UE_API void InvokePreviewTab();

	/**
	 * Open the Pose Pairs tab, or bring it to front if it is already open.
	 *
	 * Public for the same reason as InvokePreviewTab: the toolbar entry lives on FRigMapperEditorModule's
	 * statics and cannot reach a per-editor-instance FTabManager.
	 */
	UE_API void InvokePosePairsTab();

	/**
	 * Select named graph nodes in this editor, framing the result. Unknown names leave the
	 * selection unchanged. Empty InNames clears the selection.
	 */
	UE_API bool SelectNodesByName(const TArray<FString>& InNames, FString& OutError);

	/** Focus the named node and its connected chain. Unknown names leave the selection unchanged. */
	UE_API bool FocusNodeByName(const FString& InName, FString& OutError);

	/** Names of the selected nodes, also while the graph tab is closed and the Structure panel selects them. */
	UE_API TArray<FString> GetSelectedNodeNames() const;

	/** Whether focus mode is on and which nodes it shows. Fails only when the graph tab is not open. */
	UE_API bool GetFocusState(bool& bOutFocusMode, TArray<FString>& OutFocusedNames, FString& OutError) const;

	/** Leave focus mode. Fails only when the graph tab is not open. */
	UE_API bool ClearFocus(FString& OutError);

	/** The live Preview tab's model; valid from Initialize until the editor closes, whether or not the tab is shown. */
	TSharedPtr<FRigMapperPreviewViewModel> GetPreviewViewModel() const
	{
		return PreviewViewModel;
	}

	class FDetailsViewCustomization : public IDetailCustomization
	{
	public:
		/** Makes a new instance of this detail layout class for a specific detail view requesting it */
		static TSharedRef<IDetailCustomization> MakeInstance();

		FDetailsViewCustomization()
		{}

		// IDetailCustomization interface
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
	};

protected:
	virtual bool OnRequestClose(EAssetEditorCloseReason InCloseReason) override;
	void OnClose() override;
	
private:
	UE_API TSharedRef<SDockTab> SpawnGraphTab(const FSpawnTabArgs& SpawnTabArgs);
	UE_API TSharedRef<SDockTab> SpawnDetailsTab(const FSpawnTabArgs& SpawnTabArgs);
	UE_API TSharedRef<SDockTab> SpawnStructureTab(const FSpawnTabArgs& SpawnTabArgs);
	UE_API TSharedRef<SDockTab> SpawnPreviewTab(const FSpawnTabArgs& SpawnTabArgs);
	UE_API TSharedRef<SDockTab> SpawnPosePairsTab(const FSpawnTabArgs& SpawnTabArgs);

	/**
	 * GraphEditor while the graph tab is open, else null with OutError set. GraphEditor itself outlives a
	 * closed tab (save, undo and validation still reach it), so it alone does not mean the tab is shown.
	 */
	UE_API SRigMapperDefinitionGraphEditor* GetOpenGraphEditor(FString& OutError) const;

	UE_API bool HandleIsPropertyVisible(const FPropertyAndParent& PropertyAndParent);
	UE_API void HandleNodePropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent);
	UE_API void HandleGraphStructureUpdated();
	UE_API void HandleDefinitionDirtyStateChanged();
	UE_API void HandleGraphSelectionChanged(const TSet<UObject*>& Nodes);
	/** Deselects everything in the graph, Structure panel, Details view and preview together. */
	void ClearSelection();

	// Rebuilds graph, tree and preview after FRigMapperGraphPatchService edits this asset behind the
	// editor's back. Filters on the patched definition - the delegate is global to the module.
	UE_API void HandleDefinitionPatched(URigMapperDefinition* InPatchedDefinition);
	
	UE_API void HandleStructureSelectionChanged(ESelectInfo::Type SelectInfo, TArray<FString> SelectedInputs, TArray<FString> SelectedFeatures, TArray<FString> SelectedOutputs, TArray<FString> SelectedNullOutputs);

	// Converts a graph selection set into the preview's injection nodes. Comment nodes carry no feature
	// type and are dropped - selecting one alongside real nodes is normal, not an error.
	static TArray<struct FRigMapperInjectionNode> MakeInjectionNodes(const TSet<UObject*>& InNodes);

	// Bound to the preview view model so enabling isolate can read the CURRENT graph selection, rather
	// than only whatever the last selection-change event happened to push.
	TArray<struct FRigMapperInjectionNode> HandleRequestGraphSelection() const;

private:
	static UE_API const FName DefinitionEditorGraphTabId;
	static UE_API const FName DefinitionEditorStructureTabId;
	static UE_API const FName DefinitionEditorDetailsTabId;
	static UE_API const FName DefinitionEditorPreviewTabId;
	static UE_API const FName DefinitionEditorPosePairsTabId;

	static UE_API const TMap<FName, ERigMapperFeatureType> PropertyNameToNodeTypeMapping;
	
	TObjectPtr<URigMapperDefinition> Definition;

	TSharedPtr<SRigMapperDefinitionGraphEditor> GraphEditor;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SRigMapperDefinitionStructureView> StructureView;
	TSharedPtr<SDockTab> GraphTab;
	/**
	 * Set when the graph tab spawns, cleared when it closes. A tab moved to a sidebar stays open, as does one
	 * behind another tab: the graph is still live and one click from view.
	 */
	bool bGraphTabOpen = false;
	/**
	 * Content hash of the definition whose validation the banner shows. Applying the graph or resolving a sync conflict
	 * can replace that content; HandleDefinitionDirtyStateChanged then clears the result.
	 */
	TOptional<uint32> BannerValidatedContentHash;
	TWeakObjectPtr<URigMapperDefinitionEditorGraphNode> SelectedGraphNode;

	// The cross-rig live preview. Constructed alongside the graph in Initialize() so the Preview
	// tab can be spawned independently of tab-open order, and torn down explicitly in OnClose() rather
	// than left to destructor order against the scene's global tickable-object registration.
	TSharedPtr<FRigMapperPreviewScene> PreviewScene;
	TSharedPtr<FRigMapperPreviewViewModel> PreviewViewModel;
	TSharedPtr<SRigMapperPreviewPanel> PreviewPanel;

	// Lazy-created authoring session. Its poses and world are independent of Preview.
	TSharedPtr<FRigMapperPoseAuthoringViewModel> PosePairViewModel;
	TSharedPtr<SRigMapperPosePairsPanel> PosePairsPanel;

};

#undef UE_API
