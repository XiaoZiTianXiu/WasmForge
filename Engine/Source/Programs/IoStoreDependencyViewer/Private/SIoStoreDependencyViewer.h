// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IoStoreConfigHelpers.h"
#include "IoStoreLoader.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Views/SListView.h"
#include "IO/IoContainerId.h"
#include "IO/IoChunkId.h"

class ITableRow;
class SMultiLineEditableText;
class STableViewBase;
class STextBlock;
class SSearchBox;
class SCheckBox;
class SDependencyGraphPanel;
class SSearchSummaryPanel;
class FContainerLoadingProgress;
template <typename OptionType> class SComboBox;

/**
 * IoStore Dependency Viewer Widget
 * Loads and displays IoStore container files (.utoc, .uondemandtoc).
 * Thin Slate consumer of FIoStoreLoader — widget owns UI state, loader owns data + loading ops.
 */
class SIoStoreDependencyViewer : public SCompoundWidget
{
	friend class FIoStoreScriptRunner;

public:
	SLATE_BEGIN_ARGS(SIoStoreDependencyViewer) {}
		SLATE_ARGUMENT(FString, InitialPath)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SIoStoreDependencyViewer();

	/** Load IoStore containers from a local directory (async). Shows progress dialog. */
	bool LoadFromDirectory(const FString& DirectoryPath);

	/** Access to the underlying loader */
	TSharedPtr<FIoStoreLoader> GetLoader() const { return Loader; }

	// ========================================================================
	// Async API driven by script runner / user button clicks
	// ========================================================================

	/** Start loading a cloud build. Returns true if started, false if another op is in progress. */
	bool BeginLoadCloudBuild(const IoStoreConfig::FCloudBuildConfig& Config);

	/** Start loading from a directory. */
	bool BeginLoadFromDirectory(const FString& DirectoryPath);

	/** Start exporting all assets to JSON. */
	bool BeginExportAssetsToJson(const FString& OutputPath);

	/** Start exporting deps to JSON. */
	bool BeginExportDepsToJson(const FString& OutputPath, const FString& RootPackage = FString(), int32 Depth = -1);

	/** Set search filter text (for script-based asset selection) */
	void SelectAsset(const FString& AssetName);

	/** Block until any in-flight background task completes. Call before destroying the widget. */
	void WaitForBackgroundTask();

	/** Check if an async operation (loading or exporting) is in progress. */
	bool IsOperationInProgress() const;

	/** Clears all data and UI state */
	void ClearAllData();

	/**
	 * Automation mode: auto-close the progress dialog after loading completes.
	 * Set true when driving the widget from FIoStoreScriptRunner.
	 */
	void SetAutoCloseProgressDialogs(bool bAutoClose) { bAutoCloseProgressDialogs = bAutoClose; }
	bool GetAutoCloseProgressDialogs() const { return bAutoCloseProgressDialogs; }

private:
	// Menu actions
	FReply OnLoadDirectoryClicked();
	FReply OnRefreshClicked();
	FReply OnClearClicked();
	FReply OnCloudDownloadClicked();
	FReply OnLoadCloudBuildClicked();

	// Asset list callbacks
	TSharedRef<ITableRow> OnGenerateRowForAssetList(TSharedPtr<FIoStoreAssetInfo> AssetInfo, const TSharedRef<STableViewBase>& OwnerTable);
	void OnAssetListSelectionChanged(TSharedPtr<FIoStoreAssetInfo> AssetInfo, ESelectInfo::Type SelectInfo);

	// Dependency list callbacks
	TSharedRef<ITableRow> OnGenerateRowForDependencyList(TSharedPtr<FAssetDependency> Dependency, const TSharedRef<STableViewBase>& OwnerTable);
	void OnDependencyListSelectionChanged(TSharedPtr<FAssetDependency> Dependency, ESelectInfo::Type SelectInfo);

	// Search
	void OnSearchTextChanged(const FText& InText);
	void OnSearchModeChanged(int32 NewMode);

	// Graph controls
	void OnDepthChanged(int32 NewDepth);
	int32 GetCurrentDepth() const { return CurrentTreeDepth; }
	void OnReferencerDepthChanged(int32 NewDepth);
	int32 GetCurrentReferencerDepth() const { return CurrentReferencerDepth; }
	FReply OnZoomToFitClicked();
	void OnGraphViewModeChanged(TSharedPtr<FString> NewMode, ESelectInfo::Type SelectInfo);
	TSharedRef<SWidget> OnGenerateGraphViewModeWidget(TSharedPtr<FString> InItem);
	FText GetCurrentGraphViewModeText() const;
	void OnGraphSearchTextChanged(const FText& InText);

