// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorUndoClient.h"
#include "EditorViewportClient.h"
#include "Layers/CompositeLayerBase.h"
#include "Misc/Optional.h"
#include "UI/CompositeEditorPanelSettings.h"
#include "Widgets/SCompoundWidget.h"

class ICompositePassListOwner;
class FMenuBuilder;
class FUICommandList;
class SCompositePanelLayerTreeToolbar;
class ACompositeActor;
class UCompositePassBase;
class UMaterialParameterCollection;
template<typename T> class STreeView;

/**
 * A hierarchical view that displays all compositing actors and their rendering layers in the level
 */
class SCompositePanelLayerTree : public SCompoundWidget, public FEditorUndoClient
{
public:
	DECLARE_DELEGATE_OneParam(FOnSelectionChanged, const TArray<UObject*>&);
	DECLARE_DELEGATE(FOnLayerStateChanged);
	
private:
	/** Item that stores a composite actor and layer index to display in the layer tree view */
	struct FCompositeActorTreeItem
	{
		/** Composite actor whose layer is being displayed */
		TWeakObjectPtr<ACompositeActor> CompositeActor = nullptr;

		/** Index of the layer in the composite actor's CompositeLayers list. INDEX_NONE denotes an actor row. */
		int32 LayerIndex = INDEX_NONE;

		/** Index within the selected pass list. INDEX_NONE denotes a row without a pass. */
		int32 PassIndex = INDEX_NONE;

		/** Stable object identities survive array edits while a tree refresh is pending. */
		TWeakObjectPtr<UCompositeLayerBase> Layer;
		TWeakObjectPtr<UCompositePassBase> Pass;

		/** Plate media passes use a separate array from layer passes. */
		bool bMediaPass = false;
		/**
		 * Marks the "Media Passes" header row between a plate's layer passes and its media passes. Plates with any pass show it,
		 * so passes can be dropped into either list even when it's empty. It can't be selected or dragged.
		 */
		bool bIsMediaSeparator = false;

		/** Marks the "Layer Passes" header row above a plate's layer passes. Shown with the media header; it can't be selected or dragged */
		bool bIsLayerPassesHeader = false;

		TSharedPtr<ICompositePassListOwner> GetPassListOwner() const;
		FProperty* GetPassListProperty() const;
		UObject* GetObject() const;

		/** Child tree items of this tree item */
		TArray<TSharedPtr<FCompositeActorTreeItem>> Children;

		/** Indicates that this item is being filtered out by the active filter */
		bool bFilteredOut = false;

		/** Gets whether this tree item represents a composite actor */
		bool IsActorItem() const;

		/** Gets whether this tree item represents a composite layer */
		bool IsLayerItem() const;

		/** Gets whether this tree item represents a layer pass */
		bool IsPassItem() const;

		/** Gets whether this tree item is the "Media Passes" header between a plate's layer passes and media passes */
		bool IsMediaSeparatorItem() const;

		/** Gets whether this tree item is either of a plate's pass list header rows */
		bool IsPassListHeaderItem() const;

		/** Gets whether this tree item references a valid composite actor */
		bool HasValidCompositeActor() const;

		/**
		 * Gets whether the actor's layer slot at LayerIndex still holds this row's layer. True for an empty slot, whose layer is null,
		 * and for pass items, whose layer is the owning layer.
		 */
		bool HasValidCompositeLayer() const;

		/** Gets whether this tree item references a valid layer pass */
		bool HasValidCompositePass() const;

		/** Gets whether the pass list entry at PassIndex still holds this row's pass, which is null for an empty entry */
		bool IsCurrentPassSlot() const;

		/** Gets the composite layer this tree item references. For pass items this is the owning layer */
		UCompositeLayerBase* GetCompositeLayer() const;

		/** Gets the layer pass this tree item references */
		UCompositePassBase* GetCompositePass() const;
	};

