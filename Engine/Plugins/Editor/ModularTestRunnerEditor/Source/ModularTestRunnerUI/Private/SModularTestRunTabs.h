// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "E2E/MTFEnv.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestRunnerUICore.h"
#include "Widgets/SCompoundWidget.h"

class FSpawnTabArgs;
class FTabManager;
class ITableRow;
class SDockTab;
class SExpandableArea;
class STableViewBase;
struct FSlateBrush;
template <typename ItemType> class STreeView;

struct FModularTestRunTabConfig
{
	// Suite setups and teardowns count as tests: they dispatch, run, take time and can fail like any other.
	int32 CheckedTestCount = 0;
	int32 RunCount = 1;
	EMTFBackend Backend = EMTFBackend::InProcess;
};

// Per-manifest-row run results, accumulated across passes; the merged status is fail-sticky like the tree's.
struct FModularTestRunRowState
{
	EAutomationState MergedStatus = EAutomationState::NotRun;
	EAutomationState LatestStatus = EAutomationState::NotRun;
	bool bHasWarnings = false;
	double DurationSeconds = 0.0;
	int32 CompletionCount = 0;

	// Executor outcome nuance the automation completion cannot carry, e.g. a timed-out suite setup.
	FString DetailText;

	// The skip marker's reason; renders only while the merged status stays Skipped.
	FString SkipReason;

	TArray<FTestLogMessage> Entries;
};

// A log row's filter class: milestones read as phase progress, and a warn row is never filtered away.
enum class EModularTestRunLogKind : uint8
{
	Phase,
	Milestone,
	Pass,
	Warn,
	Skip,
	Fail
};

// One structured run-log row, stamped once at receipt; a test completion's entries ride as children.
struct FModularTestRunLogNode
{
	FString TimeStamp;
	EAutomationEventType Severity = EAutomationEventType::Info;
	EModularTestRunLogKind Kind = EModularTestRunLogKind::Phase;
	FString Text;
	FString BroadcastKey;
	bool bDefaultExpanded = false;
	TArray<TSharedPtr<FModularTestRunLogNode>> Children;
};

// Counts every dispatched row, suite phases beside tests; Warn counts passing rows with warning entries, and xpass lands in Failed.
struct FModularTestRunTabTally
{
	int32 Passed = 0;
	int32 Warned = 0;
	int32 Failed = 0;
	int32 Skipped = 0;
	int32 NotRun = 0;
	int32 Excluded = 0;

	// A key collision is not a context exclusion, and the two are reported by different surfaces.
	int32 CollisionExcluded = 0;
};

// Per-suite-group counts; CompletedInPass restarts each pass so a multi-pass group never saturates at its total.
struct FModularTestRunGroupTally
{
	int32 Dispatched = 0;
	int32 CompletedInPass = 0;
	int32 Failed = 0;
	int32 Warned = 0;
	int32 Skipped = 0;
};

class SModularTestRunTabs : public SCompoundWidget
{
public:
	DECLARE_DELEGATE(FOnStopRunRequested);
	DECLARE_DELEGATE_TwoParams(FOnRerunRequested, const ModularTestRunnerUICore::FRunManifest&, const FModularTestRunTabConfig&);
	DECLARE_DELEGATE_OneParam(FOnDequeueRequested, int32);

	// A factory, not a slot: the config tab builds fresh content on every spawn, so a reopened tab never shows stale construct-time state.
	DECLARE_DELEGATE_RetVal(TSharedRef<SWidget>, FOnSpawnRunConfigContent);

	SLATE_BEGIN_ARGS(SModularTestRunTabs) {}
		SLATE_NAMED_SLOT(FArguments, TestsContent)
		SLATE_ARGUMENT(TSharedPtr<SDockTab>, OwnerTab)
		SLATE_EVENT(FOnSpawnRunConfigContent, OnSpawnRunConfigContent)
		SLATE_EVENT(FOnStopRunRequested, OnStopRunRequested)
		SLATE_EVENT(FOnRerunRequested, OnRerunRequested)
		SLATE_EVENT(FOnDequeueRequested, OnDequeueRequested)
		SLATE_ATTRIBUTE(bool, IsRerunEnabled)
	SLATE_END_ARGS()

