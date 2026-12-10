// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Framework/Commands/UIAction.h"
#include "ILoreSourceControlBranchHistoryController.h"
#include "SSourceControlControls.h"

/** Forward declarations */
class IMenu;
class SButton;
class SToolTip;
class SLoreSourceControlBranchHistoryListRow;

/** Definitions */
namespace SLoreSourceControlBranchHistoryWidgetDefs
{
	const FName ColumnID_SequenceLabel("No.");
	const FName ColumnID_DetailsLabel("Details");

	const FName ColumnID_AssetFilterLabel("  ");
	const FName ColumnID_AssetNameLabel("Asset");
	const FName ColumnID_AssetStateLabel("State");

	const float SnapshotRow_ItemHeight = 26.f;
	const float AssetRow_ItemHeight = 29.f;
}

/** Identifies which state icon a Branch History snapshot row should display in its leftmost column. */
enum class EBranchHistoryStateIcon : uint8
{
	None,             // Revision ahead of the local snapshot on the local branch - nothing is drawn
	BranchPoint,      // Coloured circle overlaid with the branch glyph
	Conflicted,       // Local snapshot with unresolved conflicts
	CheckInAvailable, // Local snapshot with local changes ready to check in
	Rewound,          // Local snapshot the user has rewound to
	CheckCircle,      // Local snapshot, up to date - coloured circle overlaid with the check glyph
	RemoteHead,       // Head of a remote branch
	Skipped,          // Skipped revision
	Boundary,         // Boundary snapshot
	SequenceStart,    // First revision in the branch
	VerticalLine      // Ordinary in-line revision (default)
};

/** Widget: ListRow for Snapshot Assets list view */
class SLoreSourceControlSnapshotAssetsListRow : public STableRow<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlSnapshotAssetsListRow) {}

		SLATE_ARGUMENT(TSharedPtr<SLoreSourceControlBranchHistoryListRow>, Row);
		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchHistoryController>, Controller);
		SLATE_ARGUMENT(TSharedPtr<FLoreSourceControlBranchHistoryData>, HistoryItem)
		SLATE_ARGUMENT(TSharedPtr<FLoreSourceControlSnapshotAssetsData>, AssetItem)
		SLATE_ARGUMENT(TSharedPtr<SSourceControlControls>, SourceControlControls)

	SLATE_END_ARGS()

	using FTableRowArgs = typename STableRow<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>::FArguments;

	/** Construct function for this widget. */
	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView);

	virtual void GenerateRow(const TSharedRef<SHeaderRow>& InColumnHeaders);

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list row. */
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName);
	
private:
	/** Retrieves the appropriate icon to represent the asset state in the right column */
	const FSlateBrush* GetAssetStateIconForItem() const;

	FText GetToolTipTextForState() const;

	int32 GetNumConflictsRemaining() const;

	/** Focus icons */
	bool IsEnabledFocusViewport() const;
	bool IsEnabledFocusContentBrowser() const;
	bool IsEnabledFocusReferenceViewer() const;
	bool IsVisibleFocusViewport() const;
	bool IsVisibleFocusContentBrowser() const;
	bool IsVisibleFocusReferenceViewer() const;
	FReply OnClickedFocusViewport();
	FReply OnClickedFocusContentBrowser();
	FReply OnClickedFocusReferenceViewer();

	void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);
	void OnMouseLeave(const FPointerEvent& MouseEvent);

	void OnShowContextMenu(FExecuteAction SyncExecute, FCanExecuteAction SyncCanExecute, FExecuteAction ViewExecute, FCanExecuteAction ViewCanExecute);

	bool IsInLocalBranch() const;

	/** True while the owning row is a read-only listing, where the asset actions have nothing to act on */
	bool IsPreviewMode() const;