	using FCompositeActorTreeItemPtr = TSharedPtr<FCompositeActorTreeItem>;
	
public:
	SLATE_BEGIN_ARGS(SCompositePanelLayerTree) { }
		SLATE_EVENT(FOnSelectionChanged, OnSelectionChanged)
		SLATE_EVENT(FOnLayerStateChanged, OnLayerStateChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual ~SCompositePanelLayerTree() override;

	// SWidget interface
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	// End of SWidget interface
	
	// FEditorUndoClient Interface
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	// End of FEditorUndoClient

	/** Selects the specified composite actors in the layer tree */
	void SelectCompositeActors(const TArray<TWeakObjectPtr<ACompositeActor>>& InCompositeActors);

	/**
	 * Selects and shows the specified composite actors, layers and passes: a search that hides any of them is cleared, so a
	 * selection made elsewhere (e.g. the Color Grading mixer) isn't dropped by the tree.
	 */
	void RevealObjects(const TArray<UObject*>& InObjects);

	/**
	 * Selects all matching composite actors, layers and passes in the tree from the specified list of objects.
	 * bRevealSelection expands the selected rows' parents; selection restored by a refresh passes false to keep collapsed rows collapsed.
	 */
	void SelectObjects(const TArray<UObject*>& InObjects, bool bRevealSelection = true);

	/** Gets a list of the currently selected composite actors and layers in the tree */
	TArray<UObject*> GetSelectedObjects();
	
	/** Computes the minimum height necessary to display the layer tree with all layers visible */
	float GetMinimumHeight() const;
	
private:	
	/** Binds commands and callbacks to the command list */
	void BindCommands();
	
	/** Fills the tree view with all composite actors found on the current level */
	void FillCompositeActorTree(bool bPreserveSelection = false);

	/** Fills the children of the composite actor tree item with tree items for each of the composite actor's layers */
	void FillCompositeActorTreeItem(FCompositeActorTreeItemPtr& InOutTreeItem);

	/** Refreshes the child tree elements for the specified composite actor */
	void RefreshCompositeActorLayers(ACompositeActor* InCompositeActor, bool bRefreshTree = true, bool bPreserveSelection = true);

	/** Selects the specified layers of a composite actor in the tree view */
	void SelectCompositeActorLayers(ACompositeActor* InCompositeActor, const TArray<int32>& InLayersToSelect);

	/** Selects the specified passes of a composite layer in the tree view */
	void SelectCompositeLayerPasses(UCompositeLayerBase* InLayer, const TArray<int32>& InPassesToSelect, bool bMediaPass = false);

	/** Refreshes the tree view and expands all tree view items */
	void RefreshAndExpandTreeView();

	/** Gets whether it is possible to add a layer based on active selection or lack thereof. */
	bool CanAddLayer() const;

	/** Gets whether the currently selected composite actor has a camera that can be piloted */
	bool CanPilotCamera() const;

	/** Gets whether camera actor of the currently selected composite actor is being piloted */
	bool IsPilotingCamera() const;

	/** Sets the piloted actor to the currently selected composite actor camera, or clears it if it is already being piloted */
	void OnPilotCameraToggled(bool bPilotCamera);

	/** Gets the currently active composite actor's camera, or nullptr if no active composite actor or no valid camera was found */
	AActor* GetActiveCompositeActorCamera() const;

	/** Starts piloting the specified camera actor */
	void PilotCamera(AActor* InCameraActorToPilot);

	/** Stops piloting the currently piloted camera actor */
	void StopPilotingCamera();

	/** Checks whether the current active composite actor's camera is still the actor being piloted, and if not, stops piloting */
	void VerifyActiveCompositeActorPiloting();

	/** Gets the currently selected composite mesh visualization mode from the editor settings. */
	ECompositeMeshVisualizationMode GetMeshVisualizationMode() const;

	/** Updates the editor settings with the new visualization mode and refreshes the MPC scalar immediately. */
	void SetMeshVisualizationMode(ECompositeMeshVisualizationMode InMode);

	/** Writes the effective visualization scalar to MPC_Composite if it differs from the last-written value. */
	void UpdateMeshVisualizationMPC();

	/** Gets the global active checkbox state. */
	ECheckBoxState GetGlobalActiveCheckState() const;

	/** Sets the Active flag for all currently filtered items in the tree view */
	void OnGlobalActiveCheckStateChanged(ECheckBoxState CheckBoxState);

	/** Gets the check state for the global enabled checkbox */
	ECheckBoxState GetGlobalEnabledCheckState() const;

	/** Sets the Enabled flag for all currently filtered items in the tree view */
	void OnGlobalEnabledCheckStateChanged(ECheckBoxState CheckBoxState);

	/** Callback that is raised when the selected items in the tree view change */
	void OnLayerSelectionChanged(FCompositeActorTreeItemPtr InTreeItem, ESelectInfo::Type SelectInfo);

	/** Invokes the OnSelectionChanged delegate with the appropriate selected layers */
	void InvokeLayerSelectionChanged();
	
	/** Callback that is raised when the tree view filter is changed, applies the new filter to the composite actor tree items */
	void OnFilterChanged();

	/** Gets the status text to display at the bottom of the tree view that shows the number of actors filtered and selected */
	FText GetFilterStatusText() const;

	/** Gets the color of the filter status text */
	FSlateColor GetFilterStatusTextColor() const;

	/** Creates the right click context menu for the tree view */
	TSharedPtr<SWidget> CreateTreeContextMenu();

	/** Adds a new composite actor to the level */
	void AddCompositeActor();

	/** Raised when a new layer is being added to the selected composite actor */
	void OnLayerAdded(const UClass* InLayerClass);

	/** Fills the context menu's Add Layer submenu with the same layer classes as the toolbar's Add menu */
	void FillAddLayerSubMenu(FMenuBuilder& InMenuBuilder);

	/** Fills the Add Pass submenu with an entry for each pass class that can be added to the anchor item's layer */
	void FillAddPassSubMenu(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem);
	void FillPassTypeMenu(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem);
	void FillToolbarAddPassMenu(FMenuBuilder& InMenuBuilder);

	/** Adds the Add Passes To Plate Layer section, choosing which list a plate row adds to. Only for plate layer rows; opens its own section */
	void FillPlatePassListSection(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem);

	/** Gets whether the specified pass class should be excluded from Add Pass menus targeting the anchor item's layer */
	bool ShouldFilterNewPassType(const UClass* InPassType, FCompositeActorTreeItemPtr InAnchorItem) const;

	/** Adds a new pass of the specified class to the anchor item's layer, inserting after the anchor pass when one is given */
	void AddPassToLayer(const UClass* InPassClass, FCompositeActorTreeItemPtr InAnchorItem);

	/** Gets the tree item new passes added from the toolbar should anchor to, resolved from the first selected item with a valid layer */
	FCompositeActorTreeItemPtr GetAddPassTargetItem() const;

	/** Gets the layer new passes added from the toolbar should target, or nullptr if the selection doesn't resolve to one */
	UCompositeLayerBase* GetAddPassTargetLayer() const;

	/** Gets whether the toolbar's Add menu should offer adding a pass based on the active selection */
	bool CanAddPassFromToolbar() const;


	/** Raised when a composite actor is made the composite actor */
	void OnCompositeActorActivated(const TStrongObjectPtr<ACompositeActor>& CompositeActor);
	
	/** Raised when the Solo button has been toggled on the specified layer tree item */
	FReply OnLayerSoloToggled(const FCompositeActorTreeItemPtr& InLayerTreeItem);

	/** Raised when a layer has been moved via a drag drop operation to the specified destination index */
	void OnLayerMoved(const FCompositeActorTreeItemPtr& InTreeItem, int32 InDestIndex);

	/**
	 * Raised when passes have been moved via a drag drop operation into the target item's pass list, as one transaction.
	 * InDestIndex is an index in the target list before any dragged pass is removed from it. Passes keep their tree order.
	 */
	void OnPassesMoved(const TArray<FCompositeActorTreeItemPtr>& InTreeItems, const FCompositeActorTreeItemPtr& InTargetItem, int32 InDestIndex);

	/**
	 * Gets whether moving the pass to the target layer is refused: undo and redo resolve a default subobject, or anything under
	 * one (e.g. a Blueprint-defined layer's passes), by path, which a move between layers changes, whether the pass leaves such a
	 * layer or joins one. Reordering within its list is fine.
	 */
	static bool IsCrossLayerMoveBlocked(const UCompositePassBase* InPass, const UCompositeLayerBase* InTargetLayer);

	/** Position of a selected empty layer slot or empty pass entry, which has no object to restore the selection by */
	struct FEmptySlotKey
	{
		TWeakObjectPtr<ACompositeActor> Actor;
		TWeakObjectPtr<UCompositeLayerBase> Layer;
		int32 LayerIndex = INDEX_NONE;
		int32 PassIndex = INDEX_NONE;
		bool bMediaPass = false;
	};

	/** Gets the selected empty layer slots and empty pass entries */
	TArray<FEmptySlotKey> GetSelectedEmptySlots() const;

	/** Adds the rows at the given empty-slot positions to the selection after a rebuild */
	void SelectEmptySlots(const TArray<FEmptySlotKey>& InKeys);

	/** Single-pass convenience for OnPassesMoved */
	void OnPassMoved(const FCompositeActorTreeItemPtr& InTreeItem, const FCompositeActorTreeItemPtr& InTargetItem, int32 InDestIndex)
	{
		OnPassesMoved({ InTreeItem }, InTargetItem, InDestIndex);
	}

	/**
	 * Gets the OnPassesMoved target for a drop on one of a plate's pass list headers. Dropping on the Layer Passes header inserts
	 * at the top of the layer passes. Dropping above the Media Passes header appends to the layer passes; dropping onto or below
	 * it inserts at the top of the media passes.
	 */
	static FCompositeActorTreeItemPtr MakeSeparatorDropTarget(const FCompositeActorTreeItemPtr& InSeparatorItem, bool bInAbove, int32& OutDestIndex);

	/**
	 * Gets the pass list a plate layer row adds or drops passes into, from the user's Add Plate Passes To setting.
	 * Any other row is returned unchanged.
	 */
	static FCompositeActorTreeItemPtr ResolveDefaultPassListTarget(const FCompositeActorTreeItemPtr& InItem);

	/**
	 * Gets the pass list a pass drop on a row goes to. A drop on an expanded plate row that shows pass list headers lands above
	 * the Layer Passes header, so it goes to the top of the layer passes; other rows use ResolveDefaultPassListTarget.
	 */
	static FCompositeActorTreeItemPtr ResolvePassDropTarget(const FCompositeActorTreeItemPtr& InItem, bool bInShowsChildren);

	/** Raised when a tree item is expanded or collapsed, tracking collapsed layer items so expansion survives tree rebuilds */
	void OnTreeItemExpansionChanged(FCompositeActorTreeItemPtr InTreeItem, bool bIsExpanded);

	/** Callbacks for any editor events that may necessitate updating the composite actors being displayed in the tree view */
	void OnActorAddedToLevel(AActor* Actor);
	void OnLevelActorListChanged();
	void OnActorRemovedFromLevel(AActor* Actor);
	void OnMapChange(uint32 MapFlags);
	void OnNewCurrentLevel();
	void OnLevelAdded(ULevel* InLevel, UWorld* InWorld);
	void OnLevelRemoved(ULevel* InLevel, UWorld* InWorld);
	void OnObjectReplaced(const TMap<UObject*, UObject*>& Tuples);
	void OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);