	// UI update functions
	void UpdateAssetList();
	void UpdateAssetInfoPanel(TSharedPtr<FIoStoreAssetInfo> AssetInfo);
	void BuildDependencyGraph(TSharedPtr<FIoStoreAssetInfo> RootAsset);

	// Navigation
	FReply OnNavigateBackClicked();
	FReply OnNavigateForwardClicked();
	bool CanNavigateBack() const;
	bool CanNavigateForward() const;
	void NavigateToAsset(TSharedPtr<FIoStoreAssetInfo> Asset, bool bAddToHistory);

	// File menu
	void MakeFileMenu(FMenuBuilder& MenuBuilder);
	void OnExportAssetsJsonClicked();
	void OnExportDepsJsonClicked();
	void OnExportDepsSubgraphJsonClicked();

	// Async operation management
	void PollAsyncOperation();        // Called by active timer on main thread
	void FinalizeAsyncLoad();         // Called on main thread when background loading completes
	void FinalizeAsyncExport();       // Called on main thread when background export completes

	// Context menu handlers
	TSharedPtr<SWidget> OnReferencersContextMenuOpening();
	TSharedPtr<SWidget> OnHardDepsContextMenuOpening();
	TSharedPtr<SWidget> OnSoftDepsContextMenuOpening();
	void CopyReferencersToClipboard();
	void CopyHardDepsToClipboard();
	void CopySoftDepsToClipboard();

	/** Register the active timer that polls Loader->PollProgress() from the main thread. */
	void StartProgressPolling();

	// UI state
	TSharedPtr<SListView<TSharedPtr<FIoStoreAssetInfo>>> AssetListView;
	TSharedPtr<SSearchSummaryPanel> SearchSummaryPanel;
	TSharedPtr<SListView<TSharedPtr<FAssetDependency>>> HardDependenciesListView;
	TSharedPtr<SListView<TSharedPtr<FAssetDependency>>> SoftDependenciesListView;
	TSharedPtr<SListView<TSharedPtr<FAssetDependency>>> ReferencersListView;
	TSharedPtr<STextBlock> StatusText;
	TSharedPtr<SMultiLineEditableText> AssetInfoText;
	TSharedPtr<SDependencyGraphPanel> GraphPanel;
	TSharedPtr<SSearchBox> SearchBox;
	// Opt-in toggle so a query like "BR" doesn't accidentally pick up every
	// asset tagged BR_CORE when the user actually meant the filename.
	TSharedPtr<SCheckBox> SearchIncludeTagsCheckBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> GraphViewModeComboBox;
	TArray<TSharedPtr<FString>> GraphViewModeOptions;

	// Loader — owns all data and loading/export operations
	TSharedPtr<FIoStoreLoader> Loader;

	// UI-owned filtered views + selection state (widget's responsibility)
	TArray<TSharedPtr<FIoStoreAssetInfo>> FilteredAssets;
	TArray<TSharedPtr<FAssetDependency>> CurrentHardDependencies;
	TArray<TSharedPtr<FAssetDependency>> CurrentSoftDependencies;
	TArray<TSharedPtr<FAssetDependency>> CurrentReferencers;
	TSharedPtr<FIoStoreAssetInfo> CurrentSelectedAsset;

	// Navigation history for back/forward
	TArray<TSharedPtr<FIoStoreAssetInfo>> NavigationHistory;
	int32 NavigationHistoryIndex = -1;
	bool bIsNavigating = false;  // Prevent adding to history during navigation

	// Search state
	FString CurrentSearchText;
	int32 SearchMode = 0; // 0=Name, 1=ChunkId, 2=Tags
	bool bSearchIncludeTags = false;

	// Graph view mode
	enum class EGraphViewMode
	{
		SelectedAssetDependencies,
		AllAssets,
		ContainerDependencies
	};
	EGraphViewMode CurrentGraphViewMode = EGraphViewMode::SelectedAssetDependencies;

	// Tree depth
	int32 CurrentTreeDepth = 1;
	int32 CurrentReferencerDepth = 0;

	// Slate progress dialog for async load (lives in widget — observes loader via PollProgress)
	TSharedPtr<FContainerLoadingProgress> ActiveProgressDialog;
	FString PendingExportPath;

	// Set when a progress-polling active timer is registered (so we don't register twice)
	bool bProgressTimerActive = false;

	// Automation mode: auto-close progress dialogs on load completion (set by FIoStoreScriptRunner)
	bool bAutoCloseProgressDialogs = false;

	static constexpr int32 MaxTreeDepth = 10;
};
