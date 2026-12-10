// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/ControlRigShowSchematicViewportOverride.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyTreeElementKey.h"
#include "Editor/Hierarchy/Models/ModularRigArrayConnectorBlankRowStore.h"
#include "Editor/Hierarchy/Widgets/SModularRigHierarchyTreeItem.h"
#include "Editor/Hierarchy/Widgets/SRigHierarchySearchableTreeView.h"
#include "Editor/Hierarchy/RigHierarchyTreePersistentStateDelegates.h"
#include "Framework/SlateDelegates.h"
#include "Misc/TextFilterExpressionEvaluator.h"
#include "ModularRig.h"
#include "UObject/GCObject.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"

class IRigVMEditorAssetInterface;
class SRigHierarchyTreeView;
class SRigHierarchyItem;
class FRigHierarchyTreeElement;
template <typename InInterfaceType> class TScriptInterface;

using FRigVMEditorAssetInterfacePtr = TScriptInterface<IRigVMEditorAssetInterface>;


namespace UE::ControlRigEditor { class FModularRigHierarchyViewModel; }

typedef STableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::FOnCanAcceptDrop FOnModularRigTreeCanAcceptDrop;
typedef STableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::FOnAcceptDrop FOnModularRigTreeAcceptDrop;

class SModularRigHierarchyTreeView 
	: public STreeView<TSharedPtr<FModularRigHierarchyTreeElement>>
	, public FGCObject
{
	using FControlRigShowSchematicViewportOverride = UE::ControlRigEditor::FControlRigShowSchematicViewportOverride;
	using FModularRigHierarchyViewModel = UE::ControlRigEditor::FModularRigHierarchyViewModel;
	using FOnRigHierarchyTreePersistentStateRestored = UE::ControlRigEditor::FOnRigHierarchyTreePersistentStateRestored;

public:

	static const FName Column_ModuleName;
	static const FName Column_Warnings;
	static const FName Column_Nativized;
	static const FName Column_Connector;
	static const FName Column_ModuleClass;
	static const FName Column_ModuleTags;

	SLATE_BEGIN_ARGS(SModularRigHierarchyTreeView)
		: _AutoScrollEnabled(false)
		, _FilterText()
	{}
		SLATE_ARGUMENT( TSharedPtr<SHeaderRow>, HeaderRow )
		SLATE_ARGUMENT(bool, AutoScrollEnabled)
		SLATE_ARGUMENT(FOnContextMenuOpening, OnContextMenuOpening)
		SLATE_ATTRIBUTE(FText, FilterText)
	SLATE_END_ARGS()

	virtual ~SModularRigHierarchyTreeView();

	/** 
	 * Constructs this widget 
	 * 
	 * @param InArgs			Slate Arguments
	 * @param ViewModel			The model for the Modular Rig Hierarchy View this tree resides in 
	 * @param InViewName		The name of this view to clearly identify it amongst other rig hierarchies in the control rig editor
	 */
	void Construct(const FArguments& InArgs, const TSharedRef<FModularRigHierarchyViewModel>& ViewModel, const FName& InViewName);

	/** Performs auto scroll */
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	bool bRequestRenameSelected = false;

	/** Save a snapshot of the internal map that tracks item expansion before tree reconstruction */
	UE_DEPRECATED(5.8, "Should not be used anymore. The tree uses the RigHierarchyTreePersistentStateStore to retain its state")
	void SaveAndClearSparseItemInfos()
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		// Only save the info if there is something to save (do not overwrite info with an empty map)
		if (!SparseItemInfos.IsEmpty())
		{
			OldSparseItemInfos = SparseItemInfos;
		}
		ClearExpandedItems();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	/** Restore the expansion infos map from the saved snapshot after tree reconstruction */
	UE_DEPRECATED(5.8, "Should not be used anymore. The tree uses the RigHierarchyTreePersistentStateStore to retain its state")
	void RestoreSparseItemInfos(TSharedPtr<FModularRigHierarchyTreeElement> ItemPtr)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		for (const auto& Pair : OldSparseItemInfos)
		{
			if (Pair.Key->GetKey() == ItemPtr->GetKey())
			{
				// the SparseItemInfos now reference the new element, but keep the same expansion state
				SparseItemInfos.Add(ItemPtr, Pair.Value);
				break;
			}
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	TSharedPtr<FModularRigHierarchyTreeElement> FindElement(const FModularRigHierarchyTreeElementKey& InElementKey);
	static TSharedPtr<FModularRigHierarchyTreeElement> FindElement(const FModularRigHierarchyTreeElementKey& InElementKey, TSharedPtr<FModularRigHierarchyTreeElement> CurrentItem);
	bool AddElement(const FModularRigHierarchyTreeElementKey& InKey, const FModularRigHierarchyTreeElementKey& InParentKey = FModularRigHierarchyTreeElementKey(), bool bApplyFilterText = true);
	bool AddElement(const FRigModuleInstance* InElement, bool bApplyFilterText);
	void AddSpacerElement();
	bool ReparentElement(const FModularRigHierarchyTreeElementKey& InKey, const FModularRigHierarchyTreeElementKey& InParentKey);
	void RefreshTreeView(const bool bRebuildContent = true, const FOnRigHierarchyTreePersistentStateRestored& OnStateRestored = FOnRigHierarchyTreePersistentStateRestored());
	TSharedRef<ITableRow> MakeTableRowWidget(TSharedPtr<FModularRigHierarchyTreeElement> InItem, const TSharedRef<STableViewBase>& OwnerTable, bool bPinned);
	void HandleGetChildrenForTree(TSharedPtr<FModularRigHierarchyTreeElement> InItem, TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& OutChildren);

	TArray<FName> GetSelectedModuleNames() const;
	void SetSelection(const TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& InSelection, const ESelectInfo::Type SelectInfo);
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& GetRootElements() const { return RootElements; }

	/** Given a position, return the item under that position. If nothing is there, return null. */
	const TSharedPtr<FModularRigHierarchyTreeElement>* FindItemAtPosition(FVector2D InScreenSpacePosition) const;

	/** Begins a drag of the currently selected modules */
	FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);

	/** Returns the permitted drop zone for a module or module-asset drag over the given item */
	TOptional<EItemDropZone> OnCanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FModularRigHierarchyTreeElement> TargetItem);

	/** Applies a module reparent or a module-asset add for a drop on the given item */
	FReply OnAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FModularRigHierarchyTreeElement> TargetItem);

	/** Resolves this connector to the given targets under one transaction, or disconnects it when empty */
	void ResolveConnectorTargets(const FRigElementKey& InConnectorKey, const TArray<FRigElementKey>& InTargets);

	/**
	 * Commits InNewTarget to the array-connector entry shown at InDisplayIndex, then re-resolves the connector.
	 * A pending (empty) row inserts the target at its position and becomes resolved. A resolved row is edited
	 * in place. Returns true if the pick changed the model, false for an invalid or unchanged pick.
	 */
	bool SetArrayConnectorTarget(const FRigElementKey& InConnectorKey, const  int32 InDisplayIndex, const FRigElementKey& InNewTarget);

	/** Inserts a new empty (pending) entry row at InDisplayIndex, pushing the rows at or after it down */
	void InsertArrayConnectorTarget(const FRigElementKey& InConnectorKey, const  int32 InDisplayIndex);

	/** Removes the entry at InDisplayIndex. A resolved entry is dropped from the model, and an empty (pending) row is discarded */
	void RemoveArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex);

	/** Duplicates the resolved entry at InDisplayIndex into the next position */
	void DuplicateArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex);

	/** Clears the committed target of the resolved entry at InDisplayIndex, leaving an empty (pending) row to re-pick */
	void ClearArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex);

	/** Empties the whole array connector, dropping every committed target and every empty (pending) row */
	void ClearArrayConnector(const FRigElementKey& InConnectorKey);

	/**
	 * Adds a pending (UI-only) empty entry row at the tail of an array connector and refreshes the tree.
	 * The empty row shows an unset connector picker. The model is only touched once the user picks a target.
	 */
	void AddPendingArrayConnectorRow(const FRigElementKey& InConnectorKey);

	/** Rebuilds the tree after another view changed the blank rows this one also shows. */
	void OnArrayConnectorBlankRowsChanged();

	/** Returns the number of pending empty entry rows currently shown for an array connector. */
	int32 GetPendingArrayConnectorRowCount(const FRigElementKey& InConnectorKey) const;

	/** Whether the given display-row ordinal is a pending (unset) row rather than a resolved target row. */
	bool IsPendingArrayConnectorRow(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex) const;

	/**
	 * Maps a display-row ordinal to its index in the connector's committed target array. The index is the
	 * number of resolved rows before it. Valid both as a resolved row's edit index and a pending row's
	 * insertion index.
	 */
	int32 GetArrayConnectorRowTargetIndex(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex) const;
	
	//~ Begin FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject interface