	/** Rebuilds the tree against the PIE world and remaps the actor selection to PIE counterparts (gated by Composite.Editor.ReflectPIEWorld). */
	void OnPostPIEStarted(bool bIsSimulating);

	/** Rebuilds the tree against the editor world and remaps the actor selection back to editor counterparts. */
	void OnEndPIE(bool bIsSimulating);

	/** Shared helper: capture selected composite actors, rebuild the tree, then reselect their counterparts in the new world. */
	void RebuildForWorldTransition(bool bToPIE);

	/** Pastes the specified clipboard passes into the layers targeted by the selected tree items */
	void PastePassesIntoSelectedItems(const TArray<UCompositePassBase*>& InPassesToPaste, const TArray<FCompositeActorTreeItemPtr>& InSelectedItems);

	/** Generic command callbacks to handle copy, cut, paste, delete, and rename */
	void CopySelectedItems();

	/** Copies the selected layers or passes to the clipboard, returning whether every one of them was copied */
	bool CopySelectedItemsToClipboard();
	bool CanCopySelectedItems();
	void CutSelectedItems();
	bool CanCutSelectedItems();
	void PasteSelectedItems();
	bool CanPasteSelectedItems();
	void DuplicateSelectedItems();
	bool CanDuplicateSelectedItems();
	void DeleteSelectedItems();
	bool CanDeleteSelectedItems();
	void RenameSelectedItem();
	bool CanRenameSelectedItem();
	void EnableSelectedItems();
	bool CanEnableSelectedItems();
	
private:
	/** Tree view widget that displays the level's composite actors and their layers */
	TSharedPtr<STreeView<FCompositeActorTreeItemPtr>> TreeView;