	MODULARTESTRUNNERUI_API void Construct(const FArguments& InArgs);
	MODULARTESTRUNNERUI_API virtual ~SModularTestRunTabs() override;

	MODULARTESTRUNNERUI_API void OpenRunConfigTab();
	MODULARTESTRUNNERUI_API void CloseRunConfigTab();
	MODULARTESTRUNNERUI_API TSharedPtr<SDockTab> FindRunConfigTab() const;

	// Workers is a persistent dockable panel, not a transient dialog, so unlike OpenRunConfigTab this needs no focus-restoration ceremony.
	MODULARTESTRUNNERUI_API void OpenWorkersTab();

	MODULARTESTRUNNERUI_API void AddRunTab(const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest = ModularTestRunnerUICore::FRunManifest());
	MODULARTESTRUNNERUI_API void AddQueuedTab(const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest);
	MODULARTESTRUNNERUI_API void FreezeQueuedTabNeverStarted(int32 QueueId);
	MODULARTESTRUNNERUI_API void RouteTestState(const ModularTestRunnerUICore::FRunTestState& State);
	MODULARTESTRUNNERUI_API void RoutePhaseEvent(const FModularTestPhaseEvent& Event);
	MODULARTESTRUNNERUI_API void UpdateLiveProgress(const FModularTestLiveStatus& Snapshot);
	MODULARTESTRUNNERUI_API void FreezeLiveTab();
	bool HasLiveTabSeenRun() const;
	MODULARTESTRUNNERUI_API bool DoesActiveTabOwnLiveRun(const FModularTestLiveStatus& Snapshot) const;

private:
	// The test companion drives the tab handlers directly and reads entry state, without Slate input simulation.
	friend class FModularTestRunTabsTestAccessor;

	MODULARTESTRUNNERUI_API static const FName TestsTabId;
	static const FName RunTabPlaceholderId;
	static const FName RunConfigTabId;
	static const FName WorkersTabId;

	TSharedRef<SDockTab> SpawnRunConfigTab(const FSpawnTabArgs& Args);
	void FocusRunConfigContent(const TSharedRef<SDockTab>& ConfigTab);
	void HandleRunConfigTabClosed(TSharedRef<SDockTab> ClosedTab);
	TSharedRef<SDockTab> SpawnWorkersTab(const FSpawnTabArgs& Args);

	// A suite-group node when RowIndex is unset; a detail leaf when Detail is set; otherwise one manifest row.
	struct FManifestTreeItem
	{
		FString GroupLabel;

		// Groups and their filter clones share this cache key; labels are only unique by accident.
		FString GroupKey;

		int32 RowIndex = INDEX_NONE;

		// Shares the run log's node so entry text lives once; detail leaves render it under their owning row.
		TSharedPtr<FModularTestRunLogNode> Detail;

		// Non-zero marks the last child as the "N more entries" tail.
		int32 HiddenDetailCount = 0;

		TArray<TSharedPtr<FManifestTreeItem>> Children;
	};

	// No back-pointer to the panel widget: the panel's attribute payloads hold the entry strongly, so an owning pointer here would close a reference cycle.
	struct FRunTabEntry
	{
		FModularTestRunTabConfig Config;
		ModularTestRunnerUICore::FRunManifest Manifest;

		// Routing identity for live events: only keys this run dispatched may mutate the tab.
		TSet<FString> DispatchedKeys;
		TSet<FString> ManifestPlugins;

		TArray<TSharedPtr<FManifestTreeItem>> ManifestTreeRoots;
		TMap<FString, TSharedPtr<FManifestTreeItem>> TreeItemsByRegisteredPath;
		TMap<FString, TSharedPtr<FManifestTreeItem>> TreeItemsByBroadcastKey;