private:
	/** The snapshot row that owns the asset lists view */
	TWeakPtr<SLoreSourceControlBranchHistoryListRow> Row;

	/** The controller that drives the widget. */
	TSharedPtr<ILoreSourceControlBranchHistoryController> Controller;

	/** The history item associated with this row. */
	TSharedPtr<FLoreSourceControlBranchHistoryData> HistoryItem;

	/** The asset item associated with this row. */
	TSharedPtr<FLoreSourceControlSnapshotAssetsData> AssetItem;

	/** Reference to the SLoreSourceControlControls in the owning widget */
	TSharedPtr<SSourceControlControls> SourceControlControls;

	/** The widgets associated with this row. */
	TSharedPtr<SHorizontalBox> AssetRow;

	/** Styles */
	FButtonStyle FocusButtonStyle;

	/** Focus buttons */
	TSharedPtr<SButton> FocusButtonViewport;
	TSharedPtr<SButton> FocusButtonContentBrowser;
	TSharedPtr<SButton> FocusButtonReferenceViewer;

	/** Flags */
	bool bHovered = false;

	/** Context Menu */
	TSharedPtr<IMenu> FocusContextMenu;
};

/** Widget: ListRow for Snapshot list view */
class SLoreSourceControlBranchHistoryListRow : public STableRow<TSharedPtr<FLoreSourceControlBranchHistoryData>>
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchHistoryListRow)
		: _PreviewMode(false)
	{}

		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchHistoryController>, Controller)
		SLATE_ARGUMENT(TSharedPtr<FLoreSourceControlBranchHistoryData>, Item)
		SLATE_ARGUMENT(TSharedPtr<SSourceControlControls>, SourceControlControls)

		/** Renders the row as a read-only listing: no state icon, no actions and no text relating the revision to the local one */
		SLATE_ARGUMENT(bool, PreviewMode)

		/** Repository the item belongs to, taking precedence over the inspected one. Leave unset to use the inspected repository */
		SLATE_ARGUMENT(FString, RepositoryRootOverride)

	SLATE_END_ARGS()

	using FTableRowArgs = typename STableRow<TSharedPtr<FLoreSourceControlBranchHistoryData>>::FArguments;

	/** Construct function for this widget. */
	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView);

	/** Destructor */
	virtual ~SLoreSourceControlBranchHistoryListRow();

	virtual void GenerateRow(const TSharedRef<SHeaderRow>& InColumnHeaders);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	virtual bool IsItemExpanded() const override;

	virtual void ToggleExpansion() override;

	virtual int32 DoesItemHaveChildren() const;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Set hovered item */
	void SetItemHovered(TSharedPtr<FLoreSourceControlSnapshotAssetsData> InItem);

	/** Accessors */
	bool IsItemRewound() const;
	bool IsItemCompatible() const;
	bool IsItemOnLocalBranch() const;
	bool IsItemBranchPoint() const;
	bool IsItemSyncable() const;
	bool IsPreviewMode() const;

