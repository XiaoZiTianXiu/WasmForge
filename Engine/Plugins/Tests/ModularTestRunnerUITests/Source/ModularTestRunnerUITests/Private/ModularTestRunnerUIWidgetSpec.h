// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "E2E/ModularTestE2ESuite.h"
#include "ModularSpec.h"
#include "ModularTest.h"

#if WITH_MODULAR_TEST_RUNNER
#include "Input/Events.h"
#include "Input/Reply.h"
#include "Styling/SlateTypes.h"
#include "SModularTestRunConfigDialog.h"
#include "SModularTestRunnerWindow.h"
#include "SModularTestRunTabs.h"
#include "SWorkerPoolPanel.h"
#endif // WITH_MODULAR_TEST_RUNNER

#include "ModularTestRunnerUIWidgetSpec.generated.h"

class FAutomationTestBase;
class FModularTestViewModel;
class SCheckBox;
class SWindow;
struct FModularTestPhaseEvent;

#if WITH_MODULAR_TEST_RUNNER

// The runner window befriends this class so tests inject live-status state and drive its private handlers directly, without Slate input simulation.
class FModularTestRunnerWindowTestAccessor
{
public:
	static FModularTestViewModel* GetViewModel(const SModularTestRunnerWindow& Window);
	static FText OnGetCheckedTestsCount(const SModularTestRunnerWindow& Window);
	static FReply OnClickRunButton(SModularTestRunnerWindow& Window);
	static FText GetRunButtonLabel(const SModularTestRunnerWindow& Window);
	static bool IsRunButtonEnabled(const SModularTestRunnerWindow& Window);
	static FSlateColor GetRunAutomationIconColor(const SModularTestRunnerWindow& Window);
	static const FSlateBrush* GetRunAutomationIcon(const SModularTestRunnerWindow& Window);
	static ECheckBoxState GetCheckState(const SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static ECheckBoxState GetAllItemsCheckState(const SModularTestRunnerWindow& Window);
	static FTestItemPtr GetSelectedItem(const SModularTestRunnerWindow& Window);
	static const TArray<FTestItemPtr>& GetFilteredRootItems(const SModularTestRunnerWindow& Window);
	static const TArray<TSharedRef<FTestLogMessage>>& GetMessageLogs(const SModularTestRunnerWindow& Window);
	static UObject* GetSelectedDetailsObject(const SModularTestRunnerWindow& Window);
	static bool DoesItemPassFilter(const SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static bool IsDetailsPanelVisible(const SModularTestRunnerWindow& Window);
	static bool IsLogPanelExpanded(const SModularTestRunnerWindow& Window);
	static EVisibility GetDetailsPanelVisibility(const SModularTestRunnerWindow& Window);
	static TSharedPtr<SCheckBox> GetDetailsToggleCheckbox(const SModularTestRunnerWindow& Window);

	static void SetCheckStateForAllItems(SModularTestRunnerWindow& Window, bool bCheckAllItems);
	static void OnAllItemsCheckStateChanged(SModularTestRunnerWindow& Window, ECheckBoxState NewState);
	static void OnCheckStateChanged(SModularTestRunnerWindow& Window, ECheckBoxState NewState, const FTestItemPtr& Item);
	static void OnItemDoubleClicked(SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static void OnSelectionChanged(SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static void OnFilterTextChanged(SModularTestRunnerWindow& Window, const FText& FilterText);
	static void ToggleDetailsPanel(SModularTestRunnerWindow& Window);

	static TSharedRef<ITableRow> GenerateItemRow(SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static TSharedPtr<SWidget> GetTreeHeaderRow(const SModularTestRunnerWindow& Window);
	static void SetTreeSelection(SModularTestRunnerWindow& Window, const FTestItemPtr& Item);
	static TSharedPtr<SWidget> OnContextMenuOpening(const SModularTestRunnerWindow& Window);
	static FString GetLogText(const SModularTestRunnerWindow& Window);

	static void PauseLiveStatusPolling(SModularTestRunnerWindow& Window);
	static void SetLiveStatusSnapshot(SModularTestRunnerWindow& Window, const FModularTestLiveStatus& Snapshot);
	static void ApplyLiveStatusSnapshot(SModularTestRunnerWindow& Window, const FModularTestLiveStatus& Snapshot);
	static void SetCancelRequested(SModularTestRunnerWindow& Window, bool bCancelRequested);
	static FText GetLiveStatusHeadline(const SModularTestRunnerWindow& Window);
	static FText GetLiveStatusDetailText(const SModularTestRunnerWindow& Window);
	static EVisibility GetLiveStatusRowVisibility(const SModularTestRunnerWindow& Window);
	static EVisibility GetLiveStatusBudgetVisibility(const SModularTestRunnerWindow& Window);
	static EVisibility GetLiveStatusDetailVisibility(const SModularTestRunnerWindow& Window);
	static TOptional<float> GetLiveStatusBudgetFraction(const SModularTestRunnerWindow& Window);
	static FSlateColor GetLiveStatusBudgetColor(const SModularTestRunnerWindow& Window);
	static EVisibility GetLiveTestRowVisibility(const SModularTestRunnerWindow& Window, const FString& ItemRegisteredPath);
	static EVisibility GetLiveSuiteRowVisibility(const SModularTestRunnerWindow& Window, const FString& SuiteDisplayName);
	static FText GetLiveRowElapsedText(const SModularTestRunnerWindow& Window);

	static void OpenRunConfigDialog(SModularTestRunnerWindow& Window);
	static uint64 GetRunConfigCountsCacheFrame(const FModularTestViewModel& ViewModel);
	static TSharedPtr<SDockTab> GetRunConfigTab(const SModularTestRunnerWindow& Window);
	static void HandleRunConfigAccepted(SModularTestRunnerWindow& Window);
	static void HandleRerunRequested(SModularTestRunnerWindow& Window, const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config);
	static TSharedPtr<SModularTestRunTabs> GetRunTabs(const SModularTestRunnerWindow& Window);

	// Nothing else reaches the viewmodel's run flag without dispatching a real run, and the Stop path only exists while it is set.
	static void SetViewModelRunning(SModularTestRunnerWindow& Window, bool bRunning);
	static void SetViewModelRunning(FModularTestViewModel& ViewModel, bool bRunning);

	// The live framework hooks fire only for real dispatches, so tests feed the viewmodel's handlers directly.
	static void DriveViewModelPhaseEvent(FModularTestViewModel& ViewModel, const FModularTestPhaseEvent& Event);
	static void DriveViewModelTestStart(FModularTestViewModel& ViewModel, FAutomationTestBase* StartedTest);
	static void DriveViewModelTestEnd(FModularTestViewModel& ViewModel, FAutomationTestBase* CompletedTest);
	static void DriveViewModelBeforeAllTests(FModularTestViewModel& ViewModel);
	static void DriveViewModelAfterAllTests(FModularTestViewModel& ViewModel);

	// Parks a hand-built manifest so advance tests can name a plugin whose dispatch is guaranteed to refuse.
	static void QueueRunForTest(FModularTestViewModel& ViewModel, const ModularTestRunnerUICore::FRunManifest& Manifest);
	static void DriveViewModelQueueAdvanceTick(FModularTestViewModel& ViewModel);

	// The window destructor cancels the runner via its viewmodel; detach it at teardown so tests do not cancel their own live run.
	static void ReleaseViewModel(SModularTestRunnerWindow& Window);
};

// The run tabs widget befriends this class so tests drive its tab handlers directly and read entry state, without Slate input simulation.
class FModularTestRunTabsTestAccessor
{
public:
	static int32 GetRunTabCount(const SModularTestRunTabs& Tabs);
	static int32 GetForegroundEntryIndex(const SModularTestRunTabs& Tabs);
	static bool IsTestsTabForeground(const SModularTestRunTabs& Tabs);
	static bool IsTestsTabOpenAndPermanent(const SModularTestRunTabs& Tabs);
	static bool HasDockTab(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetRunTabDockLabelSuffix(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool HasPendingInsertOrigin(const SModularTestRunTabs& Tabs);
	static bool DoRunTabsShareAStack(const SModularTestRunTabs& Tabs, int32 FirstEntryIndex, int32 SecondEntryIndex);
	static bool IsRunTabLive(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FString GetRunTabLabel(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetRunTabHeaderText(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetRunTabProgressText(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static EVisibility GetRunTabProgressVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetRunTabElapsedText(const SModularTestRunTabs& Tabs, int32 EntryIndex);

	// Back-dates the dispatch stamp so elapsed assertions inject a wall time instead of waiting one out.
	static void SetRunTabDispatchedAtSeconds(SModularTestRunTabs& Tabs, int32 EntryIndex, double DispatchedAtSeconds);

	static bool CanCloseRunTab(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool IsRunTabDockClosable(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static void ClickCloseRunTab(SModularTestRunTabs& Tabs, int32 EntryIndex);
	static void SelectRunTab(SModularTestRunTabs& Tabs, int32 EntryIndex);
	static void SelectTestsTab(SModularTestRunTabs& Tabs);
	static bool IsRunTabForeground(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static EVisibility GetStopButtonVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FReply ClickStop(SModularTestRunTabs& Tabs);
	static bool IsStopRunRequestedBound(const SModularTestRunTabs& Tabs);
	static const FModularTestRunRowState* FindRowState(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
	static int32 GetManifestGroupCount(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FString GetManifestGroupLabel(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static TArray<FString> GetManifestGroupRowNames(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static TArray<FString> GetManifestRowDetailTexts(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
	static FString GetManifestRowInlineDetailText(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
	static bool IsManifestRowExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
	static FString GetManifestGroupProgressText(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static FString GetManifestGroupRollupText(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static bool IsManifestGroupExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static void ToggleProblemsOnly(SModularTestRunTabs& Tabs, int32 EntryIndex, bool bProblemsOnly);
	static void SetTreeSearchText(SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& SearchText);
	static void ToggleSortByDuration(SModularTestRunTabs& Tabs, int32 EntryIndex, bool bSlowestFirst);
	static FReply ClickRerun(SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FReply ClickRerunFailed(SModularTestRunTabs& Tabs, int32 EntryIndex);
	static EVisibility GetRerunVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static EVisibility GetRerunFailedVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static void SetFilteredGroupExpansion(SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex, bool bExpanded);
	static bool IsFilteredGroupExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex);
	static TArray<FString> GetFilteredManifestRowNames(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool HasTimelineDrawer(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool IsTimelineDrawerExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex);

	static int32 GetLogNodeCount(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static const FModularTestRunLogNode& GetLogNode(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 NodeIndex);
	static int32 GetFilteredLogNodeCount(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static int32 GetLogKindCount(const SModularTestRunTabs& Tabs, int32 EntryIndex, EModularTestRunLogKind Kind);
	static void ToggleLogKind(SModularTestRunTabs& Tabs, int32 EntryIndex, EModularTestRunLogKind Kind, bool bShow);
	static void EvictLogNodes(SModularTestRunTabs& Tabs, int32 EntryIndex, int32 MaxNodes, int32 EvictionChunk);
	static void SetLogScope(SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
	static const FModularTestLiveStatus& GetEntryLiveSnapshot(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool DoesActiveTabOwnLiveRun(const SModularTestRunTabs& Tabs, const FModularTestLiveStatus& Snapshot);
	static int32 GetRunTabCompletedTests(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool HasTerminalOutcome(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetRunTabOutcomeText(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static EVisibility GetRunTabOutcomeVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static const FSlateBrush* GetRunTabOutcomeBrush(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FModularTestRunTabTally GetRunTabTally(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static FText GetTriageBannerText(const SModularTestRunTabs& Tabs, int32 EntryIndex);
	static bool IsRunTabQueued(const SModularTestRunTabs& Tabs, int32 EntryIndex);

private:
	static TSharedPtr<SModularTestRunTabs::FManifestTreeItem> FindManifestRowItem(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey);
};

// The dialog befriends this class so tests drive its buttons and controls directly, without Slate input simulation.
class FModularTestRunConfigDialogTestAccessor
{
public:
	static FText GetCheckedTestsSummary(const SModularTestRunConfigDialog& Dialog);
	static FText GetCheckedTestsSummaryToolTip(const SModularTestRunConfigDialog& Dialog);
	static void RefreshSuiteRows(SModularTestRunConfigDialog& Dialog);
	static TArray<FString> GetSuiteRowNames(const SModularTestRunConfigDialog& Dialog);
	static int32 GetRunCount(const SModularTestRunConfigDialog& Dialog);
	static void OnRunCountChanged(SModularTestRunConfigDialog& Dialog, int32 NewRunCount);
	static void OnRunCountCommitted(SModularTestRunConfigDialog& Dialog, int32 NewRunCount);
	static bool IsRunEnabled(const SModularTestRunConfigDialog& Dialog);
	static FText GetRunButtonText(const SModularTestRunConfigDialog& Dialog);
	static FText GetRunButtonToolTip(const SModularTestRunConfigDialog& Dialog);
	static FReply OnKeyDown(SModularTestRunConfigDialog& Dialog, const FKeyEvent& KeyEvent);
	static FReply OnClickRun(SModularTestRunConfigDialog& Dialog);
	static FReply OnClickCancel(SModularTestRunConfigDialog& Dialog);

	static void OnTestDependenciesChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState);
	static void OnSuspendTimeoutsChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState);
	static void OnTimeoutScaleEnabledChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState);
	static void OnTimeoutScaleCommitted(SModularTestRunConfigDialog& Dialog, double NewScale);
	static double GetTimeoutScaleValue(const SModularTestRunConfigDialog& Dialog);
	static void OnRecycleEnvChanged(SModularTestRunConfigDialog& Dialog, EMTFEnvRecycleChoice NewChoice);
	static bool IsResetAdvancedEnabled(const SModularTestRunConfigDialog& Dialog);
	static FReply OnClickResetAdvanced(SModularTestRunConfigDialog& Dialog);
};

class FWorkerPoolPanelTestAccessor
{
public:
	static void RefreshWorkerPoolPanel(SWorkerPoolPanel& Panel);
	static int32 GetWorkerPoolRowCount(const SWorkerPoolPanel& Panel);
	static FText GetWorkerPoolSummaryText(const SWorkerPoolPanel& Panel);
};

#endif // WITH_MODULAR_TEST_RUNNER

UCLASS()
class UModularTestRunnerUIWidgetSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

// Abstract keeps this fixture out of test discovery; the spec reads it only as a CDO for a run-by-default display name distinct from the smoke test.
UCLASS(Abstract)
class UModularTestRunnerUIFilterLeafTest : public UModularTest
{
	GENERATED_BODY()
};

// Abstract keeps this fixture out of test discovery; the spec reads it only as a CDO for a Server-required test the editor host cannot run.
UCLASS(Abstract)
class UModularTestRunnerUIServerOnlyTest : public UModularTest
{
	GENERATED_BODY()

public:
	virtual EMTFTestContext GetRequiredContext_Implementation() const override;
};

// Abstract keeps this fixture out of test discovery; the spec reads it only as a CDO for a Server-only suite the editor host cannot run.
UCLASS(Abstract)
class UModularTestRunnerUIServerOnlySuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	virtual EMTFTestContext GetSupportedContexts_Implementation() const override;
};

// Abstract keeps this fixture out of test discovery; the spec reads it only as a CDO for a suite the InProcess backend cannot run.
UCLASS(Abstract)
class UModularTestRunnerUIMultiProcessOnlySuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Abstract keeps this fixture out of test discovery; the spec reads it only as a CDO for a suite whose display name carries spaces.
UCLASS(Abstract)
class UModularTestRunnerUISpacedSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	virtual FText GetDisplayName_Implementation() const override;
};

// Abstract keeps this fixture out of test discovery; its display name is the spaced fixture's normalization twin.
UCLASS(Abstract)
class UModularTestRunnerUIUnderscoredSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	virtual FText GetDisplayName_Implementation() const override;
};

// Abstract keeps this fixture out of test discovery; its display name lands on its own suite's lifecycle path.
UCLASS(Abstract)
class UModularTestRunnerUILifecycleNamedTest : public UModularTest
{
	GENERATED_BODY()

public:
	virtual FText GetDisplayName_Implementation() const override;
};