	/** A list of all tree items that can be displayed in the tree view */
	TArray<FCompositeActorTreeItemPtr> CompositeActorTreeItems;

	/** The actual list of tree items to display when a filter has been applied */
	TArray<FCompositeActorTreeItemPtr> FilteredCompositeActorTreeItems;
	
	/** Toolbar being displayed above the tree view */
	TSharedPtr<SCompositePanelLayerTreeToolbar> Toolbar;

	/** The root widget that contains all the footer content */
	TSharedPtr<SWidget> FooterContainer;
	
	/** The command list for commands related to the tree view */
	TSharedPtr<FUICommandList> CommandList;

	/** Raised when the selected tree items have changed */
	FOnSelectionChanged OnSelectionChanged;

	/** Raised when a layer's editable state has changed (e.g. Solo toggled) and the details panel should re-evaluate CanEditChange */
	FOnLayerStateChanged OnLayerStateChanged;

	/** Last active actor. */
	TWeakObjectPtr<ACompositeActor> LastActiveActor;

	/**
	 * Used to store last perspective camera transform before piloting (Actor Lock)
	 * Once piloting ends, this transform is re-applied to the camera.
	 */
	TOptional<FViewportCameraTransform> CachedPerspectiveCameraTransform;

	/** Cached field of view to re-apply once piloting ends. */
	TOptional<float> CachedViewFOV;