		// The tree renders this filtered view; any active lens rebuilds it from shallow group clones over shared row items.
		TArray<TSharedPtr<FManifestTreeItem>> FilteredTreeRoots;
		bool bProblemsOnly = false;
		bool bSortByDuration = false;
		FString SearchText;

		// Lens rebuilds mint fresh group clones the tree has never seen, so user collapses persist here by key.
		TSet<FString> LensCollapsedGroupKeys;

		// One-shot: the first failure engages the problems lens; a user opting back out is not fought.
		bool bAutoEngagedProblems = false;

		TWeakPtr<SExpandableArea> TimelineDrawer;

		// The dock tab is this entry's identity in the run area; the tab manager owns it, so the entry only watches it.
		TWeakPtr<SDockTab> DockTab;

		// The last running snapshot this tab consumed; frozen tabs keep their final copy.
		FModularTestLiveStatus LiveSnapshot;

		// Stamped once at RunCompleted; the duration only renders for an entry with no dispatch stamp of its own.
		EModularTestPhaseOutcome TerminalOutcome = EModularTestPhaseOutcome::Completed;
		double TerminalDurationSeconds = 0.0;
		bool bHasTerminalOutcome = false;

		FModularTestRunTabTally CachedTally;
		TMap<FString, FModularTestRunGroupTally> CachedGroupTallies;
		bool bTallyDirty = true;

		TWeakPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTreeView;

		TArray<TSharedPtr<FModularTestRunLogNode>> LogNodes;
		TArray<TSharedPtr<FModularTestRunLogNode>> FilteredLogNodes;

		// Counts groups plus their entry children; the ring caps allocations, not just top-level rows.
		int32 LogNodeBudgetCount = 0;
		int32 LogPhaseCount = 0;
		int32 LogPassCount = 0;
		int32 LogWarnCount = 0;
		int32 LogSkipCount = 0;
		int32 LogFailCount = 0;

		// The tree owns the per-test results, so the log defaults to what the tree cannot explain: failures and progress.
		bool bShowPhases = true;
		bool bShowFailures = true;
		bool bShowPasses = false;
		bool bShowSkips = false;
		FString LogScopeKey;

		TWeakPtr<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTreeView;

		// Parked behind the live run; neither live nor frozen until its dispatch upgrades it.
		bool bQueued = false;

		FString Label;
		FText HeaderText;
		TMap<FString, FModularTestRunRowState> RowStates;
		int32 CompletedTests = 0;
		int32 TotalTests = 0;
		int32 CompletedPasses = 0;
		FString PhaseDisplayName;
		double LiveStartSeconds = 0.0;

		// Start of the frozen tab's reported wall time; unlike the live clock it never adopts another run's start.
		double DispatchedAtSeconds = 0.0;

		// End of the frozen tab's reported wall time, and bounds how long it still accepts its own deferred reports.
		double FrozenAtSeconds = 0.0;
		bool bAdoptedRunStart = false;
		bool bIsLive = true;
		bool bHasSeenRunningSnapshot = false;
	};

	using FRunTabEntryRef = TSharedRef<FRunTabEntry>;

