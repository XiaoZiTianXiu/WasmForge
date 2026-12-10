// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Toolkits/IToolkitHost.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Editor/PropertyEditor/Public/PropertyEditorDelegates.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Views/STableViewBase.h"
#include "ProxyTable.h"
#include "EditorUndoClient.h"
#include "Misc/NotifyHook.h"
#include "StructUtils/PropertyBag.h"
#include "ProxyTableEditor.generated.h"

class SComboButton;
class SEditableText;
class IDetailsView;
class SInlineEditableTextBlock;

// Class used for chooser editor details customization
UCLASS()
class UProxyRowDetails : public UObject
{
	GENERATED_BODY()
public:
	// The visible content of the details panel — populated from the corresponding
	// FProxyEntry on selection change. The "FixedLayout, ShowOnlyInnerProperties" meta
	// makes the details view expose the bag's inner fields directly, which is what
	// gives multi-edit a shared property path across every selected row.
	UPROPERTY(EditAnywhere, Category="Properties", meta=(FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag Properties;

	UPROPERTY(EditAnywhere, Instanced, Category="Hidden")
	TObjectPtr<UProxyTable> ProxyTable;
	int32 Row = INDEX_NONE;

	// Looked up by name via meta=(GetAssetFilter="ResultAssetFilter") on FAssetChooser /
	// FSoftAssetChooser UPROPERTYs (ObjectChooser_Asset.h:24,42). Mirrors UChooserRowDetails's
	// equivalent. Scopes the asset picker to the type declared by the row's UProxyAsset.
	UFUNCTION()
	bool ResultAssetFilter(const FAssetData& AssetData);
};

namespace UE::ProxyTableEditor
{
	class FProxyTableEditor : public FAssetEditorToolkit, public FSelfRegisteringEditorUndoClient, public FNotifyHook
	{
	public:
		/** Delegate that, given an array of assets, returns an array of objects to use in the details view of an FSimpleAssetEditor */
		DECLARE_DELEGATE_RetVal_OneParam(TArray<UObject*>, FGetDetailsViewObjects, const TArray<UObject*>&);

		virtual void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
		virtual void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;


		/**
		* Edits the specified asset object
		*
		* @param	Mode					Asset editing mode for this editor (standalone or world-centric)
		* @param	InitToolkitHost			When Mode is WorldCentric, this is the level editor instance to spawn this editor within
		* @param	ObjectsToEdit			The object to edit
		* @param	GetDetailsViewObjects	If bound, a delegate to get the array of objects to use in the details view; uses ObjectsToEdit if not bound
		*/
		void InitEditor( const EToolkitMode::Type Mode, const TSharedPtr< class IToolkitHost >& InitToolkitHost, const TArray<UObject*>& ObjectsToEdit, FGetDetailsViewObjects GetDetailsViewObjects );

		/** Destructor */
		virtual ~FProxyTableEditor();

		/** IToolkit interface */
		virtual FName GetToolkitFName() const override;
		virtual FText GetBaseToolkitName() const override;
		virtual FText GetToolkitName() const override;
		virtual FText GetToolkitToolTipText() const override;
		virtual FString GetWorldCentricTabPrefix() const override;
		virtual FLinearColor GetWorldCentricTabColorScale() const override;
		virtual bool IsPrimaryEditor() const override { return true; }
		virtual bool IsSimpleAssetEditor() const override { return false; }
		
		/** FEditorUndoClient Interface */
		virtual void PostUndo(bool bSuccess) override;
		virtual void PostRedo(bool bSuccess) override;
		
		/** Begin FNotifyHook Interface */
		virtual void NotifyPreChange( FProperty* PropertyAboutToChange ) override;
		virtual void NotifyPostChange( const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged) override;

		UProxyTable* GetProxyTable() { check(!EditingObjects.IsEmpty()); return Cast<UProxyTable>(EditingObjects[0]); }
	
		/** Used to show or hide certain properties */
		void SetPropertyVisibilityDelegate(FIsPropertyVisible InVisibilityDelegate);
		/** Can be used to disable the details view making it read-only */
		void SetPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled InPropertyEditingDelegate);
	
		// Classifies what a FProxyTableRow represents in the tree view. Drives styling,
		// read-only gating, and which (if any) Override / Remove Override action applies.
		enum class ERowKind : uint8
		{
			LocalAddition,         // Own entry whose GUID does not match anything inherited
			InheritedReadOnly,     // Entry from an inherited table, not currently overridden locally
			InheritedOverridden,   // Inherited slot whose GUID matches an own entry — display points at the Own override
			InheritedHeader,       // "Inherited from <TableName>" parent row
			AddRowButton,          // Trailing "+ Add Row" pseudo-row
			GroupHeader,           // Collapsible group header for local rows
			InheritedGroupHeader,  // Read-only collapsible group header inside an inherited section
		};

		struct FProxyTableRow
		{
			FProxyTableRow(int32 InIndex, UProxyTable* InProxyTable, ERowKind InKind = ERowKind::LocalAddition) :
				ProxyTable(InProxyTable),
				RowIndex(InIndex),
				Kind(InKind)
			{
			}

			TWeakObjectPtr<UProxyTable> ProxyTable;
			int32 RowIndex;
			ERowKind Kind;

			// Only meaningful when Kind == InheritedOverridden. Identifies the inherited slot that
			// this override is shadowing — used for tooltip context and "what does Remove Override revert to?".
			TWeakObjectPtr<UProxyTable> InheritedSourceTable;
			int32 InheritedSourceIndex = INDEX_NONE;

			// Meaningful when Kind == GroupHeader or InheritedGroupHeader. Index into UProxyTable::Groups.
			int32 GroupIndex = INDEX_NONE;
			// Stable group identity for expansion state, selection restoration, and widget lookup.
			FGuid GroupId;
			// Cached group name for display and SameShape comparison.
			FString GroupName;

			TArray<TSharedPtr<FProxyTableRow>> Children;
		};

		void UpdateTableColumns();
		void UpdateTableRows(bool bForceRebuild = false);
		void DeleteSelectedRows();
		void DeleteSelectedRowsInternal();
		void ClearSelectedRows();
		void SelectRow(int RowIndex) { if (TableRows.IsValidIndex(RowIndex)) { SelectRow(TableRows[RowIndex]); } }
		void SelectRow(TSharedPtr<FProxyTableRow> Row);

		bool IsRowSelected(TSharedPtr<FProxyTableRow> Row) const;
		void SelectInsertedRange(int32 StartIndex, int32 Count);

		/**
		 * Selects rows whose underlying FProxyEntry GUID is in InGuids. Used to restore selection
		 * after UpdateTableRows() when overrides cause rows to render in non-contiguous positions
		 * (so SelectInsertedRange's "StartIndex + Count" assumption no longer holds).
		 */
		void SelectByGuids(TConstArrayView<FGuid> InGuids);

		/**
		 * Selects rows whose ProxyTable equals the editing table and RowIndex is in InOwnIndices.
		 * Used by drop / paste paths where the new entries have no stable GUID yet (e.g. fresh
		 * Local Additions with no Proxy assigned) — selection by GUID would fail.
		 */
		void SelectByOwnRowIndices(TConstArrayView<int32> InOwnIndices);

		/** Filters SelectedRows down to sorted unique row indices that belong to the table being edited. */
		TArray<int32> GetSelectedRowIndicesInCurrentTable() const;

		/** Rebuilds each SelectedRows entry's Properties bag from the underlying FProxyEntry and pushes them to the details view. */
		void RefreshRowSelectionDetails();

		// In-place override actions. Both walk SelectedRows, silently skip rows the action
		// doesn't apply to, and wrap all mutations in a single FScopedTransaction.
		void OverrideSelectedRows();
		void RemoveOverrideOnSelectedRows();
		bool CanOverrideSelection() const;
		bool CanRemoveOverrideSelection() const;

		// Group management. AddGroup, DeleteSelectedGroup, and RenameGroup wrap FScopedTransaction + Modify.
	// MoveRowsToGroup and RemoveRowsFromGroups are helpers that must be called within an existing transaction.
		void AddGroup();
		void DeleteSelectedGroup();
		void RenameGroup(int32 GroupIndex, const FString& NewName);
		void MoveRowsToGroup(TConstArrayView<FGuid> RowGuids, int32 TargetGroupIndex, int32 InsertPosition = INDEX_NONE);
		void RemoveRowsFromGroups(TConstArrayView<FGuid> RowGuids);
		/** Returns the GroupIndex of the first selected GroupHeader row, or INDEX_NONE. */
		int32 GetSelectedGroupIndex() const;
	private:
		// Walks an inherited table and appends its entries to the visible row list.
		// Inherited entries whose GUID matches an Own entry render in-place as InheritedOverridden
		// (display backed by EditingTable->Entries[OwnIndex]); others render as InheritedReadOnly.
		void AddInheritedRows(UProxyTable* InheritedTable, UProxyTable* EditingTable, const TMap<FGuid, int32>& OwnEntryByGuid, TFunctionRef<bool(const FProxyEntry&)> InPassesFilter);
		void SelectRootProperties();
		void RegisterToolbar();
		void BindCommands();

		// Clipboard
		void CopySelectedRows();
		bool HasSelectedRows() const;
		void PasteRows();
		bool CanPasteRows() const;
		void CutSelectedRows();
		void DuplicateSelectedRows();
	
		/** Create the properties tab and its content */
		TSharedRef<SDockTab> SpawnPropertiesTab( const FSpawnTabArgs& Args );
		/** Create the table tab and its content */
		TSharedRef<SDockTab> SpawnTableTab( const FSpawnTabArgs& Args );
		/** Create the asset browser tab and its content */
		TSharedRef<SDockTab> SpawnAssetBrowserTab( const FSpawnTabArgs& Args );
		/** Builds the embedded ContentBrowser asset picker widget. Re-invoked when Skeleton changes. */
		TSharedRef<SWidget> BuildAssetBrowserContent();
	
		TSharedRef<ITableRow> GenerateTableRow(TSharedPtr<FProxyTableRow> InItem, const TSharedRef<STableViewBase>& OwnerTable);
		void TreeViewExpansionChanged(TSharedPtr<FProxyTableEditor::FProxyTableRow> InItem, bool bShouldBeExpanded);

		/** Called when objects need to be swapped out for new versions, like after a blueprint recompile. */
		void OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap);
		void OnObjectTransacted(UObject* InObject, const FTransactionObjectEvent& InTransactionObjectEvent);

		/** Copies property bag values from RowDetails back to the underlying FProxyEntry. */
		void WriteBackRowDetailsToEntry(UProxyRowDetails* RowDetails);

		/** Details view */
		TSharedPtr< class IDetailsView > DetailsView;

		/** App Identifier. */
		static const FName ProxyEditorAppIdentifier;

		/**	The tab ids for all the tabs used */
		static const FName PropertiesTabId;
		static const FName TableTabId;
		static const FName AssetBrowserTabId;

		/** The objects open within this editor */
		TArray<UObject*> EditingObjects;

		TArray<TObjectPtr<UProxyRowDetails>> SelectedRows;

		TArray<TSharedPtr<FProxyTableRow>> MainTableRows;
		TArray<TSharedPtr<FProxyTableRow>> TableRows;
	
		TSharedPtr<SComboButton> CreateRowComboButton;
		
		TSharedPtr<SHeaderRow> HeaderRow;
		TSharedPtr<STreeView<TSharedPtr<FProxyTableRow>>> TableView;

		// Container that holds the embedded asset picker. We swap its content via SetContent
		// in NotifyPostChange when any of the AssetBrowserFilters property changes.
		TSharedPtr<class SBox> AssetBrowserContainer;

		// Cached clipboard state to avoid parsing the clipboard text every Slate tick
		// inside CanPasteRows() (which runs as an FCanExecuteAction delegate).
		mutable uint32 CachedClipboardHash = 0;
		mutable bool bCachedCanPaste = false;

		FString SearchText;

	public:
		TMap<UProxyTable*, bool> ImportedTablesExpansionState;
		TMap<FGuid, bool> GroupExpansionState;

		// Weak references to group name widgets for F2 rename support.
		TMap<FGuid, TWeakPtr<SInlineEditableTextBlock>> GroupNameWidgets;
		TSet<FProxyEntry> ReferencedProxyEntries;
		TSet<UProxyTable*> ReferencedProxyTables;

		TSharedPtr<SComboButton>& GetCreateRowComboButton() { return CreateRowComboButton; };

		/** The name given to all instances of this type of editor */
		static const FName ToolkitFName;

		static TSharedRef<FProxyTableEditor> CreateEditor( const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, UObject* ObjectToEdit, FGetDetailsViewObjects GetDetailsViewObjects = FGetDetailsViewObjects() );

		static TSharedRef<FProxyTableEditor> CreateEditor( const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, const TArray<UObject*>& ObjectsToEdit, FGetDetailsViewObjects GetDetailsViewObjects = FGetDetailsViewObjects() );

		static void RegisterWidgets();
	};
}