	/** Collapsed layers are tracked by object identity, so reordering does not transfer state to a sibling. */
	TSet<TWeakObjectPtr<UCompositeLayerBase>> CollapsedLayerItems;

	/** The tree's selection after the last selection change, used to find the row a click added */
	TSet<FCompositeActorTreeItemPtr> PreviousSelection;

	/** The row the mouse last went down on, which a click selection change is about */
	TWeakPtr<FCompositeActorTreeItem> LastPressedItem;

	/** When true, selection changes in the tree view will not invoke the SelectionChanged delegate */
	bool bSilenceSelectionChanges = false;

	/** Stores whether the active composite actor's camera is currently being piloted */
	bool bCachedIsPilotingCamera = false;

	/** Lazy-loaded reference to MPC_Composite used to publish the visualization scalar. */
	TWeakObjectPtr<UMaterialParameterCollection> CachedVisualizationMPC;

	/** World that LastWrittenMeshVisualization refers to; cache is invalidated when the editor world changes. */
	TWeakObjectPtr<UWorld> CachedVisualizationWorld;

	/** Last value written to the MPC scalar to avoid redundant per-tick updates. */
	TOptional<float> LastWrittenMeshVisualization;

	friend class FCompositePanelPassTreeTest;
	friend class FCompositePanelPassListsTest;
	friend class SCompositePanelLayerTreeItemRow;
	friend class SCompositePanelLayerTreeToolbar;
};