	void UpgradeQueuedTab(const FRunTabEntryRef& Entry, const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest);
	void RenumberQueuedTabHeaders();
	TSharedRef<SWidget> BuildRunTabPanel(const FRunTabEntryRef& Entry);
	TSharedRef<SWidget> BuildManifestTree(const FRunTabEntryRef& Entry);
	TSharedRef<ITableRow> OnGenerateManifestRow(TSharedPtr<FManifestTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable, FRunTabEntryRef Entry);
	void OnGetManifestChildren(TSharedPtr<FManifestTreeItem> Item, TArray<TSharedPtr<FManifestTreeItem>>& OutChildren) const;
	void OnManifestSelectionChanged(TSharedPtr<FManifestTreeItem> Item, ESelectInfo::Type SelectInfo, FRunTabEntryRef Entry);
	static void BuildManifestTreeItems(const FRunTabEntryRef& Entry);
	static void SetRowDetailPage(const FRunTabEntryRef& Entry, const TSharedPtr<FManifestTreeItem>& RowItem, const TArray<TSharedPtr<FModularTestRunLogNode>>& Nodes, int32 TotalEntryCount);
	static void AppendRowDetailChild(const FRunTabEntryRef& Entry, const TSharedPtr<FManifestTreeItem>& RowItem, const TSharedPtr<FModularTestRunLogNode>& Node);
	MODULARTESTRUNNERUI_API static FString ComputeGroupProgressText(const FRunTabEntryRef& Entry, const FManifestTreeItem& Group);
	MODULARTESTRUNNERUI_API static FString ComputeGroupRollupText(const FRunTabEntryRef& Entry, const FManifestTreeItem& Group);
	MODULARTESTRUNNERUI_API static FString ComputeRowInlineDetailText(const FRunTabEntryRef& Entry, const FString& BroadcastKey);
	static void RefreshManifestTreeFilter(const FRunTabEntryRef& Entry);
	static bool IsLensActive(const FRunTabEntry& Entry);
	static bool IsProblemRowState(const FModularTestRunRowState* RowState);
	MODULARTESTRUNNERUI_API static FText ComputeTriageBannerText(const FRunTabEntryRef& Entry);
	MODULARTESTRUNNERUI_API void OnProblemsOnlyToggled(ECheckBoxState NewState, FRunTabEntryRef Entry);
	MODULARTESTRUNNERUI_API void OnTreeSearchTextChanged(const FText& NewText, FRunTabEntryRef Entry);
	MODULARTESTRUNNERUI_API void OnManifestExpansionChanged(TSharedPtr<FManifestTreeItem> Item, bool bExpanded, FRunTabEntryRef Entry);
	MODULARTESTRUNNERUI_API void OnSortByDurationToggled(ECheckBoxState NewState, FRunTabEntryRef Entry);
	MODULARTESTRUNNERUI_API FReply OnRerunClicked(FRunTabEntryRef Entry);
	MODULARTESTRUNNERUI_API FReply OnRerunFailedClicked(FRunTabEntryRef Entry);
	void RequestRerunFromTab(const FRunTabEntryRef& Entry, const ModularTestRunnerUICore::FRunManifest& Manifest);
	MODULARTESTRUNNERUI_API EVisibility GetRerunVisibility(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API EVisibility GetRerunFailedVisibility(FRunTabEntryRef Entry) const;
	static ModularTestRunnerUICore::FRunManifest BuildFailedSubsetManifest(const FRunTabEntryRef& Entry);
	static TOptional<EModularTestPhaseOutcome> ComputeLandedOutcome(const FRunTabEntryRef& Entry);

	TSharedRef<SWidget> BuildRunLog(const FRunTabEntryRef& Entry);
	TSharedRef<ITableRow> OnGenerateLogRow(TSharedPtr<FModularTestRunLogNode> Node, const TSharedRef<STableViewBase>& OwnerTable);
	void OnGetLogChildren(TSharedPtr<FModularTestRunLogNode> Node, TArray<TSharedPtr<FModularTestRunLogNode>>& OutChildren) const;
	MODULARTESTRUNNERUI_API void OnLogKindToggled(ECheckBoxState NewState, FRunTabEntryRef Entry, EModularTestRunLogKind Kind);
	MODULARTESTRUNNERUI_API static int32 GetLogKindCount(const FRunTabEntry& Entry, EModularTestRunLogKind Kind);
	static bool IsLogKindShown(const FRunTabEntry& Entry, EModularTestRunLogKind Kind);
	MODULARTESTRUNNERUI_API FReply OnLogKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent, FRunTabEntryRef Entry) const;
	TSharedPtr<SWidget> OnLogContextMenuOpening(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API void CopySelectedLogRows(FRunTabEntryRef Entry) const;
	FString BuildSelectedLogText(const FRunTabEntryRef& Entry) const;
	MODULARTESTRUNNERUI_API static void SetLogScope(const FRunTabEntryRef& Entry, const FString& BroadcastKey);
	static FModularTestRunTabTally ComputeRunTabTally(const FRunTabEntry& Entry);
	MODULARTESTRUNNERUI_API static const FModularTestRunTabTally& ResolveRunTabTally(const FRunTabEntryRef& Entry);
	static void AppendLogNode(const FRunTabEntryRef& Entry, const TSharedPtr<FModularTestRunLogNode>& Node);
	static void AccumulateLogKind(const FRunTabEntryRef& Entry, EModularTestRunLogKind Kind, int32 Delta);
	MODULARTESTRUNNERUI_API static void EvictExcessLogNodes(const FRunTabEntryRef& Entry, int32 MaxNodes, int32 EvictionChunk);
	static void RefreshFilteredLogNodes(const FRunTabEntryRef& Entry);
	static bool DoesLogNodePass(const FRunTabEntry& Entry, const FModularTestRunLogNode& Node);

	TSharedRef<SDockTab> SpawnTestsTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnRunDockTab(const FRunTabEntryRef& Entry);
	void InsertRunDockTab(const FRunTabEntryRef& Entry);
	void HandleRunDockTabClosed(TSharedRef<SDockTab> ClosedTab);
	FText GetRunTabLabelText(FRunTabEntryRef Entry) const;
	FText GetRunTabCountsText(FRunTabEntryRef Entry) const;
	FText GetRunTabTooltipText(FRunTabEntryRef Entry) const;
	TSharedPtr<FRunTabEntry> FindForegroundEntry() const;
	TSharedPtr<SDockTab> FindForegroundTab() const;
	TSharedPtr<FRunTabEntry> FindLiveEntry() const;

	MODULARTESTRUNNERUI_API void SelectTestsTab();
	MODULARTESTRUNNERUI_API void SelectRunTab(const FRunTabEntryRef& Entry);
	MODULARTESTRUNNERUI_API bool CanCloseRunTab(FRunTabEntryRef Entry) const;

	MODULARTESTRUNNERUI_API FText GetRunTabProgressText(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API EVisibility GetRunTabProgressVisibility(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API FText GetRunTabElapsedText(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API FText GetRunTabOutcomeText(FRunTabEntryRef Entry) const;
	FSlateColor GetRunTabOutcomeColor(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API EVisibility GetRunTabOutcomeVisibility(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API const FSlateBrush* GetRunTabOutcomeBrush(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API EVisibility GetStopButtonVisibility(FRunTabEntryRef Entry) const;
	MODULARTESTRUNNERUI_API FReply OnStopClicked();

	TSharedPtr<FTabManager> RunAreaTabManager;

	// Minted only when no host tab is provided: FTabManager needs an owner tab.
	TSharedPtr<SDockTab> InternalOwnerTab;

	TSharedPtr<SWidget> TestsContentWidget;

	// One-shot: a rerun's tab opens beside the tab it was launched from, which need not be the stack the layout named.
	TWeakPtr<SDockTab> PendingInsertOrigin;

	// Where the user was when the config tab opened; its close hands both back, since the dock well would pick a neighbour instead.
	TWeakPtr<SDockTab> TabBeforeRunConfig;
	TWeakPtr<SWidget> WidgetFocusedBeforeRunConfig;

	TArray<FRunTabEntryRef> RunTabEntries;
	int32 NextRunOrdinal = 1;
	FOnSpawnRunConfigContent OnSpawnRunConfigContent;
	FOnStopRunRequested OnStopRunRequested;
	FOnDequeueRequested OnDequeueRequested;
	FOnRerunRequested OnRerunRequested;
	TAttribute<bool> IsRerunEnabledAttribute;
};

#endif // WITH_MODULAR_TEST_RUNNER