private:
	/** Returns the connector's committed targets from the model, or empty if the rig is unavailable */
	TArray<FRigElementKey> GetConnectorTargets(const FRigElementKey& InConnectorKey) const;

	/** Called when the tree selection changed */
	void OnSelectionChanged(TSharedPtr<FModularRigHierarchyTreeElement> Selection, ESelectInfo::Type SelectInfo);

	/** Called when the modular rig controller was modified */
	void OnModularRigControllerModified(EModularRigNotification Notif, const FRigModuleReference* Module);

	/** Called after modular rigs were compiled */
	void OnPostCompileModularRigs(FRigVMEditorAssetInterfacePtr InBlueprint);

	/** Called when the user shift clicks the expand button, so children are expanded/collapsed along with their parent */
	void SetExpansionRecursive(TSharedPtr<FModularRigHierarchyTreeElement> InItem, bool bShouldBeExpanded);

	/** A temporary snapshot of the SparseItemInfos in STreeView, used during RefreshTreeView() */
	UE_DEPRECATED(5.8, "Use RigHierarchyTreePersistentStateStore to retain the tree state")
	TSparseItemMap OldSparseItemInfos;

	/** View model for the Modular Rig Hierchy view that draws this tree */
	TWeakPtr<FModularRigHierarchyViewModel> WeakViewModel;

	/** Backing array for tree view */
	TArray<TSharedPtr<FModularRigHierarchyTreeElement>> RootElements;
	
	/** A map for looking up items based on their key */
	TMap<FModularRigHierarchyTreeElementKey, TSharedPtr<FModularRigHierarchyTreeElement>> ElementMap;

	/** A map for looking up a parent based on their key */
	TMap<FModularRigHierarchyTreeElementKey, FModularRigHierarchyTreeElementKey> ParentMap;

	/** Stores blank rows while editing connector arrays. Owned by the editor, shared with the details panel. */
	TObjectPtr<UModularRigArrayConnectorBlankRowStore> ArrayConnectorBlankRowStore;
	FDelegateHandle BlankRowsChangedHandle;

	/** Guards the refresh a blank row change triggers against re-entering through another change. */
	bool bIsRefreshingForBlankRows = false;

	bool bAutoScrollEnabled = false;
	FVector2D LastMousePosition = FVector2D::ZeroVector;
	double TimeAtMousePosition = 0.0;

	TAttribute<FText> FilterText;

	FTextFilterExpressionEvaluator TextFilter = FTextFilterExpressionEvaluator(ETextFilterExpressionEvaluatorMode::BasicString);

	/** Overrides the per project per user schematic viewport visibility */
	FControlRigShowSchematicViewportOverride ShowSchematicViewportOverride;

	/** True while this treeview is selecting */
	bool bIsPerformingSelection = false;

	/** True when rebuild content is requested but not yet carried out */
	bool bRebuildContentRequested = false;

	/** The name of this view to clearly identify it amongst other rig hierarchies in the control rig editor */
	FName ViewName;

	friend class SModularRigHierarchy;
};