private:
	/** True while the panel is showing the history of the local branch */
	bool IsInspectingLocalBranch() const;

	/** True when the row's text should read as enabled rather than greyed out */
	bool IsItemTextEnabled() const;

	/** Classifies the snapshot state so the leftmost-column icons can toggle their visibility dynamically */
	EBranchHistoryStateIcon GetStateIconType() const;

	/** True when an older revision is drawn below this row, so the downward connector has something to join */
	bool HasOlderRevisionBelow() const;

	/** True when a newer revision is drawn above this row, so the upward connector has something to join */
	bool HasNewerRevisionAbove() const;

	/** Retrieves the appropriate icon color to represent the snapshot state in the leftmost column */
	const FSlateColor GetBranchColor() const;

	/** Retrieves the appropriate icon to represent the sync action associated with the snapshot */
	const FSlateBrush* GetSyncIconForItem() const;

	/** Retrieves the appropriate icon to represent the restore action associated with the snapshot */
	const FSlateBrush* GetRestoreIconForItem() const;

	/** Retrieves the appropriate icon to represent the copy action associated with the snapshot */
	const FSlateBrush* GetCopyIconForItem() const;

	/** Retrieves the appropriate tooltip text for the sync action associated with the snapshot */
	FText GetSyncToolTipForItem() const;

	/** Retrieves the appropriate tooltip text for the restore action associated with the revision */
	FText GetRestoreToolTipForItem() const;

	/** Retrieves the appropriate tooltip text for the copy action associated with the snapshot */
	FText GetCopyToolTipForItem() const;

	/** Retrieves the appropriate tooltip text for the display name associated with the snapshot */
	FText GetNameToolTipForItem() const;

	/** Retrieves the appropriate tooltip text for the message associated with the snapshot */
	FText GetMessageToolTipForItem() const;

	/** Retrieves the appropriate text for the revision message */
	FText GetMessageForItem() const;

	/** Retrieves the name of the user shown on the row: the branch creator for the branch point, the revision author otherwise */
	FString GetCreatorNameForItem() const;

	/** Retrieves the id of the user shown on the row: the branch creator for the branch point, the revision author otherwise */
	FString GetCreatorIdForItem() const;

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list row. */
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName);

	TSharedPtr<SWidget> GenerateSparseDetailsColumn();

	TSharedPtr<SWidget> GenerateExpandedDetailsColumn();

	TSharedPtr<SWidget> GetInformationLine();

	TSharedPtr<SToolTip> GetAffectedFilesToolTip();

	FString GetHumanReadableByteSize(uint64 InSize);

	/** Constructs the list view of the assets list */
	TSharedRef<SWidget> MakeAssetsListPanel();

	/** Constructs the throbber view, when an operation is busy */
	TSharedRef<SWidget> MakeThrobberView();

	void OnSourceControlSnapshotAssetsListMapChanged(const FString& InRepositoryRootChanged, const FString& InRevisionChanged);

	int32 GetNumConflictsRemaining() const;

private:
	EVisibility GetClientRewoundPillVisibility() const;

	TSharedRef<ITableRow> OnGenerateRowForList(TSharedPtr<FLoreSourceControlSnapshotAssetsData> InItem, const TSharedRef<STableViewBase>& OwnerTable);

	TSharedPtr<SWidget> OnGenerateContextMenu();

public:
	/** The controller that drives the widget. */
	TSharedPtr<ILoreSourceControlBranchHistoryController> Controller;

	/** The item associated with this row. */
	TSharedPtr<FLoreSourceControlBranchHistoryData> Item;

	/** Reference to the SLoreSourceControlControls in the owning widget */
	TSharedPtr<SSourceControlControls> SourceControlControls;

private:
	/** The widgets associated with this row. */
	TSharedPtr<SHorizontalBox> SnapshotRow;

	/** The hovered asset item (if any) */
	TSharedPtr<FLoreSourceControlSnapshotAssetsData> AssetItemHovered;

	/** The objects to display in the Assets List View */
	TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>> AssetItems;

	/** ListBox for displaying assets */
	TSharedPtr<SListView<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>> AssetsListView;

	/** State cache for the icon type that gets calculated once per frame */
	mutable EBranchHistoryStateIcon CachedStateIcon = EBranchHistoryStateIcon::None;
	mutable uint64 CachedStateIconFrame = MAX_uint64;

	/** State booleans */
	bool bExpanded = false;
	bool bPreviewMode = false;

	/** Repository the item belongs to, resolved once so it cannot shift if the panel starts inspecting another one */
	FString RepositoryRoot;

	/** Whether currently waiting for data to arrive */
	bool bPendingRefresh;
		
	/** Style to apply to unexpanded rows */
	FTableRowStyle UnexpandedRowStyle;
	
	/** Style to apply to expanded rows */
	FTableRowStyle ExpandedRowStyle;

	/** Handles */
	FDelegateHandle SnapshotAssetsListMapChangedDelegate;

	/** The state summary for the AssetItems */
	int32 NumAssetItemsModified = 0;
	int32 NumAssetItemsAdded = 0;
	int32 NumAssetItemsRemoved = 0;

	TSharedPtr<SVerticalBox> AssetsListLine;
};