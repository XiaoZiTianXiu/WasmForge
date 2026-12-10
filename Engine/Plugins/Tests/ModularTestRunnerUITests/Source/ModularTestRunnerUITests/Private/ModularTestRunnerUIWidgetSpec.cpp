// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerUIWidgetSpec.h"
#include "ModularTestRunnerUITests.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularTestRunnerUIWidgetSpec)

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestRunnerUICore.h"
#include "ModularTestViewModel.h"
#include "TestItems.h"
#include "TestItemDetails.h"

#include "E2E/ModularTestE2ESuite.h"
#include "E2E/MTFEnv.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestRunner.h"
#include "MTFAutomationShim.h"
#include "MTFTimeoutTypes.h"
#include "Styling/StyleColors.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/IToolTip.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"

FModularTestViewModel* FModularTestRunnerWindowTestAccessor::GetViewModel(const SModularTestRunnerWindow& Window)
{
	return Window.ViewModel.Get();
}

FText FModularTestRunnerWindowTestAccessor::OnGetCheckedTestsCount(const SModularTestRunnerWindow& Window)
{
	return Window.OnGetCheckedTestsCount();
}

FReply FModularTestRunnerWindowTestAccessor::OnClickRunButton(SModularTestRunnerWindow& Window)
{
	return Window.OnClickRunButton();
}

FText FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(const SModularTestRunnerWindow& Window)
{
	return Window.GetRunButtonLabel();
}

bool FModularTestRunnerWindowTestAccessor::IsRunButtonEnabled(const SModularTestRunnerWindow& Window)
{
	return Window.IsRunButtonEnabled();
}

FSlateColor FModularTestRunnerWindowTestAccessor::GetRunAutomationIconColor(const SModularTestRunnerWindow& Window)
{
	return Window.GetRunAutomationIconColor();
}

const FSlateBrush* FModularTestRunnerWindowTestAccessor::GetRunAutomationIcon(const SModularTestRunnerWindow& Window)
{
	return Window.GetRunAutomationIcon();
}

ECheckBoxState FModularTestRunnerWindowTestAccessor::GetCheckState(const SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	return Window.GetCheckState(Item);
}

void FModularTestRunnerWindowTestAccessor::OnCheckStateChanged(SModularTestRunnerWindow& Window, ECheckBoxState NewState, const FTestItemPtr& Item)
{
	Window.OnCheckStateChanged(NewState, Item);
}

ECheckBoxState FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(const SModularTestRunnerWindow& Window)
{
	return Window.GetAllItemsCheckState();
}

FTestItemPtr FModularTestRunnerWindowTestAccessor::GetSelectedItem(const SModularTestRunnerWindow& Window)
{
	return Window.SelectedItem;
}

const TArray<FTestItemPtr>& FModularTestRunnerWindowTestAccessor::GetFilteredRootItems(const SModularTestRunnerWindow& Window)
{
	return Window.FilteredRootItems;
}

const TArray<TSharedRef<FTestLogMessage>>& FModularTestRunnerWindowTestAccessor::GetMessageLogs(const SModularTestRunnerWindow& Window)
{
	return Window.MessageLogs;
}

UObject* FModularTestRunnerWindowTestAccessor::GetSelectedDetailsObject(const SModularTestRunnerWindow& Window)
{
	if (Window.DetailsView.IsValid() && Window.DetailsView->GetSelectedObjects().Num() > 0)
	{
		return Window.DetailsView->GetSelectedObjects()[0].Get();
	}

	return nullptr;
}

bool FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(const SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	return Window.DoesItemPassesFilters(Item);
}

bool FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(const SModularTestRunnerWindow& Window)
{
	return Window.bDetailsPanelVisible;
}

bool FModularTestRunnerWindowTestAccessor::IsLogPanelExpanded(const SModularTestRunnerWindow& Window)
{
	return Window.bLogPanelExpanded;
}

EVisibility FModularTestRunnerWindowTestAccessor::GetDetailsPanelVisibility(const SModularTestRunnerWindow& Window)
{
	return Window.GetDetailsPanelVisibility();
}

TSharedPtr<SCheckBox> FModularTestRunnerWindowTestAccessor::GetDetailsToggleCheckbox(const SModularTestRunnerWindow& Window)
{
	return Window.DetailsToggleCheckbox;
}

void FModularTestRunnerWindowTestAccessor::SetCheckStateForAllItems(SModularTestRunnerWindow& Window, bool bCheckAllItems)
{
	Window.SetCheckStateForAllItems(bCheckAllItems);
}

void FModularTestRunnerWindowTestAccessor::OnAllItemsCheckStateChanged(SModularTestRunnerWindow& Window, ECheckBoxState NewState)
{
	Window.OnAllItemsCheckStateChanged(NewState);
}

void FModularTestRunnerWindowTestAccessor::OnItemDoubleClicked(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	Window.OnItemDoubleClicked(Item);
}

void FModularTestRunnerWindowTestAccessor::OnSelectionChanged(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	Window.OnSelectionChanged(Item, ESelectInfo::Direct);
}

void FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(SModularTestRunnerWindow& Window, const FText& FilterText)
{
	Window.OnFilterTextChanged(FilterText);
}

void FModularTestRunnerWindowTestAccessor::ToggleDetailsPanel(SModularTestRunnerWindow& Window)
{
	Window.ToggleDetailsPanel();
}

TSharedRef<ITableRow> FModularTestRunnerWindowTestAccessor::GenerateItemRow(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	return Window.OnGenerateRow(Item, Window.TreeView.ToSharedRef());
}

TSharedPtr<SWidget> FModularTestRunnerWindowTestAccessor::GetTreeHeaderRow(const SModularTestRunnerWindow& Window)
{
	return Window.TreeHeaderRow;
}

void FModularTestRunnerWindowTestAccessor::SetTreeSelection(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
{
	Window.TreeView->ClearSelection();
	Window.TreeView->SetItemSelection(Item, true, ESelectInfo::Direct);
}

TSharedPtr<SWidget> FModularTestRunnerWindowTestAccessor::OnContextMenuOpening(const SModularTestRunnerWindow& Window)
{
	return Window.OnContextMenuOpening();
}

FString FModularTestRunnerWindowTestAccessor::GetLogText(const SModularTestRunnerWindow& Window)
{
	// The bound text is rich-text markup, so read the plain text back through a select-all.
	Window.LogTextBox->SelectAllText();
	return Window.LogTextBox->GetSelectedText().ToString();
}

void FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(SModularTestRunnerWindow& Window)
{
	if (Window.LiveStatusPollHandle.IsValid())
	{
		Window.UnRegisterActiveTimer(Window.LiveStatusPollHandle.ToSharedRef());
		Window.LiveStatusPollHandle.Reset();
	}
}

void FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(SModularTestRunnerWindow& Window, const FModularTestLiveStatus& Snapshot)
{
	Window.LiveStatusSnapshot = Snapshot;
}

void FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(SModularTestRunnerWindow& Window, const FModularTestLiveStatus& Snapshot)
{
	Window.ApplyLiveStatusSnapshot(Snapshot);
}

void FModularTestRunnerWindowTestAccessor::SetCancelRequested(SModularTestRunnerWindow& Window, bool bCancelRequested)
{
	Window.bCancelRequested = bCancelRequested;
}

FText FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusHeadline();
}

FText FModularTestRunnerWindowTestAccessor::GetLiveStatusDetailText(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusDetailText();
}

EVisibility FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusRowVisibility();
}

EVisibility FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusBudgetVisibility();
}

EVisibility FModularTestRunnerWindowTestAccessor::GetLiveStatusDetailVisibility(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusDetailVisibility();
}

TOptional<float> FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusBudgetFraction();
}

FSlateColor FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetColor(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveStatusBudgetColor();
}

EVisibility FModularTestRunnerWindowTestAccessor::GetLiveTestRowVisibility(const SModularTestRunnerWindow& Window, const FString& ItemRegisteredPath)
{
	return Window.GetLiveTestRowVisibility(ItemRegisteredPath);
}

EVisibility FModularTestRunnerWindowTestAccessor::GetLiveSuiteRowVisibility(const SModularTestRunnerWindow& Window, const FString& SuiteDisplayName)
{
	return Window.GetLiveSuiteRowVisibility(SuiteDisplayName);
}

FText FModularTestRunnerWindowTestAccessor::GetLiveRowElapsedText(const SModularTestRunnerWindow& Window)
{
	return Window.GetLiveRowElapsedText();
}

void FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(SModularTestRunnerWindow& Window)
{
	Window.OpenRunConfigDialog();
}

uint64 FModularTestRunnerWindowTestAccessor::GetRunConfigCountsCacheFrame(const FModularTestViewModel& ViewModel)
{
	return ViewModel.CountsCacheFrame;
}

TSharedPtr<SDockTab> FModularTestRunnerWindowTestAccessor::GetRunConfigTab(const SModularTestRunnerWindow& Window)
{
	return Window.RunTabs.IsValid() ? Window.RunTabs->FindRunConfigTab() : nullptr;
}

void FModularTestRunnerWindowTestAccessor::HandleRunConfigAccepted(SModularTestRunnerWindow& Window)
{
	Window.HandleRunConfigAccepted();
}

void FModularTestRunnerWindowTestAccessor::HandleRerunRequested(SModularTestRunnerWindow& Window, const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config)
{
	Window.HandleRerunRequested(Manifest, Config);
}

TSharedPtr<SModularTestRunTabs> FModularTestRunnerWindowTestAccessor::GetRunTabs(const SModularTestRunnerWindow& Window)
{
	return Window.RunTabs;
}

void FModularTestRunnerWindowTestAccessor::SetViewModelRunning(SModularTestRunnerWindow& Window, bool bRunning)
{
	Window.ViewModel->Running = bRunning;
}

void FModularTestRunnerWindowTestAccessor::SetViewModelRunning(FModularTestViewModel& ViewModel, bool bRunning)
{
	ViewModel.Running = bRunning;
}

void FModularTestRunnerWindowTestAccessor::ReleaseViewModel(SModularTestRunnerWindow& Window)
{
	Window.ViewModel.Reset();
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelPhaseEvent(FModularTestViewModel& ViewModel, const FModularTestPhaseEvent& Event)
{
	ViewModel.HandlePhaseEvent(Event);
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelTestStart(FModularTestViewModel& ViewModel, FAutomationTestBase* StartedTest)
{
	ViewModel.OnTestStart(StartedTest);
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelTestEnd(FModularTestViewModel& ViewModel, FAutomationTestBase* CompletedTest)
{
	ViewModel.OnTestEnd(CompletedTest);
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelBeforeAllTests(FModularTestViewModel& ViewModel)
{
	ViewModel.OnBeforeAllTests();
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelAfterAllTests(FModularTestViewModel& ViewModel)
{
	ViewModel.OnAfterAllTests();
}

void FModularTestRunnerWindowTestAccessor::QueueRunForTest(FModularTestViewModel& ViewModel, const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	FModularTestViewModel::FQueuedRun QueuedRun;
	QueuedRun.Manifest = Manifest;

	ViewModel.PendingRuns.Add(MoveTemp(QueuedRun));
}

void FModularTestRunnerWindowTestAccessor::DriveViewModelQueueAdvanceTick(FModularTestViewModel& ViewModel)
{
	ViewModel.AdvanceQueueTick(0.f);
}

int32 FModularTestRunTabsTestAccessor::GetRunTabCount(const SModularTestRunTabs& Tabs)
{
	return Tabs.RunTabEntries.Num();
}

int32 FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(const SModularTestRunTabs& Tabs)
{
	for (int32 EntryIndex = 0; EntryIndex < Tabs.RunTabEntries.Num(); ++EntryIndex)
	{
		const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

		if (DockTab.IsValid() && DockTab->IsForeground())
		{
			return EntryIndex;
		}
	}

	return INDEX_NONE;
}

bool FModularTestRunTabsTestAccessor::IsTestsTabForeground(const SModularTestRunTabs& Tabs)
{
	const TSharedPtr<SDockTab> TestsTab = Tabs.RunAreaTabManager->FindExistingLiveTab(SModularTestRunTabs::TestsTabId);

	return TestsTab.IsValid() && TestsTab->IsForeground();
}

bool FModularTestRunTabsTestAccessor::IsTestsTabOpenAndPermanent(const SModularTestRunTabs& Tabs)
{
	const TSharedPtr<SDockTab> TestsTab = Tabs.RunAreaTabManager->FindExistingLiveTab(SModularTestRunTabs::TestsTabId);

	return TestsTab.IsValid() && !TestsTab->CanCloseTab();
}

bool FModularTestRunTabsTestAccessor::HasDockTab(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->DockTab.IsValid();
}

FText FModularTestRunTabsTestAccessor::GetRunTabDockLabelSuffix(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

	return DockTab.IsValid() ? DockTab->GetTabLabelSuffix() : FText::GetEmpty();
}

bool FModularTestRunTabsTestAccessor::HasPendingInsertOrigin(const SModularTestRunTabs& Tabs)
{
	return Tabs.PendingInsertOrigin.IsValid();
}

bool FModularTestRunTabsTestAccessor::DoRunTabsShareAStack(const SModularTestRunTabs& Tabs, int32 FirstEntryIndex, int32 SecondEntryIndex)
{
	const TSharedPtr<SDockTab> FirstTab = Tabs.RunTabEntries[FirstEntryIndex]->DockTab.Pin();
	const TSharedPtr<SDockTab> SecondTab = Tabs.RunTabEntries[SecondEntryIndex]->DockTab.Pin();

	if (!FirstTab.IsValid() || !SecondTab.IsValid())
	{
		return false;
	}

	const TSharedPtr<SDockingTabStack> FirstStack = FirstTab->GetParentDockTabStack();

	return FirstStack.IsValid() && FirstStack == SecondTab->GetParentDockTabStack();
}

bool FModularTestRunTabsTestAccessor::IsRunTabLive(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->bIsLive;
}

FString FModularTestRunTabsTestAccessor::GetRunTabLabel(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

	return DockTab.IsValid() ? DockTab->GetTabLabel().ToString() : FString();
}

FText FModularTestRunTabsTestAccessor::GetRunTabHeaderText(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->HeaderText;
}

FText FModularTestRunTabsTestAccessor::GetRunTabProgressText(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabProgressText(Tabs.RunTabEntries[EntryIndex]);
}

EVisibility FModularTestRunTabsTestAccessor::GetRunTabProgressVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabProgressVisibility(Tabs.RunTabEntries[EntryIndex]);
}

FText FModularTestRunTabsTestAccessor::GetRunTabElapsedText(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabElapsedText(Tabs.RunTabEntries[EntryIndex]);
}

void FModularTestRunTabsTestAccessor::SetRunTabDispatchedAtSeconds(SModularTestRunTabs& Tabs, int32 EntryIndex, double DispatchedAtSeconds)
{
	Tabs.RunTabEntries[EntryIndex]->DispatchedAtSeconds = DispatchedAtSeconds;
}

bool FModularTestRunTabsTestAccessor::CanCloseRunTab(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.CanCloseRunTab(Tabs.RunTabEntries[EntryIndex]);
}

bool FModularTestRunTabsTestAccessor::IsRunTabDockClosable(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

	return DockTab.IsValid() && DockTab->CanCloseTab();
}

void FModularTestRunTabsTestAccessor::ClickCloseRunTab(SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

	if (DockTab.IsValid())
	{
		DockTab->RequestCloseTab();
	}
}

void FModularTestRunTabsTestAccessor::SelectRunTab(SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	Tabs.SelectRunTab(Tabs.RunTabEntries[EntryIndex]);
}

void FModularTestRunTabsTestAccessor::SelectTestsTab(SModularTestRunTabs& Tabs)
{
	Tabs.SelectTestsTab();
}

bool FModularTestRunTabsTestAccessor::IsRunTabForeground(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SDockTab> DockTab = Tabs.RunTabEntries[EntryIndex]->DockTab.Pin();

	return DockTab.IsValid() && DockTab->IsForeground();
}

EVisibility FModularTestRunTabsTestAccessor::GetStopButtonVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetStopButtonVisibility(Tabs.RunTabEntries[EntryIndex]);
}

FReply FModularTestRunTabsTestAccessor::ClickStop(SModularTestRunTabs& Tabs)
{
	return Tabs.OnStopClicked();
}

bool FModularTestRunTabsTestAccessor::IsStopRunRequestedBound(const SModularTestRunTabs& Tabs)
{
	return Tabs.OnStopRunRequested.IsBound();
}

const FModularTestRunRowState* FModularTestRunTabsTestAccessor::FindRowState(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	return Tabs.RunTabEntries[EntryIndex]->RowStates.Find(BroadcastKey);
}

bool FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(const SModularTestRunTabs& Tabs, const FModularTestLiveStatus& Snapshot)
{
	return Tabs.DoesActiveTabOwnLiveRun(Snapshot);
}

TSharedPtr<SModularTestRunTabs::FManifestTreeItem> FModularTestRunTabsTestAccessor::FindManifestRowItem(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];

	for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
	{
		for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& RowItem : Group->Children)
		{
			if (RowItem->RowIndex != INDEX_NONE && Entry->Manifest.Rows[RowItem->RowIndex].BroadcastKey == BroadcastKey)
			{
				return RowItem;
			}
		}
	}

	return nullptr;
}

TArray<FString> FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	const TSharedPtr<SModularTestRunTabs::FManifestTreeItem> RowItem = FindManifestRowItem(Tabs, EntryIndex, BroadcastKey);

	TArray<FString> DetailTexts;
	if (RowItem.IsValid())
	{
		for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& Child : RowItem->Children)
		{
			DetailTexts.Add(Child->Detail.IsValid() ? Child->Detail->Text : FString());
		}
	}

	return DetailTexts;
}

FString FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	return SModularTestRunTabs::ComputeRowInlineDetailText(Tabs.RunTabEntries[EntryIndex], BroadcastKey);
}

bool FModularTestRunTabsTestAccessor::IsManifestRowExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	const TSharedPtr<SModularTestRunTabs::FManifestTreeItem> RowItem = FindManifestRowItem(Tabs, EntryIndex, BroadcastKey);
	const TSharedPtr<STreeView<TSharedPtr<SModularTestRunTabs::FManifestTreeItem>>> ManifestTree = Tabs.RunTabEntries[EntryIndex]->ManifestTreeView.Pin();

	return RowItem.IsValid() && ManifestTree.IsValid() && ManifestTree->IsItemExpanded(RowItem);
}

void FModularTestRunTabsTestAccessor::ToggleProblemsOnly(SModularTestRunTabs& Tabs, int32 EntryIndex, bool bProblemsOnly)
{
	Tabs.OnProblemsOnlyToggled(bProblemsOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked, Tabs.RunTabEntries[EntryIndex]);
}

void FModularTestRunTabsTestAccessor::SetTreeSearchText(SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& SearchText)
{
	Tabs.OnTreeSearchTextChanged(FText::FromString(SearchText), Tabs.RunTabEntries[EntryIndex]);
}

void FModularTestRunTabsTestAccessor::ToggleSortByDuration(SModularTestRunTabs& Tabs, int32 EntryIndex, bool bSlowestFirst)
{
	Tabs.OnSortByDurationToggled(bSlowestFirst ? ECheckBoxState::Checked : ECheckBoxState::Unchecked, Tabs.RunTabEntries[EntryIndex]);
}

FReply FModularTestRunTabsTestAccessor::ClickRerun(SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.OnRerunClicked(Tabs.RunTabEntries[EntryIndex]);
}

FReply FModularTestRunTabsTestAccessor::ClickRerunFailed(SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.OnRerunFailedClicked(Tabs.RunTabEntries[EntryIndex]);
}

EVisibility FModularTestRunTabsTestAccessor::GetRerunVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRerunVisibility(Tabs.RunTabEntries[EntryIndex]);
}

EVisibility FModularTestRunTabsTestAccessor::GetRerunFailedVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRerunFailedVisibility(Tabs.RunTabEntries[EntryIndex]);
}

void FModularTestRunTabsTestAccessor::SetFilteredGroupExpansion(SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex, bool bExpanded)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];
	const TSharedPtr<SModularTestRunTabs::FManifestTreeItem> Group = Entry->FilteredTreeRoots[GroupIndex];

	const TSharedPtr<STreeView<TSharedPtr<SModularTestRunTabs::FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();
	if (ManifestTree.IsValid())
	{
		ManifestTree->SetItemExpansion(Group, bExpanded);
	}

	Tabs.OnManifestExpansionChanged(Group, bExpanded, Entry);
}

bool FModularTestRunTabsTestAccessor::IsFilteredGroupExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];
	const TSharedPtr<STreeView<TSharedPtr<SModularTestRunTabs::FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();

	return ManifestTree.IsValid() && ManifestTree->IsItemExpanded(Entry->FilteredTreeRoots[GroupIndex]);
}

TArray<FString> FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];

	TArray<FString> RowNames;
	for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& Group : Entry->FilteredTreeRoots)
	{
		for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& RowItem : Group->Children)
		{
			if (RowItem->RowIndex != INDEX_NONE)
			{
				RowNames.Add(Entry->Manifest.Rows[RowItem->RowIndex].DisplayName);
			}
		}
	}

	return RowNames;
}

bool FModularTestRunTabsTestAccessor::HasTimelineDrawer(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->TimelineDrawer.IsValid();
}

bool FModularTestRunTabsTestAccessor::IsTimelineDrawerExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	const TSharedPtr<SExpandableArea> Drawer = Tabs.RunTabEntries[EntryIndex]->TimelineDrawer.Pin();

	return Drawer.IsValid() && Drawer->IsExpanded();
}

FString FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];

	return SModularTestRunTabs::ComputeGroupProgressText(Entry, *Entry->ManifestTreeRoots[GroupIndex]);
}

FString FModularTestRunTabsTestAccessor::GetManifestGroupRollupText(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];

	return SModularTestRunTabs::ComputeGroupRollupText(Entry, *Entry->ManifestTreeRoots[GroupIndex]);
}

bool FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	const TSharedRef<SModularTestRunTabs::FRunTabEntry>& Entry = Tabs.RunTabEntries[EntryIndex];
	const TSharedPtr<STreeView<TSharedPtr<SModularTestRunTabs::FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();

	return ManifestTree.IsValid() && ManifestTree->IsItemExpanded(Entry->ManifestTreeRoots[GroupIndex]);
}

int32 FModularTestRunTabsTestAccessor::GetLogNodeCount(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->LogNodes.Num();
}

const FModularTestRunLogNode& FModularTestRunTabsTestAccessor::GetLogNode(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 NodeIndex)
{
	return *Tabs.RunTabEntries[EntryIndex]->LogNodes[NodeIndex];
}

int32 FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->FilteredLogNodes.Num();
}

int32 FModularTestRunTabsTestAccessor::GetLogKindCount(const SModularTestRunTabs& Tabs, int32 EntryIndex, EModularTestRunLogKind Kind)
{
	return SModularTestRunTabs::GetLogKindCount(*Tabs.RunTabEntries[EntryIndex], Kind);
}

void FModularTestRunTabsTestAccessor::ToggleLogKind(SModularTestRunTabs& Tabs, int32 EntryIndex, EModularTestRunLogKind Kind, bool bShow)
{
	Tabs.OnLogKindToggled(bShow ? ECheckBoxState::Checked : ECheckBoxState::Unchecked, Tabs.RunTabEntries[EntryIndex], Kind);
}

void FModularTestRunTabsTestAccessor::EvictLogNodes(SModularTestRunTabs& Tabs, int32 EntryIndex, int32 MaxNodes, int32 EvictionChunk)
{
	SModularTestRunTabs::EvictExcessLogNodes(Tabs.RunTabEntries[EntryIndex], MaxNodes, EvictionChunk);
}

void FModularTestRunTabsTestAccessor::SetLogScope(SModularTestRunTabs& Tabs, int32 EntryIndex, const FString& BroadcastKey)
{
	SModularTestRunTabs::SetLogScope(Tabs.RunTabEntries[EntryIndex], BroadcastKey);
}

const FModularTestLiveStatus& FModularTestRunTabsTestAccessor::GetEntryLiveSnapshot(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->LiveSnapshot;
}

int32 FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->CompletedTests;
}

bool FModularTestRunTabsTestAccessor::HasTerminalOutcome(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->bHasTerminalOutcome;
}

FText FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabOutcomeText(Tabs.RunTabEntries[EntryIndex]);
}

EVisibility FModularTestRunTabsTestAccessor::GetRunTabOutcomeVisibility(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabOutcomeVisibility(Tabs.RunTabEntries[EntryIndex]);
}

const FSlateBrush* FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.GetRunTabOutcomeBrush(Tabs.RunTabEntries[EntryIndex]);
}

FModularTestRunTabTally FModularTestRunTabsTestAccessor::GetRunTabTally(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return SModularTestRunTabs::ResolveRunTabTally(Tabs.RunTabEntries[EntryIndex]);
}

FText FModularTestRunTabsTestAccessor::GetTriageBannerText(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return SModularTestRunTabs::ComputeTriageBannerText(Tabs.RunTabEntries[EntryIndex]);
}

bool FModularTestRunTabsTestAccessor::IsRunTabQueued(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->bQueued;
}

int32 FModularTestRunTabsTestAccessor::GetManifestGroupCount(const SModularTestRunTabs& Tabs, int32 EntryIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->ManifestTreeRoots.Num();
}

FString FModularTestRunTabsTestAccessor::GetManifestGroupLabel(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	return Tabs.RunTabEntries[EntryIndex]->ManifestTreeRoots[GroupIndex]->GroupLabel;
}

TArray<FString> FModularTestRunTabsTestAccessor::GetManifestGroupRowNames(const SModularTestRunTabs& Tabs, int32 EntryIndex, int32 GroupIndex)
{
	const SModularTestRunTabs::FRunTabEntry& Entry = *Tabs.RunTabEntries[EntryIndex];

	TArray<FString> RowNames;
	for (const TSharedPtr<SModularTestRunTabs::FManifestTreeItem>& Child : Entry.ManifestTreeRoots[GroupIndex]->Children)
	{
		if (Child.IsValid() && Entry.Manifest.Rows.IsValidIndex(Child->RowIndex))
		{
			RowNames.Add(Entry.Manifest.Rows[Child->RowIndex].DisplayName);
		}
	}

	return RowNames;
}

FText FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetCheckedTestsSummary();
}

FText FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummaryToolTip(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetCheckedTestsSummaryToolTip();
}

void FModularTestRunConfigDialogTestAccessor::RefreshSuiteRows(SModularTestRunConfigDialog& Dialog)
{
	Dialog.RefreshSuiteRows();
}

TArray<FString> FModularTestRunConfigDialogTestAccessor::GetSuiteRowNames(const SModularTestRunConfigDialog& Dialog)
{
	TArray<FString> RowNames;
	for (const TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>& SuiteRow : Dialog.SuiteRows)
	{
		RowNames.Add(SuiteRow->SuiteDisplayName);
	}

	return RowNames;
}

int32 FModularTestRunConfigDialogTestAccessor::GetRunCount(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetRunCount();
}

void FModularTestRunConfigDialogTestAccessor::OnRunCountChanged(SModularTestRunConfigDialog& Dialog, int32 NewRunCount)
{
	Dialog.OnRunCountChanged(NewRunCount);
}

void FModularTestRunConfigDialogTestAccessor::OnRunCountCommitted(SModularTestRunConfigDialog& Dialog, int32 NewRunCount)
{
	Dialog.OnRunCountCommitted(NewRunCount, ETextCommit::OnEnter);
}

bool FModularTestRunConfigDialogTestAccessor::IsRunEnabled(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.IsRunEnabled();
}

FText FModularTestRunConfigDialogTestAccessor::GetRunButtonText(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetRunButtonText();
}

FText FModularTestRunConfigDialogTestAccessor::GetRunButtonToolTip(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetRunButtonToolTip();
}

FReply FModularTestRunConfigDialogTestAccessor::OnKeyDown(SModularTestRunConfigDialog& Dialog, const FKeyEvent& KeyEvent)
{
	return Dialog.OnKeyDown(FGeometry(), KeyEvent);
}

FReply FModularTestRunConfigDialogTestAccessor::OnClickRun(SModularTestRunConfigDialog& Dialog)
{
	return Dialog.OnClickRun();
}

FReply FModularTestRunConfigDialogTestAccessor::OnClickCancel(SModularTestRunConfigDialog& Dialog)
{
	return Dialog.OnClickCancel();
}

void FModularTestRunConfigDialogTestAccessor::OnTestDependenciesChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState)
{
	Dialog.OnTestDependenciesChanged(NewState);
}

void FModularTestRunConfigDialogTestAccessor::OnSuspendTimeoutsChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState)
{
	Dialog.OnSuspendTimeoutsChanged(NewState);
}

void FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleEnabledChanged(SModularTestRunConfigDialog& Dialog, ECheckBoxState NewState)
{
	Dialog.OnTimeoutScaleEnabledChanged(NewState);
}

void FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleCommitted(SModularTestRunConfigDialog& Dialog, double NewScale)
{
	Dialog.OnTimeoutScaleCommitted(NewScale, ETextCommit::OnEnter);
}

double FModularTestRunConfigDialogTestAccessor::GetTimeoutScaleValue(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.GetTimeoutScaleValue();
}

void FModularTestRunConfigDialogTestAccessor::OnRecycleEnvChanged(SModularTestRunConfigDialog& Dialog, EMTFEnvRecycleChoice NewChoice)
{
	Dialog.OnRecycleEnvChanged(NewChoice);
}

bool FModularTestRunConfigDialogTestAccessor::IsResetAdvancedEnabled(const SModularTestRunConfigDialog& Dialog)
{
	return Dialog.IsResetAdvancedEnabled();
}

FReply FModularTestRunConfigDialogTestAccessor::OnClickResetAdvanced(SModularTestRunConfigDialog& Dialog)
{
	return Dialog.OnClickResetAdvanced();
}

void FWorkerPoolPanelTestAccessor::RefreshWorkerPoolPanel(SWorkerPoolPanel& Panel)
{
	Panel.RefreshFromPool(0.0, 0.0f);
}

int32 FWorkerPoolPanelTestAccessor::GetWorkerPoolRowCount(const SWorkerPoolPanel& Panel)
{
	return Panel.RowItems.Num();
}

FText FWorkerPoolPanelTestAccessor::GetWorkerPoolSummaryText(const SWorkerPoolPanel& Panel)
{
	return Panel.SummaryText;
}

namespace
{
	TSharedPtr<FPluginItem> MakePlugin(const FString& PluginName, EPluginMountState MountState)
	{
		return MakeShared<FPluginItem>(PluginName, MountState, FModularTestUnresolvedPluginRef(PluginName), true);
	}

	TSharedPtr<FSuiteItem> MakeSuiteItem()
	{
		return MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>());
	}

	TSharedPtr<FTestCaseItem> MakeTestLeafInSuite(const UModularTestSuite* Suite, const UModularTest* Test)
	{
		return MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test);
	}

	TSharedPtr<FTestCaseItem> MakeTestLeaf(const UModularTest* Test)
	{
		return MakeTestLeafInSuite(GetDefault<UModularTestRunnerUISuite>(), Test);
	}

	// The caller owns the Refresh, so several suites can share one tree.
	TSharedPtr<FSuiteItem> AttachSuite(const TSharedRef<FModularTestViewModel>& ViewModel, const UModularTestSuite* Suite)
	{
		const TArray<FTestItemPtr> PluginRoots = ModularTestRunnerUICore::ExpandGroupRoots(ViewModel->GetRootItems());
		if (PluginRoots.Num() == 0)
		{
			return nullptr;
		}

		const TSharedPtr<FSuiteItem> SuiteItem = MakeShared<FSuiteItem>(TEXT("Plugin"), Suite);
		PluginRoots[0]->AddChild(SuiteItem);

		return SuiteItem;
	}

	// Only Refresh populates ViewModel->RootItems, so tests hang a controlled suite off the first live registry root.
	TSharedPtr<FSuiteItem> AttachFixtureSuite(const TSharedRef<FModularTestViewModel>& ViewModel)
	{
		ViewModel->Refresh();

		return AttachSuite(ViewModel, GetDefault<UModularTestRunnerUISuite>());
	}

	// Three checked tests this host can run plus two it cannot, which is the split every backend-skip surface is read against.
	bool AttachBackendSplitFixture(const TSharedRef<FModularTestViewModel>& ViewModel)
	{
		const UModularTestSuite* AgnosticSuiteDefault = GetDefault<UE2EModularTestSuite>();
		const UModularTestSuite* MultiProcessSuiteDefault = GetDefault<UModularTestRunnerUIMultiProcessOnlySuite>();

		ViewModel->Refresh();

		const TSharedPtr<FSuiteItem> AgnosticSuite = AttachSuite(ViewModel, AgnosticSuiteDefault);
		const TSharedPtr<FSuiteItem> MultiProcessSuite = AttachSuite(ViewModel, MultiProcessSuiteDefault);
		if (!AgnosticSuite.IsValid() || !MultiProcessSuite.IsValid())
		{
			return false;
		}

		AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
		AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUIFilterLeafTest>()));
		AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUILifecycleNamedTest>()));
		MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
		MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUIFilterLeafTest>()));

		return true;
	}

	TSharedPtr<SWidget> FindDescendantWidget(const TSharedRef<SWidget>& Root, const FName WidgetType)
	{
		if (Root->GetType() == WidgetType)
		{
			return Root;
		}

		FChildren* Children = Root->GetChildren();
		if (Children == nullptr)
		{
			return nullptr;
		}

		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (const TSharedPtr<SWidget> Found = FindDescendantWidget(Children->GetChildAt(ChildIndex), WidgetType))
			{
				return Found;
			}
		}

		return nullptr;
	}

	void CollectDescendantWidgets(const TSharedRef<SWidget>& Root, const FName WidgetType, TArray<TSharedPtr<SWidget>>& OutWidgets)
	{
		if (Root->GetType() == WidgetType)
		{
			OutWidgets.Add(Root);
			return;
		}

		FChildren* Children = Root->GetChildren();
		if (Children == nullptr)
		{
			return;
		}

		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			CollectDescendantWidgets(Children->GetChildAt(ChildIndex), WidgetType, OutWidgets);
		}
	}

	// The null-renderer host never runs the prepass that binds Slate attributes, so force one before reading enablement.
	// Unset return distinguishes a row with no checkbox at all from a checkbox that is present but disabled.
	TOptional<bool> GetRowCheckboxEnabled(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
	{
		const TSharedRef<ITableRow> Row = FModularTestRunnerWindowTestAccessor::GenerateItemRow(Window, Item);

		const TSharedPtr<SWidget> CheckBox = FindDescendantWidget(Row->AsWidget(), TEXT("SCheckBox"));
		if (!CheckBox.IsValid())
		{
			return TOptional<bool>();
		}

		CheckBox->SlatePrepass();

		return CheckBox->IsEnabled();
	}

	// The row's own enablement is IsValid-driven, so context-excluded rows render disabled; prepass binds the attribute before the read.
	bool GetRowEnabled(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
	{
		const TSharedRef<ITableRow> Row = FModularTestRunnerWindowTestAccessor::GenerateItemRow(Window, Item);
		const TSharedRef<SWidget> RowWidget = Row->AsWidget();

		RowWidget->SlatePrepass();

		return RowWidget->IsEnabled();
	}

	TSharedPtr<SCheckBox> FindHeaderCheckbox(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SWidget> HeaderRow = FModularTestRunnerWindowTestAccessor::GetTreeHeaderRow(Window);
		if (!HeaderRow.IsValid())
		{
			return nullptr;
		}

		return StaticCastSharedPtr<SCheckBox>(FindDescendantWidget(HeaderRow.ToSharedRef(), TEXT("SCheckBox")));
	}

	// Unset separates a header that carries no all-items checkbox from one whose checkbox is present but disabled.
	TOptional<bool> GetHeaderCheckboxEnabled(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SCheckBox> CheckBox = FindHeaderCheckbox(Window);
		if (!CheckBox.IsValid())
		{
			return TOptional<bool>();
		}

		// The null-renderer host never runs the prepass that binds Slate attributes, so force one before reading enablement.
		CheckBox->SlatePrepass();

		return CheckBox->IsEnabled();
	}

	// FMenuEntryBlock keeps its label in a private member with no public getter, so the label is read off each entry widget's own STextBlock.
	TArray<FString> CollectMenuEntryLabels(const TSharedPtr<SWidget>& Menu)
	{
		TArray<FString> Labels;

		if (!Menu.IsValid())
		{
			return Labels;
		}

		const TSharedPtr<SWidget> MultiBoxWidget = FindDescendantWidget(Menu.ToSharedRef(), TEXT("SMultiBoxWidget"));
		if (!MultiBoxWidget.IsValid())
		{
			return Labels;
		}

		TArray<TSharedPtr<SWidget>> EntryWidgets;
		CollectDescendantWidgets(MultiBoxWidget.ToSharedRef(), TEXT("SMenuEntryBlock"), EntryWidgets);

		for (const TSharedPtr<SWidget>& EntryWidget : EntryWidgets)
		{
			const TSharedPtr<SWidget> LabelText = FindDescendantWidget(EntryWidget.ToSharedRef(), TEXT("STextBlock"));
			if (LabelText.IsValid())
			{
				Labels.Add(StaticCastSharedPtr<STextBlock>(LabelText)->GetText().ToString());
			}
		}

		return Labels;
	}

	TArray<FString> CollectContextMenuEntryLabels(SModularTestRunnerWindow& Window, const FTestItemPtr& Item)
	{
		FModularTestRunnerWindowTestAccessor::SetTreeSelection(Window, Item);

		return CollectMenuEntryLabels(FModularTestRunnerWindowTestAccessor::OnContextMenuOpening(Window));
	}

	// The row reads the wall clock every paint, so phase ages are staged relative to now rather than as fixed stamps.
	// Fixtures pause the poll before injecting, so an injected snapshot cannot be overwritten even if the It body yields.
	FModularTestLiveStatus MakeRunningStatus(const FString& PhaseDisplayName, double PhaseAgeSeconds, double PhaseBudgetSeconds)
	{
		const double NowSeconds = FPlatformTime::Seconds();

		FModularTestLiveStatus Status;
		Status.bRunning = true;
		Status.CompletedTests = 2;
		Status.TotalTests = 12;
		Status.PhaseDisplayName = PhaseDisplayName;
		Status.PhaseStartSeconds = NowSeconds - PhaseAgeSeconds;
		Status.PhaseBudgetSeconds = PhaseBudgetSeconds;
		Status.RunStartSeconds = NowSeconds - PhaseAgeSeconds;

		return Status;
	}

	FModularTestRunTabConfig MakeRunTabConfig()
	{
		FModularTestRunTabConfig Config;
		Config.CheckedTestCount = 1;
		Config.RunCount = 1;
		Config.Backend = EMTFBackend::InProcess;

		return Config;
	}

	struct FWidgetHost
	{
		explicit FWidgetHost(const TSharedRef<SWidget>& Widget)
			: HostWindow(SNew(SWindow).ClientSize(FVector2D(800.0, 600.0)) [ Widget ])
		{
			FSlateApplication::Get().AddWindow(HostWindow, false);
		}

		// A runner window needs FRunnerWindowHost's viewmodel release; refuse it here at compile time.
		explicit FWidgetHost(const TSharedRef<SModularTestRunnerWindow>&) = delete;

		FWidgetHost(const FWidgetHost&) = delete;
		FWidgetHost& operator=(const FWidgetHost&) = delete;

		~FWidgetHost()
		{
			FSlateApplication::Get().DestroyWindowImmediately(HostWindow);
		}

		TSharedRef<SWindow> HostWindow;
	};

	void DestroyRunConfigDialog(const SModularTestRunnerWindow& Window);

	// The runner window's teardown also closes any run config tab and detaches its viewmodel so the window destructor cannot cancel the live spec run.
	struct FRunnerWindowHost
	{
		explicit FRunnerWindowHost(const TSharedRef<SModularTestRunnerWindow>& InRunner)
			: Runner(InRunner)
			, HostWindow(SNew(SWindow).ClientSize(FVector2D(800.0, 600.0)) [ InRunner ])
		{
			FSlateApplication::Get().AddWindow(HostWindow, false);
		}

		FRunnerWindowHost(const FRunnerWindowHost&) = delete;
		FRunnerWindowHost& operator=(const FRunnerWindowHost&) = delete;

		~FRunnerWindowHost()
		{
			DestroyRunConfigDialog(*Runner);
			FSlateApplication::Get().DestroyWindowImmediately(HostWindow);
			FModularTestRunnerWindowTestAccessor::ReleaseViewModel(*Runner);
		}

		TSharedRef<SModularTestRunnerWindow> Runner;
		TSharedRef<SWindow> HostWindow;
	};

	ModularTestRunnerUICore::FRunManifestRow MakeManifestRow(const FString& PluginName, const FString& SuiteName, const FString& TestName, ModularTestRunnerUICore::ERunManifestRowKind Kind = ModularTestRunnerUICore::ERunManifestRowKind::Test)
	{
		ModularTestRunnerUICore::FRunManifestRow Row;
		Row.BroadcastKey = FString::Printf(TEXT("ModularTest.%s.%s.%s"), *PluginName, *SuiteName, *TestName);
		Row.RegisteredPath = Row.BroadcastKey;
		Row.DisplayName = TestName;
		Row.SuiteDisplayName = SuiteName;
		Row.PluginName = PluginName;
		Row.Kind = Kind;

		return Row;
	}

	constexpr FStringView DetailsPanelConfigSection = TEXTVIEW("ModularTestRunnerWindow");
	constexpr FStringView DetailsPanelConfigKey = TEXTVIEW("DetailsPanelVisible");

	// The persisted toggle is editor-global, so an It that reads the default has to clear it before the read.
	void ClearPersistedDetailsPanelState()
	{
		GConfig->RemoveKey(DetailsPanelConfigSection.GetData(), DetailsPanelConfigKey.GetData(), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	// Unset separates a key the toggle never wrote from one it wrote false.
	TOptional<bool> ReadPersistedDetailsPanelState()
	{
		bool bPersisted = false;
		if (GConfig->GetBool(DetailsPanelConfigSection.GetData(), DetailsPanelConfigKey.GetData(), bPersisted, GEditorPerProjectIni))
		{
			return bPersisted;
		}

		return TOptional<bool>();
	}

	void WritePersistedDetailsPanelState(bool bVisible)
	{
		GConfig->SetBool(DetailsPanelConfigSection.GetData(), DetailsPanelConfigKey.GetData(), bVisible, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	// The key belongs to whoever runs the spec, so an unset snapshot has to leave it absent rather than written false.
	void RestorePersistedDetailsPanelState(const TOptional<bool>& Snapshot)
	{
		if (Snapshot.IsSet())
		{
			WritePersistedDetailsPanelState(Snapshot.GetValue());
			return;
		}

		ClearPersistedDetailsPanelState();
	}

	constexpr FStringView WindowConfigSection = TEXTVIEW("ModularTestRunnerWindow");
	constexpr FStringView RunCountConfigKey = TEXTVIEW("RunConfigRunCount");

	void ClearPersistedRunCount()
	{
		GConfig->RemoveKey(WindowConfigSection.GetData(), RunCountConfigKey.GetData(), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	// Unset separates a key the dialog never wrote from one it wrote as a value.
	TOptional<int32> ReadPersistedRunCount()
	{
		int32 Persisted = 0;
		if (GConfig->GetInt(WindowConfigSection.GetData(), RunCountConfigKey.GetData(), Persisted, GEditorPerProjectIni))
		{
			return Persisted;
		}

		return TOptional<int32>();
	}

	void WritePersistedRunCount(int32 RunCount)
	{
		GConfig->SetInt(WindowConfigSection.GetData(), RunCountConfigKey.GetData(), RunCount, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	constexpr FStringView TestDependenciesConfigKey = TEXTVIEW("RunConfigTestDependencies");
	constexpr FStringView SuspendTimeoutsConfigKey = TEXTVIEW("RunConfigSuspendTimeouts");
	constexpr FStringView TimeoutScaleConfigKey = TEXTVIEW("RunConfigTimeoutScale");
	constexpr FStringView RecycleEnvConfigKey = TEXTVIEW("RunConfigRecycleEnv");

	// The keys belong to whoever runs the spec, so the snapshot round-trips raw strings and an unset entry stays absent.
	TMap<FString, TOptional<FString>> ReadPersistedAdvancedOptions()
	{
		TMap<FString, TOptional<FString>> Snapshot;

		for (const FStringView& ConfigKey : { TestDependenciesConfigKey, SuspendTimeoutsConfigKey, TimeoutScaleConfigKey, RecycleEnvConfigKey })
		{
			FString StoredValue;
			if (GConfig->GetString(WindowConfigSection.GetData(), ConfigKey.GetData(), StoredValue, GEditorPerProjectIni))
			{
				Snapshot.Add(FString(ConfigKey), StoredValue);
			}
			else
			{
				Snapshot.Add(FString(ConfigKey), TOptional<FString>());
			}
		}

		return Snapshot;
	}

	void ClearPersistedAdvancedOptions()
	{
		for (const FStringView& ConfigKey : { TestDependenciesConfigKey, SuspendTimeoutsConfigKey, TimeoutScaleConfigKey, RecycleEnvConfigKey })
		{
			GConfig->RemoveKey(WindowConfigSection.GetData(), ConfigKey.GetData(), GEditorPerProjectIni);
		}

		GConfig->Flush(false, GEditorPerProjectIni);
	}

	void RestorePersistedAdvancedOptions(const TMap<FString, TOptional<FString>>& Snapshot)
	{
		for (const TPair<FString, TOptional<FString>>& Entry : Snapshot)
		{
			if (Entry.Value.IsSet())
			{
				GConfig->SetString(WindowConfigSection.GetData(), *Entry.Key, *Entry.Value.GetValue(), GEditorPerProjectIni);
			}
			else
			{
				GConfig->RemoveKey(WindowConfigSection.GetData(), *Entry.Key, GEditorPerProjectIni);
			}
		}

		GConfig->Flush(false, GEditorPerProjectIni);
	}

	// The key belongs to whoever runs the spec, so an unset snapshot has to leave it absent rather than written zero.
	void RestorePersistedRunCount(const TOptional<int32>& Snapshot)
	{
		if (Snapshot.IsSet())
		{
			WritePersistedRunCount(Snapshot.GetValue());
			return;
		}

		ClearPersistedRunCount();
	}

	constexpr FStringView SelectedBackendConfigKey = TEXTVIEW("SelectedBackend");

	// Initialize applies a persisted backend to the process-wide override, so an It that calls it snapshots, clears, and restores this key.
	TOptional<FString> ReadPersistedBackend()
	{
		FString Persisted;
		if (GConfig->GetString(WindowConfigSection.GetData(), SelectedBackendConfigKey.GetData(), Persisted, GEditorPerProjectIni))
		{
			return Persisted;
		}

		return TOptional<FString>();
	}

	void ClearPersistedBackend()
	{
		GConfig->RemoveKey(WindowConfigSection.GetData(), SelectedBackendConfigKey.GetData(), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	void RestorePersistedBackend(const TOptional<FString>& Snapshot)
	{
		if (Snapshot.IsSet())
		{
			GConfig->SetString(WindowConfigSection.GetData(), SelectedBackendConfigKey.GetData(), *Snapshot.GetValue(), GEditorPerProjectIni);
			GConfig->Flush(false, GEditorPerProjectIni);

			return;
		}

		ClearPersistedBackend();
	}

	// The override's only production writers couple it to the persisted key, so the restored key dictates the override to restore.
	void RestoreBackendOverrideFromPersisted(const TOptional<FString>& Snapshot)
	{
		if (Snapshot.IsSet() && Snapshot.GetValue().Equals(LexToString(EMTFBackend::MultiProcess), ESearchCase::IgnoreCase))
		{
			UMTFEnv::SetRequestedBackendOverride(EMTFBackend::MultiProcess);

			return;
		}

		if (Snapshot.IsSet() && Snapshot.GetValue().Equals(LexToString(EMTFBackend::InProcess), ESearchCase::IgnoreCase))
		{
			UMTFEnv::SetRequestedBackendOverride(EMTFBackend::InProcess);

			return;
		}

		UMTFEnv::SetRequestedBackendOverride(TOptional<EMTFBackend>());
	}

	TSharedPtr<SModularTestRunConfigDialog> FindRunConfigDialog(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SDockTab> ConfigTab = FModularTestRunnerWindowTestAccessor::GetRunConfigTab(Window);
		if (!ConfigTab.IsValid())
		{
			return nullptr;
		}

		return StaticCastSharedPtr<SModularTestRunConfigDialog>(FindDescendantWidget(ConfigTab->GetContent(), TEXT("SModularTestRunConfigDialog")));
	}

	TSharedPtr<SSpinBox<int32>> FindRunCountSpinBox(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(Window);
		if (!Dialog.IsValid())
		{
			return nullptr;
		}

		return StaticCastSharedPtr<SSpinBox<int32>>(FindDescendantWidget(Dialog.ToSharedRef(), TEXT("SSpinBox<int32>")));
	}

	// Closed here so the popup goes with the It, not with the runner destructor, which runs whenever the last widget reference drops.
	void DestroyRunConfigDialog(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SDockTab> ConfigTab = FModularTestRunnerWindowTestAccessor::GetRunConfigTab(Window);
		if (ConfigTab.IsValid())
		{
			ConfigTab->RequestCloseTab();
		}
	}

	TSharedPtr<SExpandableArea> FindAdvancedArea(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(Window);
		if (!Dialog.IsValid())
		{
			return nullptr;
		}

		return StaticCastSharedPtr<SExpandableArea>(FindDescendantWidget(Dialog.ToSharedRef(), TEXT("SExpandableArea")));
	}

	bool HasBackendControl(const TSharedRef<SWidget>& Root)
	{
		return FindDescendantWidget(Root, TEXT("SSegmentedControl<EMTFBackend>")).IsValid();
	}

	TSharedPtr<SWidget> FindBackendControl(const SModularTestRunnerWindow& Window)
	{
		const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(Window);
		if (!Dialog.IsValid())
		{
			return nullptr;
		}

		return FindDescendantWidget(Dialog.ToSharedRef(), TEXT("SSegmentedControl<EMTFBackend>"));
	}

	// The null-renderer host never runs the prepass that binds Slate attributes, so force one before reading enablement.
	bool IsWidgetEnabled(const TSharedPtr<SWidget>& Widget)
	{
		Widget->SlatePrepass();

		return Widget->IsEnabled();
	}

	// A text binding produces a deferred tooltip, so the live text is read off the text widget it builds on demand.
	FString ReadToolTipText(const TSharedPtr<SWidget>& Widget)
	{
		const TSharedPtr<IToolTip> ToolTip = Widget->GetToolTip();
		if (!ToolTip.IsValid())
		{
			return FString();
		}

		const TSharedPtr<SWidget> TextWidget = FindDescendantWidget(ToolTip->AsWidget(), TEXT("STextBlock"));
		if (!TextWidget.IsValid())
		{
			return FString();
		}

		return StaticCastSharedPtr<STextBlock>(TextWidget)->GetText().ToString();
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

EMTFTestContext UModularTestRunnerUIServerOnlyTest::GetRequiredContext_Implementation() const
{
	return EMTFTestContext::Server;
}

EMTFTestContext UModularTestRunnerUIServerOnlySuite::GetSupportedContexts_Implementation() const
{
	return EMTFTestContext::Server;
}

void UModularTestRunnerUIMultiProcessOnlySuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

FText UModularTestRunnerUISpacedSuite::GetDisplayName_Implementation() const
{
	return FText::FromString(TEXT("Spaced Suite Name"));
}

FText UModularTestRunnerUIUnderscoredSuite::GetDisplayName_Implementation() const
{
	return FText::FromString(TEXT("Spaced_Suite_Name"));
}

FText UModularTestRunnerUILifecycleNamedTest::GetDisplayName_Implementation() const
{
	return FText::FromString(TEXT("SuiteSetup"));
}

TSubclassOf<UModularTestSuite> UModularTestRunnerUIWidgetSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIWidgetSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("SModularTestRunnerWindow"), [this]()
	{
		It(TEXT("Widget_HostProbe_PumpAndReadback"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized in the editor-context MTF host"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			// An unchecked leaf keeps the run-count label at zero while still giving the root filter-visible content.
			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Leaf->SetChecked(false);
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const FText CheckedCount = FModularTestRunnerWindowTestAccessor::OnGetCheckedTestsCount(*Runner);
			TEST_ASSERT_EQUAL_STRING(TEXT("The hosted run-count handler reads zero when no test is checked"), CheckedCount.ToString(), TEXT("0"));

			const TArray<FTestItemPtr>& Roots = ViewModel->GetRootItems();
			TEST_REQUIRE_TRUE(TEXT("Refresh populated at least one registry root"), Roots.Num() > 0);

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::GetEmpty());
			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, Roots[0]);

			TEST_ASSERT_TRUE(TEXT("Selection round-trips through the hosted window"), FModularTestRunnerWindowTestAccessor::GetSelectedItem(*Runner) == Roots[0]);
			TEST_ASSERT_TRUE(TEXT("The empty filter leaves at least one visible root"), FModularTestRunnerWindowTestAccessor::GetFilteredRootItems(*Runner).Num() > 0);
		});
	});

	Describe(TEXT("SetCheckStateForAllItems"), [this]()
	{
		It(TEXT("Widget_UncheckAllZeroesHiddenRows"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_TRUE(TEXT("Both run-by-default leaves start checked"), VisibleLeaf->IsChecked() && HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("Smoke")));
			TEST_ASSERT_TRUE(TEXT("The smoke leaf passes the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_ASSERT_FALSE(TEXT("The other leaf is hidden by the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, HiddenLeaf));
			TEST_ASSERT_TRUE(TEXT("The filter-hidden leaf is still checked before the uncheck"), HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::SetCheckStateForAllItems(*Runner, false);
			TEST_ASSERT_FALSE(TEXT("Uncheck all clears the filter-visible leaf"), VisibleLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("Uncheck all reaches the filter-hidden leaf too"), HiddenLeaf->IsChecked());
		});

		It(TEXT("Widget_CheckAllArmsOnlyFilterVisibleRows"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetCheckStateForAllItems(*Runner, false);
			TEST_ASSERT_TRUE(TEXT("Both leaves start unchecked before the filtered check-all"), !VisibleLeaf->IsChecked() && !HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("Smoke")));
			TEST_ASSERT_TRUE(TEXT("The smoke leaf passes the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_ASSERT_FALSE(TEXT("The other leaf is hidden by the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, HiddenLeaf));

			FModularTestRunnerWindowTestAccessor::SetCheckStateForAllItems(*Runner, true);
			TEST_ASSERT_TRUE(TEXT("Check all arms the filter-visible leaf"), VisibleLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("Check all leaves the filter-hidden leaf unarmed"), HiddenLeaf->IsChecked());
		});
	});

	Describe(TEXT("ItemCheckbox"), [this]()
	{
		It(TEXT("Widget_SingleClickChecksAllOptOutParent"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			// A freshly mounted opt-out leaf draws the parent row unchecked while the parent's own check bit still reads checked.
			const TSharedPtr<FTestCaseItem> OptOutLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIOptOutTest>());
			Suite->AddChild(OptOutLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			// A mount reaches the checkbox path only after OnDataChanged builds the filter map; without it the filtered cascade sees no rows.
			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::GetEmpty());

			TEST_REQUIRE_FALSE(TEXT("The opt-out leaf starts unchecked"), OptOutLeaf->IsChecked());
			TEST_REQUIRE_TRUE(TEXT("The parent row draws unchecked over its opt-out child"), FModularTestRunnerWindowTestAccessor::GetCheckState(*Runner, Suite) == ECheckBoxState::Unchecked);

			FModularTestRunnerWindowTestAccessor::OnCheckStateChanged(*Runner, ECheckBoxState::Checked, Suite);

			TEST_ASSERT_TRUE(TEXT("One click on the parent row checks its opt-out child"), OptOutLeaf->IsChecked());
			TEST_ASSERT_TRUE(TEXT("One click on the parent row draws the parent checked"), FModularTestRunnerWindowTestAccessor::GetCheckState(*Runner, Suite) == ECheckBoxState::Checked);
		});

		It(TEXT("Widget_OneClickUnchecksMixedOptOutParent"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			// An unarmed opt-out sibling must not pin the parent at partial: partial always re-arms, so the row would have no uncheck path.
			const TSharedPtr<FTestCaseItem> DefaultLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> OptOutLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIOptOutTest>());
			Suite->AddChild(DefaultLeaf);
			Suite->AddChild(OptOutLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::GetEmpty());

			TEST_REQUIRE_TRUE(TEXT("The run-by-default leaf starts checked"), DefaultLeaf->IsChecked());
			TEST_REQUIRE_FALSE(TEXT("The opt-out leaf starts unchecked"), OptOutLeaf->IsChecked());
			TEST_ASSERT_TRUE(TEXT("A fully armed default set draws the parent checked over its unarmed opt-out child"), FModularTestRunnerWindowTestAccessor::GetCheckState(*Runner, Suite) == ECheckBoxState::Checked);

			FModularTestRunnerWindowTestAccessor::OnCheckStateChanged(*Runner, ECheckBoxState::Unchecked, Suite);

			TEST_ASSERT_FALSE(TEXT("One click on the parent row unchecks the run-by-default leaf"), DefaultLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("One click on the parent row leaves the opt-out leaf unchecked"), OptOutLeaf->IsChecked());
			TEST_ASSERT_TRUE(TEXT("The parent row draws unchecked after the clearing click"), FModularTestRunnerWindowTestAccessor::GetCheckState(*Runner, Suite) == ECheckBoxState::Unchecked);
		});
	});

	Describe(TEXT("AllItemsCheckbox"), [this]()
	{
		It(TEXT("Widget_AllItemsStateReflectsFilteredAggregate"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			// The all-items state folds every root, so the filter names the discovery-excluded fixture leaf: no live registry row can share that name and join the fold.
			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_TRUE(TEXT("Both run-by-default leaves start checked"), VisibleLeaf->IsChecked() && HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("FilterLeaf")));
			TEST_REQUIRE_TRUE(TEXT("The fixture leaf passes the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_REQUIRE_FALSE(TEXT("The other leaf is hidden by the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, HiddenLeaf));

			TEST_ASSERT_TRUE(TEXT("A uniformly checked filter scope reads checked"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Checked);

			VisibleLeaf->SetChecked(false);
			TEST_ASSERT_TRUE(TEXT("Unchecking the only filter-visible leaf reads unchecked, leaving the still-checked hidden leaf out of the fold"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Unchecked);
			TEST_ASSERT_TRUE(TEXT("The filter-hidden leaf stays checked while the all-items checkbox reads unchecked"), HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::GetEmpty());
			TEST_ASSERT_TRUE(TEXT("Clearing the filter folds both leaves and reads undetermined"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Undetermined);
		});

		It(TEXT("Widget_AllItemsCheckArmsOnlyFilterVisibleRows"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetCheckStateForAllItems(*Runner, false);
			TEST_ASSERT_TRUE(TEXT("Both leaves start unchecked before the all-items check"), !VisibleLeaf->IsChecked() && !HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("FilterLeaf")));
			TEST_REQUIRE_TRUE(TEXT("The fixture leaf passes the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_REQUIRE_FALSE(TEXT("The other leaf is hidden by the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, HiddenLeaf));

			FModularTestRunnerWindowTestAccessor::OnAllItemsCheckStateChanged(*Runner, ECheckBoxState::Checked);
			TEST_ASSERT_TRUE(TEXT("The all-items check arms the filter-visible leaf"), VisibleLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("The all-items check leaves the filter-hidden leaf unarmed"), HiddenLeaf->IsChecked());
		});

		It(TEXT("Widget_AllItemsUncheckClearsHiddenRowsToo"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_TRUE(TEXT("Both run-by-default leaves start checked"), VisibleLeaf->IsChecked() && HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("FilterLeaf")));
			TEST_REQUIRE_TRUE(TEXT("The fixture leaf passes the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_REQUIRE_FALSE(TEXT("The other leaf is hidden by the active filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, HiddenLeaf));
			TEST_ASSERT_TRUE(TEXT("The filter-hidden leaf is still checked before the all-items uncheck"), HiddenLeaf->IsChecked());

			FModularTestRunnerWindowTestAccessor::OnAllItemsCheckStateChanged(*Runner, ECheckBoxState::Unchecked);
			TEST_ASSERT_FALSE(TEXT("The all-items uncheck clears the filter-visible leaf"), VisibleLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("The all-items uncheck reaches the filter-hidden leaf too"), HiddenLeaf->IsChecked());
		});

		It(TEXT("Widget_AllItemsPartialClickArmsEveryVisibleRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> CheckedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> UncheckedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());

			UncheckedLeaf->SetChecked(false);

			Suite->AddChild(CheckedLeaf);
			Suite->AddChild(UncheckedLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			// An empty filter still has to be applied: the check dispatch reads the visibility map, which starts unbuilt.
			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::GetEmpty());

			const TSharedPtr<SCheckBox> HeaderCheckbox = FindHeaderCheckbox(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tree header hosts an all-items checkbox"), HeaderCheckbox.IsValid());

			HeaderCheckbox->SlatePrepass();

			TEST_REQUIRE_TRUE(TEXT("The mixed tree renders the all-items checkbox partially checked"), HeaderCheckbox->GetCheckedState() == ECheckBoxState::Undetermined);

			HeaderCheckbox->ToggleCheckedState();

			TEST_ASSERT_TRUE(TEXT("Clicking a partial all-items checkbox arms the already-checked leaf instead of clearing it"), CheckedLeaf->IsChecked());
			TEST_ASSERT_TRUE(TEXT("Clicking a partial all-items checkbox arms the unchecked leaf"), UncheckedLeaf->IsChecked());
		});

		It(TEXT("Widget_AllItemsDisablesWhenFilterHidesEveryCheckableRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("FilterLeaf")));
			const TOptional<bool> EnabledWithMatch = GetHeaderCheckboxEnabled(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tree header hosts an all-items checkbox"), EnabledWithMatch.IsSet());
			TEST_ASSERT_TRUE(TEXT("A filter that still shows a checkable row leaves the all-items checkbox enabled"), EnabledWithMatch.GetValue());

			FModularTestRunnerWindowTestAccessor::OnFilterTextChanged(*Runner, FText::FromString(TEXT("ZzzMatchesNoRow")));
			TEST_ASSERT_FALSE(TEXT("The fixture leaf no longer passes the filter"), FModularTestRunnerWindowTestAccessor::DoesItemPassFilter(*Runner, VisibleLeaf));
			TEST_ASSERT_TRUE(TEXT("The filtered-out rows stay checked, so the tree still holds checkable content"), VisibleLeaf->IsChecked() && HiddenLeaf->IsChecked());

			const TOptional<bool> EnabledWithoutMatch = GetHeaderCheckboxEnabled(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tree header still hosts an all-items checkbox"), EnabledWithoutMatch.IsSet());
			TEST_ASSERT_FALSE(TEXT("A filter that hides every checkable row disables the all-items checkbox rather than leaving an inert one"), EnabledWithoutMatch.GetValue());

			TEST_ASSERT_TRUE(TEXT("An empty filter scope reads unchecked"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Unchecked);
		});

		It(TEXT("Widget_AllItemsFoldIgnoresContextExcludedLeaf"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> ApplicableLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> ExcludedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIServerOnlyTest>());
			Suite->AddChild(ApplicableLeaf);
			Suite->AddChild(ExcludedLeaf);

			TEST_REQUIRE_TRUE(TEXT("The smoke leaf is context-applicable and armed in the editor host"), ApplicableLeaf->IsValid() && ApplicableLeaf->IsChecked());
			TEST_REQUIRE_FALSE(TEXT("The server-only leaf is context-excluded in the editor host"), ExcludedLeaf->IsValid());
			TEST_REQUIRE_TRUE(TEXT("The context-excluded leaf is still born checked, so only its validity can keep it out of the fold"), ExcludedLeaf->IsChecked());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_TRUE(TEXT("No filter has been built, so the excluded leaf sits inside the fold's visibility scope and only its validity can keep it out"), FModularTestRunnerWindowTestAccessor::GetFilteredRootItems(*Runner).IsEmpty());

			TEST_ASSERT_TRUE(TEXT("An unfiltered fold reads checked, leaving the context-excluded leaf out of the aggregate"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Checked);

			// Both leaves checked reads checked either way; only a diverging excluded leaf can prove the fold gates on validity.
			ExcludedLeaf->SetChecked(false);
			TEST_REQUIRE_FALSE(TEXT("The context-excluded leaf takes the uncheck"), ExcludedLeaf->IsChecked());

			TEST_ASSERT_TRUE(TEXT("An excluded leaf whose state diverges from the fold still stays out of it"), FModularTestRunnerWindowTestAccessor::GetAllItemsCheckState(*Runner) == ECheckBoxState::Checked);
		});
	});

	Describe(TEXT("OnGenerateRow"), [this]()
	{
		It(TEXT("Widget_UnmountedAndMountFailedRowsDisableCheckbox"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);
			const TSharedPtr<FPluginItem> MountFailedPlugin = MakePlugin(TEXT("MountFailedPlugin"), EPluginMountState::MountFailed);
			const TSharedPtr<FPluginItem> UnmountingPlugin = MakePlugin(TEXT("UnmountingPlugin"), EPluginMountState::Unmounting);
			const TSharedPtr<FPluginItem> UnmountFailedPlugin = MakePlugin(TEXT("UnmountFailedPlugin"), EPluginMountState::UnmountFailed);

			const TSharedPtr<FPluginItem> MountedPlugin = MakePlugin(TEXT("MountedPlugin"), EPluginMountState::Mounted);
			MountedPlugin->AddChild(MakeSuiteItem());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TOptional<bool> UnmountedEnabled = GetRowCheckboxEnabled(*Runner, UnmountedPlugin);
			TEST_REQUIRE_TRUE(TEXT("The unmounted plugin row has a checkbox"), UnmountedEnabled.IsSet());
			TEST_ASSERT_FALSE(TEXT("An unmounted plugin row renders a disabled checkbox"), UnmountedEnabled.GetValue());

			const TOptional<bool> MountFailedEnabled = GetRowCheckboxEnabled(*Runner, MountFailedPlugin);
			TEST_REQUIRE_TRUE(TEXT("The mount-failed plugin row has a checkbox"), MountFailedEnabled.IsSet());
			TEST_ASSERT_FALSE(TEXT("A mount-failed plugin row renders a disabled checkbox"), MountFailedEnabled.GetValue());

			const TOptional<bool> UnmountingEnabled = GetRowCheckboxEnabled(*Runner, UnmountingPlugin);
			TEST_REQUIRE_TRUE(TEXT("The unmounting plugin row has a checkbox"), UnmountingEnabled.IsSet());
			TEST_ASSERT_FALSE(TEXT("A transitional unmounting plugin row renders a disabled checkbox"), UnmountingEnabled.GetValue());

			const TOptional<bool> UnmountFailedEnabled = GetRowCheckboxEnabled(*Runner, UnmountFailedPlugin);
			TEST_REQUIRE_TRUE(TEXT("The unmount-failed plugin row has a checkbox"), UnmountFailedEnabled.IsSet());
			TEST_ASSERT_FALSE(TEXT("An unmount-failed plugin row renders a disabled checkbox"), UnmountFailedEnabled.GetValue());

			const TOptional<bool> MountedEnabled = GetRowCheckboxEnabled(*Runner, MountedPlugin);
			TEST_REQUIRE_TRUE(TEXT("The mounted plugin row has a checkbox"), MountedEnabled.IsSet());
			TEST_ASSERT_TRUE(TEXT("A mounted plugin with tests renders an enabled checkbox"), MountedEnabled.GetValue());
		});
	});

	Describe(TEXT("ContextExclusionRendering"), [this]()
	{
		It(TEXT("Widget_ContextExcludedCheckedRowRendersDisabled"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			// A Server-required test under the Editor fixture suite cannot run in the editor host, yet arms run-by-default.
			const TSharedPtr<FTestCaseItem> ExcludedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIServerOnlyTest>());
			const TSharedPtr<FTestCaseItem> ApplicableLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());

			TEST_REQUIRE_TRUE(TEXT("The server-only leaf is context-excluded in the editor host"), !ExcludedLeaf->IsValid());
			TEST_REQUIRE_TRUE(TEXT("The smoke leaf is context-applicable in the editor host"), ApplicableLeaf->IsValid());
			TEST_ASSERT_TRUE(TEXT("The context-excluded leaf still arms by default, so its row is checked-but-excluded"), ExcludedLeaf->IsChecked());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_FALSE(TEXT("A context-excluded checked leaf renders a disabled row"), GetRowEnabled(*Runner, ExcludedLeaf));
			TEST_ASSERT_TRUE(TEXT("A context-applicable checked leaf renders an enabled row"), GetRowEnabled(*Runner, ApplicableLeaf));
		});

		It(TEXT("SuiteRow_ContextSupportGatesSuiteValidity"), [this]()
		{
			// Suite header rows have no per-test required context; they grey purely on whether their supported set overlaps this process.
			const TSharedPtr<FSuiteItem> ServerOnlySuite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUIServerOnlySuite>());
			const TSharedPtr<FSuiteItem> EditorSuite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>());

			TEST_ASSERT_FALSE(TEXT("A Server-only suite row reads invalid in the editor host"), ServerOnlySuite->IsValid());
			TEST_ASSERT_TRUE(TEXT("An Editor-supporting suite row reads valid in the editor host"), EditorSuite->IsValid());
		});
	});

	Describe(TEXT("OnGetCheckedTestsCount"), [this]()
	{
		It(TEXT("Widget_RunCountLabelTracksCheckedState"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_EQUAL_STRING(TEXT("The count label counts the checked test only"), FModularTestRunnerWindowTestAccessor::OnGetCheckedTestsCount(*Runner).ToString(), TEXT("1"));

			Leaf->SetChecked(false);
			TEST_ASSERT_EQUAL_STRING(TEXT("Unchecking the only test zeroes the count label"), FModularTestRunnerWindowTestAccessor::OnGetCheckedTestsCount(*Runner).ToString(), TEXT("0"));

			Leaf->SetChecked(true);
			TEST_ASSERT_EQUAL_STRING(TEXT("Re-checking the test restores the count label"), FModularTestRunnerWindowTestAccessor::OnGetCheckedTestsCount(*Runner).ToString(), TEXT("1"));
		});

		It(TEXT("Widget_RunCountCacheArmsAndFollowsSameFrameToggles"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			TEST_REQUIRE_TRUE(TEXT("The fixture rebuild leaves the cache disarmed, so the first read is a real walk"), FModularTestRunnerWindowTestAccessor::GetRunConfigCountsCacheFrame(*ViewModel) != GFrameCounter);
			TEST_REQUIRE_EQUAL_INT(TEXT("The first read computes the count"), ViewModel->GetCheckedTestItemsCount(), 1);
			TEST_ASSERT_TRUE(TEXT("The first read arms the frame-stamped cache"), FModularTestRunnerWindowTestAccessor::GetRunConfigCountsCacheFrame(*ViewModel) == GFrameCounter);

			// No frame advances inside this It, so only the check revision can keep this read honest.
			Leaf->SetChecked(false);
			TEST_ASSERT_EQUAL_INT(TEXT("A same-frame toggle is never served the cached count"), ViewModel->GetCheckedTestItemsCount(), 0);

			ViewModel->InvalidateRunConfigCounts();
			TEST_ASSERT_TRUE(TEXT("An explicit invalidation disarms the cache"), FModularTestRunnerWindowTestAccessor::GetRunConfigCountsCacheFrame(*ViewModel) != GFrameCounter);
			TEST_ASSERT_EQUAL_INT(TEXT("The next read recomputes"), ViewModel->GetCheckedTestItemsCount(), 0);
			TEST_ASSERT_TRUE(TEXT("The recompute re-arms the cache"), FModularTestRunnerWindowTestAccessor::GetRunConfigCountsCacheFrame(*ViewModel) == GFrameCounter);
		});
	});

	Describe(TEXT("OnSelectionChanged"), [this]()
	{
		It(TEXT("Widget_SelectionPopulatesDetailsAndLogList"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Leaf->AddMessageLog(FTestLogMessage{ TEXT("selection log entry"), EAutomationEventType::Info });

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, Leaf);

			TEST_ASSERT_TRUE(TEXT("Selection records the selected item"), FModularTestRunnerWindowTestAccessor::GetSelectedItem(*Runner) == Leaf);

			const TArray<TSharedRef<FTestLogMessage>>& Logs = FModularTestRunnerWindowTestAccessor::GetMessageLogs(*Runner);
			TEST_REQUIRE_EQUAL_INT(TEXT("Selection populates the log list with the item's messages"), Logs.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The populated log line is the selected item's message"), Logs[0]->Text, TEXT("selection log entry"));

			UObject* Details = FModularTestRunnerWindowTestAccessor::GetSelectedDetailsObject(*Runner);
			TEST_REQUIRE_TRUE(TEXT("Selection populates the details panel"), Details != nullptr);
			TEST_ASSERT_TRUE(TEXT("The details object matches the selected item type"), Details->IsA<UTestCaseDetailsObject>());
		});

		It(TEXT("Widget_SelectionWithErrorLogAutoExpandsLogPanel"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FTestCaseItem> FailedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			FailedLeaf->AddMessageLog(FTestLogMessage{ TEXT("mount failed"), EAutomationEventType::Error });

			const TSharedPtr<FTestCaseItem> CleanLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_FALSE(TEXT("The log panel starts collapsed"), FModularTestRunnerWindowTestAccessor::IsLogPanelExpanded(*Runner));

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, FailedLeaf);
			TEST_ASSERT_TRUE(TEXT("Selecting an item with an Error log auto-expands the panel"), FModularTestRunnerWindowTestAccessor::IsLogPanelExpanded(*Runner));

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, CleanLeaf);
			TEST_ASSERT_FALSE(TEXT("Selecting a clean item afterward collapses the panel again"), FModularTestRunnerWindowTestAccessor::IsLogPanelExpanded(*Runner));
		});
	});

	Describe(TEXT("DetailsPanelToggle"), [this]()
	{
		It(TEXT("Widget_DetailsPanelHiddenByDefaultAndToggles"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<bool> SavedDetailsPanelState = ReadPersistedDetailsPanelState();
			ClearPersistedDetailsPanelState();
			ON_SCOPE_EXIT
			{
				RestorePersistedDetailsPanelState(SavedDetailsPanelState);
			};

			// The window has to be built after the clear so Construct reads the cleared config rather than a state this It never set.
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_FALSE(TEXT("The details panel starts hidden"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));

			FModularTestRunnerWindowTestAccessor::ToggleDetailsPanel(*Runner);
			TEST_ASSERT_TRUE(TEXT("Toggling shows the details panel"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));

			const TOptional<bool> PersistedWhenShown = ReadPersistedDetailsPanelState();
			TEST_REQUIRE_TRUE(TEXT("Showing the panel writes the editor config"), PersistedWhenShown.IsSet());
			TEST_ASSERT_TRUE(TEXT("The persisted state matches the shown panel"), PersistedWhenShown.GetValue());

			FModularTestRunnerWindowTestAccessor::ToggleDetailsPanel(*Runner);
			TEST_ASSERT_FALSE(TEXT("Toggling again hides it"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));

			const TOptional<bool> PersistedWhenHidden = ReadPersistedDetailsPanelState();
			TEST_REQUIRE_TRUE(TEXT("Hiding the panel writes the editor config too"), PersistedWhenHidden.IsSet());
			TEST_ASSERT_FALSE(TEXT("The persisted state matches the hidden panel"), PersistedWhenHidden.GetValue());
		});

		It(TEXT("Widget_DetailsPanelPopulatesWhileHidden"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<bool> SavedDetailsPanelState = ReadPersistedDetailsPanelState();
			ClearPersistedDetailsPanelState();
			ON_SCOPE_EXIT
			{
				RestorePersistedDetailsPanelState(SavedDetailsPanelState);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_FALSE(TEXT("The details panel is hidden before the selection"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, Leaf);

			// A hidden panel still tracks the selection, so opening it later shows the current row instead of an empty view.
			UObject* Details = FModularTestRunnerWindowTestAccessor::GetSelectedDetailsObject(*Runner);
			TEST_REQUIRE_TRUE(TEXT("Selection populates the details panel while it is hidden"), Details != nullptr);
			TEST_ASSERT_TRUE(TEXT("The details object matches the selected item type"), Details->IsA<UTestCaseDetailsObject>());
			TEST_ASSERT_FALSE(TEXT("Populating the hidden panel never opens it"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));
		});

		It(TEXT("Widget_DetailsPanelRestoresPersistedVisibleState"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<bool> SavedDetailsPanelState = ReadPersistedDetailsPanelState();
			WritePersistedDetailsPanelState(true);
			ON_SCOPE_EXIT
			{
				RestorePersistedDetailsPanelState(SavedDetailsPanelState);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_TRUE(TEXT("A persisted shown state loads the panel visible"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));
			TEST_ASSERT_TRUE(TEXT("The loaded state maps the details slot to visible"), FModularTestRunnerWindowTestAccessor::GetDetailsPanelVisibility(*Runner) == EVisibility::Visible);

			const TSharedPtr<SCheckBox> ToggleCheckbox = FModularTestRunnerWindowTestAccessor::GetDetailsToggleCheckbox(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The toolbar hosts a details toggle"), ToggleCheckbox.IsValid());

			ToggleCheckbox->SlatePrepass();
			TEST_ASSERT_TRUE(TEXT("The toolbar toggle renders checked while the panel is shown"), ToggleCheckbox->GetCheckedState() == ECheckBoxState::Checked);

			ToggleCheckbox->ToggleCheckedState();

			TEST_ASSERT_FALSE(TEXT("Clicking the real toolbar toggle hides the panel"), FModularTestRunnerWindowTestAccessor::IsDetailsPanelVisible(*Runner));
			TEST_ASSERT_TRUE(TEXT("Hiding the panel maps the details slot to collapsed"), FModularTestRunnerWindowTestAccessor::GetDetailsPanelVisibility(*Runner) == EVisibility::Collapsed);
		});
	});

	Describe(TEXT("OnContextMenuOpening"), [this]()
	{
		It(TEXT("Widget_ContextMenuContentsPerRowTypeAndMountState"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedPtr<FPluginItem> MountedPlugin = MakePlugin(TEXT("MountedPlugin"), EPluginMountState::Mounted);
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);
			const TSharedPtr<FPluginItem> UnmountingPlugin = MakePlugin(TEXT("UnmountingPlugin"), EPluginMountState::Unmounting);
			const TSharedPtr<FPluginItem> UnmountFailedPlugin = MakePlugin(TEXT("UnmountFailedPlugin"), EPluginMountState::UnmountFailed);
			const TSharedPtr<FSuiteItem> Suite = MakeSuiteItem();
			const TSharedPtr<FTestCaseItem> Test = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TArray<FString> MountedLabels = CollectContextMenuEntryLabels(*Runner, MountedPlugin);
			TEST_ASSERT_TRUE(TEXT("A mounted plugin offers Unmount and Copy Name, not Mount"), MountedLabels.Contains(TEXT("Unmount")) && MountedLabels.Contains(TEXT("Copy Name")) && !MountedLabels.Contains(TEXT("Mount")));

			const TArray<FString> UnmountedLabels = CollectContextMenuEntryLabels(*Runner, UnmountedPlugin);
			TEST_ASSERT_TRUE(TEXT("An unmounted plugin offers Mount and Copy Name, not Unmount"), UnmountedLabels.Contains(TEXT("Mount")) && UnmountedLabels.Contains(TEXT("Copy Name")) && !UnmountedLabels.Contains(TEXT("Unmount")));

			const TArray<FString> UnmountingLabels = CollectContextMenuEntryLabels(*Runner, UnmountingPlugin);
			TEST_ASSERT_TRUE(TEXT("A transitional unmounting plugin offers Copy Name but neither Mount nor Unmount"), UnmountingLabels.Contains(TEXT("Copy Name")) && !UnmountingLabels.Contains(TEXT("Mount")) && !UnmountingLabels.Contains(TEXT("Unmount")));

			const TArray<FString> UnmountFailedLabels = CollectContextMenuEntryLabels(*Runner, UnmountFailedPlugin);
			TEST_ASSERT_TRUE(TEXT("An unmount-failed plugin offers Mount to retry and Copy Name, not Unmount"), UnmountFailedLabels.Contains(TEXT("Mount")) && UnmountFailedLabels.Contains(TEXT("Copy Name")) && !UnmountFailedLabels.Contains(TEXT("Unmount")));

			const TArray<FString> SuiteLabels = CollectContextMenuEntryLabels(*Runner, Suite);
			TEST_ASSERT_TRUE(TEXT("A suite offers Copy Name and Open in IDE, no mount action"), SuiteLabels.Contains(TEXT("Copy Name")) && SuiteLabels.Contains(TEXT("Open in IDE")) && !SuiteLabels.Contains(TEXT("Mount")) && !SuiteLabels.Contains(TEXT("Unmount")));

			const TArray<FString> TestLabels = CollectContextMenuEntryLabels(*Runner, Test);
			TEST_ASSERT_TRUE(TEXT("A test offers Copy Name, its CLI Copy command and Open in IDE"), TestLabels.Contains(TEXT("Copy Name")) && TestLabels.Contains(TEXT("Copy command")) && TestLabels.Contains(TEXT("Open in IDE")));
		});
	});

	Describe(TEXT("LogTextBox"), [this]()
	{
		It(TEXT("Widget_SelectionFillsReadOnlyLogText"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Leaf->AddMessageLog(FTestLogMessage{ TEXT("first result line"), EAutomationEventType::Info });
			Leaf->AddMessageLog(FTestLogMessage{ TEXT("second result line"), EAutomationEventType::Error });

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, Leaf);

			const FString Expected = FString(TEXT("first result line")) + LINE_TERMINATOR + TEXT("second result line");
			const FString Normalized = FModularTestRunnerWindowTestAccessor::GetLogText(*Runner).Replace(TEXT("\r\n"), TEXT("\n"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Selection joins the item's messages into the log text box"), Normalized, Expected.Replace(TEXT("\r\n"), TEXT("\n")));
		});
	});

	Describe(TEXT("OnDataChanged"), [this]()
	{
		It(TEXT("Widget_LogPanelAppendsOnDataChange"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OnSelectionChanged(*Runner, Leaf);
			const int32 LogCountBefore = FModularTestRunnerWindowTestAccessor::GetMessageLogs(*Runner).Num();

			Leaf->AddMessageLog(FTestLogMessage{ TEXT("appended on data change"), EAutomationEventType::Info });
			ViewModel->OnDataChanged.Broadcast();

			const TArray<TSharedRef<FTestLogMessage>>& Logs = FModularTestRunnerWindowTestAccessor::GetMessageLogs(*Runner);
			TEST_ASSERT_EQUAL_INT(TEXT("The log list grows by the appended message on data change"), Logs.Num(), LogCountBefore + 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The appended message is the newest log line"), Logs.Last()->Text, TEXT("appended on data change"));
		});
	});

	Describe(TEXT("RunButtonMountMode"), [this]()
	{
		It(TEXT("Widget_MountButtonLabelReadsMountForMountableSelection"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetTreeSelection(*Runner, UnmountedPlugin);

			TEST_ASSERT_EQUAL_STRING(TEXT("A mountable selection morphs the button label"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString(), TEXT("Mount (1)"));
		});

		It(TEXT("Widget_MountButtonLabelReadsRunCountOtherwise"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_EQUAL_STRING(TEXT("No mountable selection keeps the bare run count"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString(), TEXT("1"));
		});

		It(TEXT("Widget_RunButtonIconTintTracksTheButtonMode"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_ASSERT_TRUE(TEXT("An idle run-mode button tints its play icon green"), FModularTestRunnerWindowTestAccessor::GetRunAutomationIconColor(*Runner) == FStyleColors::AccentGreen);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			TEST_ASSERT_TRUE(TEXT("A live run queues rather than plays, so the tint drops"), FModularTestRunnerWindowTestAccessor::GetRunAutomationIconColor(*Runner) == FSlateColor::UseForeground());

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, false);
			FModularTestRunnerWindowTestAccessor::SetTreeSelection(*Runner, UnmountedPlugin);

			// Asserting the label beside the tint is what keeps the two from ever disagreeing about which mode the button is in.
			TEST_REQUIRE_EQUAL_STRING(TEXT("The selection puts the button in mount mode"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString(), TEXT("Mount (1)"));
			TEST_ASSERT_TRUE(TEXT("Mount mode leaves the icon untinted"), FModularTestRunnerWindowTestAccessor::GetRunAutomationIconColor(*Runner) == FSlateColor::UseForeground());
		});

		It(TEXT("Widget_MountButtonEnabledInMountMode"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetTreeSelection(*Runner, UnmountedPlugin);

			// The wall lives in MountPlugins' dispatch-busy guard, not the enable; parity with the Mount all button.
			TEST_ASSERT_TRUE(TEXT("Mount mode enables the button in-host"), FModularTestRunnerWindowTestAccessor::IsRunButtonEnabled(*Runner));

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			TEST_ASSERT_TRUE(TEXT("A live run keeps mounting available; the registration parks until the run boundary"), FModularTestRunnerWindowTestAccessor::IsRunButtonEnabled(*Runner));
		});

		It(TEXT("Widget_Mount_RequestDuringARunParksAsMountQueued"), [this]()
		{
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*ViewModel, true);
			ViewModel->MountPlugins({ UnmountedPlugin });

			// The row must not silently swallow the request, nor claim a download the parked request never started.
			TEST_ASSERT_TRUE(TEXT("A mount request during a run parks the row as MountQueued"), UnmountedPlugin->GetMountState() == EPluginMountState::MountQueued);
		});
	});

	// The backend flip that consumes these lives behind SetBackend's dispatch-busy guard, so the tree round trip is proven here instead.
	Describe(TEXT("CheckedTestKeys"), [this]()
	{
		It(TEXT("CheckedTestKeys_CaptureCollectsOnlyCheckedLeaves"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakePlugin(TEXT("Plugin"), EPluginMountState::Mounted);
			const TSharedPtr<FSuiteItem> Suite = MakeSuiteItem();
			Plugin->AddChild(Suite);

			const TSharedPtr<FTestCaseItem> CheckedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> ClearedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			Suite->AddChild(CheckedLeaf);
			Suite->AddChild(ClearedLeaf);

			CheckedLeaf->SetChecked(true);
			ClearedLeaf->SetChecked(false);
			Suite->SetChecked(true);

			const TSet<FName> Captured = ModularTestRunnerUICore::CaptureCheckedTestKeys({ Plugin });

			TEST_ASSERT_EQUAL_INT(TEXT("Only the checked leaf is captured"), Captured.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The captured key names the checked leaf"), Captured.Contains(CheckedLeaf->GetPathKey()));
			TEST_ASSERT_FALSE(TEXT("The cleared leaf is left out"), Captured.Contains(ClearedLeaf->GetPathKey()));
			TEST_ASSERT_FALSE(TEXT("A checked container row is not a dispatchable leaf, so it is left out"), Captured.Contains(Suite->GetPathKey()));
		});

		It(TEXT("CheckedTestKeys_ApplyRestoresCapturedSelectionAndClearsTheRest"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakePlugin(TEXT("Plugin"), EPluginMountState::Mounted);
			const TSharedPtr<FSuiteItem> Suite = MakeSuiteItem();
			Plugin->AddChild(Suite);

			const TSharedPtr<FTestCaseItem> KeptLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> RearmedLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUIFilterLeafTest>());
			Suite->AddChild(KeptLeaf);
			Suite->AddChild(RearmedLeaf);

			KeptLeaf->SetChecked(true);
			RearmedLeaf->SetChecked(false);

			const TSet<FName> Captured = ModularTestRunnerUICore::CaptureCheckedTestKeys({ Plugin });

			// A rebuild re-checks the whole run-by-default set, which is the state the reapply has to undo.
			KeptLeaf->SetChecked(true);
			RearmedLeaf->SetChecked(true);

			ModularTestRunnerUICore::ApplyCheckedTestKeys({ Plugin }, Captured);

			TEST_ASSERT_TRUE(TEXT("A captured leaf comes back checked"), KeptLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("A leaf the user had cleared does not survive the rebuild's defaults"), RearmedLeaf->IsChecked());
		});

		It(TEXT("CheckedTestKeys_ApplyDropsKeysTheTreeNoLongerCarries"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakePlugin(TEXT("Plugin"), EPluginMountState::Mounted);
			const TSharedPtr<FSuiteItem> Suite = MakeSuiteItem();
			Plugin->AddChild(Suite);

			const TSharedPtr<FTestCaseItem> SurvivingLeaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(SurvivingLeaf);

			SurvivingLeaf->SetChecked(false);

			TSet<FName> CapturedKeys;
			CapturedKeys.Add(SurvivingLeaf->GetPathKey());
			CapturedKeys.Add(FName(TEXT("ModularTest.Plugin.GoneSuite.GoneTest")));

			ModularTestRunnerUICore::ApplyCheckedTestKeys({ Plugin }, CapturedKeys);

			TEST_ASSERT_TRUE(TEXT("A key the rebuilt tree still carries is reapplied"), SurvivingLeaf->IsChecked());
			TEST_ASSERT_EQUAL_INT(TEXT("A key naming a row the rebuild dropped adds no row back"), Suite->GetChildren().Num(), 1);
		});
	});

	Describe(TEXT("RunManifest"), [this]()
	{
		It(TEXT("Manifest_GroupsDispatchedRowsAndAddsLifecyclePairs"), [this]()
		{
			const FString SuiteDisplayName = GetDefault<UModularTestRunnerUISuite>()->GetDisplayName().ToString();
			const TSharedPtr<FTestCaseItem> LeafA = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> LeafB = MakeShared<FTestCaseItem>(TEXT("PluginB"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());

			const FString PathA = ModularTestRunnerUICore::MakeRegisteredTestPath(LeafA);
			const FString PathB = ModularTestRunnerUICore::MakeRegisteredTestPath(LeafB);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The first leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, PathA, LeafA));
			TEST_REQUIRE_TRUE(TEXT("The second leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, PathB, LeafB));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(PathA));
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(PathB));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { LeafA, LeafB }, IsApplicable);

			const auto FindRow = [&Manifest](const FString& BroadcastKey, ModularTestRunnerUICore::ERunManifestRowKind Kind) -> const ModularTestRunnerUICore::FRunManifestRow*
			{
				return Manifest.Rows.FindByPredicate([&BroadcastKey, Kind](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.BroadcastKey == BroadcastKey && Row.Kind == Kind; });
			};

			TEST_ASSERT_EQUAL_INT(TEXT("Two dispatched tests in two suite buckets produce two test rows plus two lifecycle pairs"), Manifest.Rows.Num(), 6);

			const ModularTestRunnerUICore::FRunManifestRow* TestRowA = FindRow(ModularTestRunnerUICore::MakeBroadcastKey(PathA), ModularTestRunnerUICore::ERunManifestRowKind::Test);
			TEST_REQUIRE_TRUE(TEXT("The first leaf lands a test row keyed by its broadcast key"), TestRowA != nullptr);
			TEST_ASSERT_TRUE(TEXT("The test row is marked dispatched"), TestRowA->Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched);
			TEST_ASSERT_EQUAL_STRING(TEXT("The test row carries the leaf display name"), TestRowA->DisplayName, LeafA->GetDisplayName());
			TEST_ASSERT_EQUAL_STRING(TEXT("The test row carries its suite display name"), TestRowA->SuiteDisplayName, SuiteDisplayName);
			TEST_ASSERT_EQUAL_STRING(TEXT("The test row carries its plugin name"), TestRowA->PluginName, TEXT("PluginA"));

			const FString SetupKeyA = ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.PluginA.%ls.SuiteSetup"), *SuiteDisplayName));
			const FString TeardownKeyB = ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.PluginB.%ls.SuiteTeardown"), *SuiteDisplayName));
			TEST_ASSERT_TRUE(TEXT("The first bucket carries a SuiteSetup row on the executor's lifecycle key"), FindRow(SetupKeyA, ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup) != nullptr);
			TEST_ASSERT_TRUE(TEXT("The second bucket carries a SuiteTeardown row on the executor's lifecycle key"), FindRow(TeardownKeyB, ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown) != nullptr);
		});

		It(TEXT("Manifest_CarriesContextExcludedCheckedRowsAsNotDispatched"), [this]()
		{
			const TSharedPtr<FTestCaseItem> SmokeLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> ServerLeaf = MakeShared<FTestCaseItem>(TEXT("ServerPlugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUIServerOnlyTest>());
			TEST_REQUIRE_FALSE(TEXT("The Server-required leaf is not applicable in this host"), ServerLeaf->IsValid());

			const FString SmokePath = ModularTestRunnerUICore::MakeRegisteredTestPath(SmokeLeaf);
			const FString ServerPath = ModularTestRunnerUICore::MakeRegisteredTestPath(ServerLeaf);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The smoke leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, SmokePath, SmokeLeaf));
			TEST_REQUIRE_TRUE(TEXT("The server leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, ServerPath, ServerLeaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(SmokePath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { SmokeLeaf, ServerLeaf }, IsApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("One dispatched test, its lifecycle pair, and one excluded row"), Manifest.Rows.Num(), 4);

			const ModularTestRunnerUICore::FRunManifestRow* ExcludedRow = Manifest.Rows.FindByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded; });
			TEST_REQUIRE_TRUE(TEXT("The checked but context-excluded leaf is carried as a not-dispatched row"), ExcludedRow != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The excluded row names the leaf"), ExcludedRow->DisplayName, ServerLeaf->GetDisplayName());
			TEST_ASSERT_EQUAL_STRING(TEXT("The excluded row keeps its plugin"), ExcludedRow->PluginName, TEXT("ServerPlugin"));
			TEST_ASSERT_TRUE(TEXT("A not-dispatched row carries no broadcast key, so no result can route to it"), ExcludedRow->BroadcastKey.IsEmpty());

			const bool bHasServerLifecycleRow = Manifest.Rows.ContainsByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.PluginName == TEXT("ServerPlugin") && Row.Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test; });
			TEST_ASSERT_FALSE(TEXT("A bucket with nothing dispatched earns no lifecycle rows"), bHasServerLifecycleRow);
		});

		It(TEXT("Manifest_CarriesCollisionCasualtiesAsNotDispatched"), [this]()
		{
			const TSharedPtr<FTestCaseItem> SpaceLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>(), TEXT("My Test"));
			const TSharedPtr<FTestCaseItem> UnderscoreLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>(), TEXT("My_Test"));

			const FString SpacePath = ModularTestRunnerUICore::MakeRegisteredTestPath(SpaceLeaf);
			const FString UnderscorePath = ModularTestRunnerUICore::MakeRegisteredTestPath(UnderscoreLeaf);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The first leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, SpacePath, SpaceLeaf));
			TEST_REQUIRE_FALSE(TEXT("The colliding leaf is refused the shared key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, UnderscorePath, UnderscoreLeaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(SpacePath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { SpaceLeaf, UnderscoreLeaf }, IsApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("One dispatched test, its lifecycle pair, and one collision casualty"), Manifest.Rows.Num(), 4);

			const ModularTestRunnerUICore::FRunManifestRow* CasualtyRow = Manifest.Rows.FindByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded; });
			TEST_REQUIRE_TRUE(TEXT("The checked leaf whose key was refused is carried as a collision casualty"), CasualtyRow != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The casualty row names the refused leaf"), CasualtyRow->DisplayName, UnderscoreLeaf->GetDisplayName());
			TEST_ASSERT_TRUE(TEXT("A casualty carries no broadcast key, so it cannot render the winning row's results"), CasualtyRow->BroadcastKey.IsEmpty());
		});

		It(TEXT("Manifest_LifecycleKeyCollisionTwinsAreCarriedNotRouted"), [this]()
		{
			const TSharedPtr<FTestCaseItem> SpacedLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISpacedSuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> UnderscoredLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUIUnderscoredSuite>(), GetDefault<UModularTestRunnerUIFilterLeafTest>());

			const FString SpacedPath = ModularTestRunnerUICore::MakeRegisteredTestPath(SpacedLeaf);
			const FString UnderscoredPath = ModularTestRunnerUICore::MakeRegisteredTestPath(UnderscoredLeaf);

			// Distinct test names keep the TEST keys apart, so both leaves dispatch while their suites' lifecycle keys collide.
			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The spaced-suite leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, SpacedPath, SpacedLeaf));
			TEST_REQUIRE_TRUE(TEXT("The underscored-suite leaf registers a distinct broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, UnderscoredPath, UnderscoredLeaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(SpacedPath));
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(UnderscoredPath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { SpacedLeaf, UnderscoredLeaf }, IsApplicable);

			TArray<const ModularTestRunnerUICore::FRunManifestRow*> SetupRows;
			for (const ModularTestRunnerUICore::FRunManifestRow& Row : Manifest.Rows)
			{
				if (Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup)
				{
					SetupRows.Add(&Row);
				}
			}

			// The executor collides lifecycle registration on raw paths, so both twins dispatch a pair.
			TEST_REQUIRE_EQUAL_INT(TEXT("Both suite buckets carry a SuiteSetup row"), SetupRows.Num(), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("Two tests and two lifecycle pairs land"), Manifest.Rows.Num(), 6);

			const bool bOneRouted = (SetupRows[0]->Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched) != (SetupRows[1]->Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched);
			TEST_ASSERT_TRUE(TEXT("Exactly one twin owns the shared normalized key"), bOneRouted);

			const ModularTestRunnerUICore::FRunManifestRow* CollisionSetup = SetupRows[0]->Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded ? SetupRows[0] : SetupRows[1];
			TEST_ASSERT_TRUE(TEXT("The losing twin is marked a collision casualty"), CollisionSetup->Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded);
			TEST_ASSERT_TRUE(TEXT("The losing twin carries no routing key"), CollisionSetup->BroadcastKey.IsEmpty());
			TEST_ASSERT_FALSE(TEXT("The losing twin keeps its raw registered path"), CollisionSetup->RegisteredPath.IsEmpty());
		});

		It(TEXT("Manifest_TestNamedLikeLifecycleExcludesThePair"), [this]()
		{
			const TSharedPtr<FTestCaseItem> CollidingLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUILifecycleNamedTest>());

			const FString CollidingPath = ModularTestRunnerUICore::MakeRegisteredTestPath(CollidingLeaf);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The colliding leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, CollidingPath, CollidingLeaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(CollidingPath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { CollidingLeaf }, IsApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("The test and its refused lifecycle pair are all carried"), Manifest.Rows.Num(), 3);

			// The pair's keys would be ambiguous with the test's, so they are carried unkeyed rather than routed.
			for (const ModularTestRunnerUICore::FRunManifestRow& Row : Manifest.Rows)
			{
				if (Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::Test)
				{
					TEST_ASSERT_TRUE(TEXT("The test row keeps the shared key it owns"), Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched && !Row.BroadcastKey.IsEmpty());

					continue;
				}

				TEST_ASSERT_TRUE(TEXT("A lifecycle row the executor refused is carried as a collision casualty"), Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded);
				TEST_ASSERT_TRUE(TEXT("A refused lifecycle row carries no key, so the test's results cannot mislabel it"), Row.BroadcastKey.IsEmpty());
			}
		});

		It(TEXT("Core_ResetForRun_ResetsLifecycleForTheRunsTests"), [this]()
		{
			const TSharedPtr<FPluginItem> PluginRoot = MakeShared<FPluginItem>(TEXT("Plugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> Leaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());

			PluginRoot->AddChild(Suite);
			Suite->AddChild(Leaf);
			Leaf->SetChecked(false);

			Suite->SetStatus(EAutomationState::Fail);
			TEST_REQUIRE_TRUE(TEXT("The suite lifecycle is fail-sticky before the reset"), Suite->GetStatus() == EAutomationState::Fail);

			// A rerun dispatches by manifest, not by checked state; the run's suites must still start clean.
			ModularTestRunnerUICore::FRunTally Tally;
			TSet<FString> PluginNames;
			PluginNames.Add(TEXT("Plugin"));
			ModularTestRunnerUICore::ResetForRun(Tally, { PluginRoot }, { Leaf }, PluginNames);

			TEST_ASSERT_TRUE(TEXT("An unchecked test in the run still resets its suite's lifecycle"), Suite->GetStatus() != EAutomationState::Fail);
		});

		It(TEXT("Manifest_ExclusionLabelsNameTheReason"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("A dispatched row carries no exclusion label"), ModularTestRunnerUICore::DescribeManifestRowExclusion(ModularTestRunnerUICore::ERunManifestDispatch::Dispatched).IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("A context-excluded row names its reason"), ModularTestRunnerUICore::DescribeManifestRowExclusion(ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded), TEXT("not dispatched: context"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A collision casualty names its reason"), ModularTestRunnerUICore::DescribeManifestRowExclusion(ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded), TEXT("not dispatched: name collision"));
		});

		It(TEXT("Manifest_FirstErrorExcerptFlattensAndTruncates"), [this]()
		{
			TArray<FTestLogMessage> Entries;
			Entries.Add(FTestLogMessage{ TEXT("informational"), EAutomationEventType::Info });
			Entries.Add(FTestLogMessage{ TEXT("first\r\nerror line"), EAutomationEventType::Error });
			Entries.Add(FTestLogMessage{ TEXT("second error"), EAutomationEventType::Error });

			TEST_ASSERT_EQUAL_STRING(TEXT("The excerpt takes the first Error entry and flattens its line breaks"), ModularTestRunnerUICore::MakeFirstErrorExcerpt(Entries, 120), TEXT("first error line"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A tight budget truncates with an ellipsis"), ModularTestRunnerUICore::MakeFirstErrorExcerpt(Entries, 8), TEXT("first..."));

			TArray<FTestLogMessage> NoErrors;
			NoErrors.Add(FTestLogMessage{ TEXT("informational"), EAutomationEventType::Info });
			TEST_ASSERT_TRUE(TEXT("No Error entry yields no excerpt"), ModularTestRunnerUICore::MakeFirstErrorExcerpt(NoErrors, 120).IsEmpty());
		});

		It(TEXT("Scope_LabelFollowsTheCheckedShape"), [this]()
		{
			const auto MakeManifest = [](const TArray<TPair<const TCHAR*, const TCHAR*>>& NamesAndSuites) -> ModularTestRunnerUICore::FRunManifest
			{
				ModularTestRunnerUICore::FRunManifest Manifest;

				for (const TPair<const TCHAR*, const TCHAR*>& NameAndSuite : NamesAndSuites)
				{
					ModularTestRunnerUICore::FRunManifestRow Row;
					Row.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.%ls.%ls"), NameAndSuite.Value, NameAndSuite.Key);
					Row.DisplayName = NameAndSuite.Key;
					Row.SuiteDisplayName = NameAndSuite.Value;
					Row.PluginName = TEXT("Plugin");
					Manifest.Rows.Add(Row);
				}

				return Manifest;
			};

			TEST_ASSERT_TRUE(TEXT("An empty dispatch has no scope"), ModularTestRunnerUICore::ComputeRunScopeLabel(MakeManifest({})).IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("A single test names the tab after itself"), ModularTestRunnerUICore::ComputeRunScopeLabel(MakeManifest({ { TEXT("SoleTest"), TEXT("SuiteA") } })), TEXT("SoleTest"));
			TEST_ASSERT_EQUAL_STRING(TEXT("One suite's tests name the tab after the suite"), ModularTestRunnerUICore::ComputeRunScopeLabel(MakeManifest({ { TEXT("TestA"), TEXT("SuiteA") }, { TEXT("TestB"), TEXT("SuiteA") } })), TEXT("SuiteA"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Tests across suites fall back to a count"), ModularTestRunnerUICore::ComputeRunScopeLabel(MakeManifest({ { TEXT("TestA"), TEXT("SuiteA") }, { TEXT("TestB"), TEXT("SuiteB") }, { TEXT("TestC"), TEXT("SuiteB") } })), TEXT("3 tests"));

			// Suite setups and teardowns dispatch, run and can fail, so the fallback counts them as tests.
			ModularTestRunnerUICore::FRunManifest PhaseManifest = MakeManifest({ { TEXT("TestA"), TEXT("SuiteA") }, { TEXT("TestB"), TEXT("SuiteB") } });
			const auto AddPhaseRow = [&PhaseManifest](const TCHAR* Suite, const TCHAR* Name, ModularTestRunnerUICore::ERunManifestRowKind Kind)
			{
				ModularTestRunnerUICore::FRunManifestRow PhaseRow;
				PhaseRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.%ls.%ls"), Suite, Name);
				PhaseRow.DisplayName = Name;
				PhaseRow.SuiteDisplayName = Suite;
				PhaseRow.PluginName = TEXT("Plugin");
				PhaseRow.Kind = Kind;

				PhaseManifest.Rows.Add(PhaseRow);
			};
			AddPhaseRow(TEXT("SuiteA"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup);
			AddPhaseRow(TEXT("SuiteA"), TEXT("SuiteTeardown"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown);
			AddPhaseRow(TEXT("SuiteB"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup);
			AddPhaseRow(TEXT("SuiteB"), TEXT("SuiteTeardown"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown);
			TEST_ASSERT_EQUAL_STRING(TEXT("Suite setups and teardowns count as tests in the fallback"), ModularTestRunnerUICore::ComputeRunScopeLabel(PhaseManifest), TEXT("6 tests"));

			ModularTestRunnerUICore::FRunManifest LongNameManifest = MakeManifest({ { TEXT("A_Very_Long_Spec_Inner_Path_That_Never_Stops_Describing_Itself"), TEXT("SuiteA") } });
			const FString CappedLabel = ModularTestRunnerUICore::ComputeRunScopeLabel(LongNameManifest);
			TEST_ASSERT_TRUE(TEXT("An overlong single-test label is capped"), CappedLabel.Len() <= 40);
			TEST_ASSERT_TRUE(TEXT("The capped label keeps its leading identity"), CappedLabel.StartsWith(TEXT("A_Very_Long_Spec")));

			ModularTestRunnerUICore::FRunManifest ExcludedOnlyManifest = MakeManifest({ { TEXT("SoleTest"), TEXT("SuiteA") } });
			ExcludedOnlyManifest.Rows[0].Dispatch = ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded;
			TEST_ASSERT_TRUE(TEXT("Not-dispatched rows carry no scope"), ModularTestRunnerUICore::ComputeRunScopeLabel(ExcludedOnlyManifest).IsEmpty());
		});

		It(TEXT("Progress_PassCountComesFromTheRunNotDivision"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("No total yields no progress text"), ModularTestRunnerUICore::FormatRunTabProgress(0, 0, 3, 0).IsEmpty());

			// The snapshot's counts are per-pass, so the pass is read from the run rather than inferred by division.
			TEST_ASSERT_EQUAL_STRING(TEXT("A single pass keeps the plain count"), ModularTestRunnerUICore::FormatRunTabProgress(8, 12, 1, 0), TEXT("8 / 12 tests"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Per-pass counts read against the reported pass"), ModularTestRunnerUICore::FormatRunTabProgress(2, 12, 3, 1), TEXT("pass 2/3 - 2 / 12 tests"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A finished multi-pass run reads as its final pass, full"), ModularTestRunnerUICore::FormatRunTabProgress(12, 12, 3, 2), TEXT("pass 3/3 - 12 / 12 tests"));

			// A skip-heavy pass reports fewer outcomes than the total, which is exactly where division named the wrong pass.
			TEST_ASSERT_EQUAL_STRING(TEXT("A partial pass still names its own pass"), ModularTestRunnerUICore::FormatRunTabProgress(3, 12, 3, 2), TEXT("pass 3/3 - 3 / 12 tests"));
		});

		It(TEXT("Manifest_RowsCarryTheRawRegisteredPath"), [this]()
		{
			const TSharedPtr<FTestCaseItem> SpacedLeaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>(), TEXT("My Test"));

			const FString RawPath = ModularTestRunnerUICore::MakeRegisteredTestPath(SpacedLeaf);
			TEST_REQUIRE_TRUE(TEXT("The raw registered path keeps its space"), RawPath.Contains(TEXT("My Test")));

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, RawPath, SpacedLeaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(RawPath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf) { return Leaf.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { SpacedLeaf }, IsApplicable);

			const ModularTestRunnerUICore::FRunManifestRow* TestRow = Manifest.Rows.FindByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::Test; });
			TEST_REQUIRE_TRUE(TEXT("The dispatched leaf lands a test row"), TestRow != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The row carries the executor's raw path, spaces intact"), TestRow->RegisteredPath, RawPath);
			TEST_ASSERT_TRUE(TEXT("The broadcast key stays normalized"), TestRow->BroadcastKey.Contains(TEXT("My_Test")));
		});

		It(TEXT("Manifest_SpacedSuiteNamesSplitLifecycleKeysFromPaths"), [this]()
		{
			const TSharedPtr<FTestCaseItem> Leaf = MakeShared<FTestCaseItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISpacedSuite>(), GetDefault<UModularTestRunnerUISmokeTest>());

			const FString RawPath = ModularTestRunnerUICore::MakeRegisteredTestPath(Leaf);
			TEST_REQUIRE_TRUE(TEXT("The spaced suite name reaches the raw registered path"), RawPath.Contains(TEXT("Spaced Suite Name")));

			TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
			TEST_REQUIRE_TRUE(TEXT("The leaf registers its broadcast key"), ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, RawPath, Leaf));

			TSet<FString> CheckedRunPaths;
			CheckedRunPaths.Add(ModularTestRunnerUICore::MakeBroadcastKey(RawPath));

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Candidate) { return Candidate.IsValid(); };
			const ModularTestRunnerUICore::FRunManifest Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, CheckedRunPaths, { Leaf }, IsApplicable);

			const ModularTestRunnerUICore::FRunManifestRow* SetupRow = Manifest.Rows.FindByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup; });
			TEST_REQUIRE_TRUE(TEXT("The spaced bucket earns a SuiteSetup row"), SetupRow != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The lifecycle broadcast key normalizes the suite name's spaces"), SetupRow->BroadcastKey, TEXT("ModularTest.Plugin.Spaced_Suite_Name.SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The lifecycle registered path keeps the suite name's spaces"), SetupRow->RegisteredPath, TEXT("ModularTest.Plugin.Spaced Suite Name.SuiteSetup"));

			const ModularTestRunnerUICore::FRunManifestRow* TeardownRow = Manifest.Rows.FindByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown; });
			TEST_REQUIRE_TRUE(TEXT("The spaced bucket earns a SuiteTeardown row"), TeardownRow != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The teardown broadcast key normalizes the same way"), TeardownRow->BroadcastKey, TEXT("ModularTest.Plugin.Spaced_Suite_Name.SuiteTeardown"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The teardown registered path stays raw"), TeardownRow->RegisteredPath, TEXT("ModularTest.Plugin.Spaced Suite Name.SuiteTeardown"));
		});

		It(TEXT("Widget_RunTabs_LiveSnapshotLandsOnTheLiveEntryOnly"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			FModularTestRunTabConfig PassesConfig = MakeRunTabConfig();
			PassesConfig.RunCount = 3;
			Tabs->AddRunTab(PassesConfig);
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			FModularTestLiveStatus Snapshot = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			Snapshot.CompletedTests = 2;
			Snapshot.CompletedPasses = 1;
			Snapshot.CurrentTestPath = TEXT("ModularTest.Plugin.Suite.My Test");
			Snapshot.DetailText = TEXT("waiting on the backend");
			Tabs->UpdateLiveProgress(Snapshot);

			TEST_ASSERT_EQUAL_STRING(TEXT("The live entry keeps the snapshot's current test path"), FModularTestRunTabsTestAccessor::GetEntryLiveSnapshot(*Tabs, 0).CurrentTestPath, TEXT("ModularTest.Plugin.Suite.My Test"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The live entry keeps the snapshot's detail text"), FModularTestRunTabsTestAccessor::GetEntryLiveSnapshot(*Tabs, 0).DetailText, TEXT("waiting on the backend"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A multi-pass tab renders the pass the run reported"), FModularTestRunTabsTestAccessor::GetRunTabProgressText(*Tabs, 0).ToString(), TEXT("pass 2/3 - 2 / 12 tests - RunTest"));

			Tabs->FreezeLiveTab();

			FModularTestLiveStatus LateSnapshot = MakeRunningStatus(TEXT("RunTest"), 6.0, 0.0);
			LateSnapshot.CurrentTestPath = TEXT("ModularTest.Other.Suite.Other Test");
			Tabs->UpdateLiveProgress(LateSnapshot);

			TEST_ASSERT_EQUAL_STRING(TEXT("A frozen tab keeps its final snapshot"), FModularTestRunTabsTestAccessor::GetEntryLiveSnapshot(*Tabs, 0).CurrentTestPath, TEXT("ModularTest.Plugin.Suite.My Test"));
			TEST_ASSERT_TRUE(TEXT("A frozen tab tracks nothing, so its progress line goes away"), FModularTestRunTabsTestAccessor::GetRunTabProgressVisibility(*Tabs, 0) == EVisibility::Collapsed);
			TEST_ASSERT_TRUE(TEXT("A frozen tab renders no progress text"), FModularTestRunTabsTestAccessor::GetRunTabProgressText(*Tabs, 0).IsEmpty());
		});

		It(TEXT("Widget_RunTabs_ManifestTreeGroupsRowsWithLifecycleEdges"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const auto MakeRow = [](const TCHAR* Name, const TCHAR* Suite, ModularTestRunnerUICore::ERunManifestRowKind Kind, ModularTestRunnerUICore::ERunManifestDispatch Dispatch) -> ModularTestRunnerUICore::FRunManifestRow
			{
				ModularTestRunnerUICore::FRunManifestRow Row;
				Row.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.%ls.%ls"), Suite, Name);
				Row.DisplayName = Name;
				Row.SuiteDisplayName = Suite;
				Row.PluginName = TEXT("Plugin");
				Row.Kind = Kind;
				Row.Dispatch = Dispatch;

				return Row;
			};

			// Lifecycle rows arrive between test rows on purpose: grouping must sort them to the edges.
			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeRow(TEXT("TestA1"), TEXT("SuiteA"), ModularTestRunnerUICore::ERunManifestRowKind::Test, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("SuiteTeardown"), TEXT("SuiteA"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("SuiteSetup"), TEXT("SuiteA"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("TestA2"), TEXT("SuiteA"), ModularTestRunnerUICore::ERunManifestRowKind::Test, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("ExcludedA"), TEXT("SuiteA"), ModularTestRunnerUICore::ERunManifestRowKind::Test, ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded));
			Manifest.Rows.Add(MakeRow(TEXT("TestB1"), TEXT("SuiteB"), ModularTestRunnerUICore::ERunManifestRowKind::Test, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("SuiteSetup"), TEXT("SuiteB"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("SuiteTeardown"), TEXT("SuiteB"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown, ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));

			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			TEST_REQUIRE_EQUAL_INT(TEXT("Two suites group into two tree roots"), FModularTestRunTabsTestAccessor::GetManifestGroupCount(*Tabs, 0), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The first group is the first suite seen"), FModularTestRunTabsTestAccessor::GetManifestGroupLabel(*Tabs, 0, 0), TEXT("SuiteA"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The second group is the second suite"), FModularTestRunTabsTestAccessor::GetManifestGroupLabel(*Tabs, 0, 1), TEXT("SuiteB"));

			const TArray<FString> SuiteARows = FModularTestRunTabsTestAccessor::GetManifestGroupRowNames(*Tabs, 0, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The first group carries all five of its rows"), SuiteARows.Num(), 5);
			TEST_ASSERT_EQUAL_STRING(TEXT("SuiteSetup sorts to the top edge"), SuiteARows[0], TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Dispatched tests keep manifest order"), SuiteARows[1], TEXT("TestA1"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The second test follows"), SuiteARows[2], TEXT("TestA2"));
			TEST_ASSERT_EQUAL_STRING(TEXT("SuiteTeardown closes the dispatched rows"), SuiteARows[3], TEXT("SuiteTeardown"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The not-dispatched row stays with its suite, below everything that ran"), SuiteARows[4], TEXT("ExcludedA"));
		});
	});

	Describe(TEXT("RunEventBus"), [this]()
	{
		It(TEXT("Bus_WarningEntriesDeriveTheWarnFlag"), [this]()
		{
			FAutomationTestExecutionInfo WarnedInfo;
			WarnedInfo.AddEvent(FAutomationEvent(EAutomationEventType::Warning, TEXT("warned")));
			TEST_ASSERT_TRUE(TEXT("A Warning entry sets the warn flag"), ModularTestRunnerUICore::HasWarningEntry(WarnedInfo));

			FAutomationTestExecutionInfo CleanInfo;
			CleanInfo.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("informational")));
			TEST_ASSERT_FALSE(TEXT("Info-only entries leave the warn flag clear"), ModularTestRunnerUICore::HasWarningEntry(CleanInfo));
		});

		It(TEXT("Bus_PhaseEventsForwardFromTheViewModel"), [this]()
		{
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			int32 EventCount = 0;
			FModularTestPhaseEvent Received;
			ViewModel->OnRunPhaseEvent.AddLambda([&EventCount, &Received](const FModularTestPhaseEvent& Event)
			{
				++EventCount;
				Received = Event;
			});

			FModularTestPhaseEvent Emitted;
			Emitted.Type = EModularTestPhaseEventType::Milestone;
			Emitted.PluginName = TEXT("PluginA");
			Emitted.SuiteDisplayName = TEXT("SuiteA");
			Emitted.MilestoneText = TEXT("Halfway");
			Emitted.DurationSeconds = 1.5;
			FModularTestRunnerWindowTestAccessor::DriveViewModelPhaseEvent(*ViewModel, Emitted);

			TEST_REQUIRE_EQUAL_INT(TEXT("One handled phase event forwards one broadcast"), EventCount, 1);
			TEST_ASSERT_TRUE(TEXT("The forwarded event keeps its type"), Received.Type == EModularTestPhaseEventType::Milestone);
			TEST_ASSERT_EQUAL_STRING(TEXT("The forwarded event keeps its milestone text"), Received.MilestoneText, TEXT("Halfway"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The forwarded event keeps its plugin"), Received.PluginName, TEXT("PluginA"));
		});

		It(TEXT("Bus_TestLifecycleForwardsFromTheViewModel"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("ModularTest.BusProbePlugin.BusProbeSuite.BusProbeTest"), EAutomationTestFlags::None);
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			TArray<ModularTestRunnerUICore::FRunTestState> Received;
			ViewModel->OnRunTestStateChanged.AddLambda([&Received](const ModularTestRunnerUICore::FRunTestState& State)
			{
				Received.Add(State);
			});

			FModularTestRunnerWindowTestAccessor::DriveViewModelTestStart(*ViewModel, &Shim);
			TEST_REQUIRE_EQUAL_INT(TEXT("The start hook forwards one state"), Received.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The start state reads InProcess"), Received[0].Status == EAutomationState::InProcess);
			TEST_ASSERT_EQUAL_STRING(TEXT("The start state keys on the automation full name"), Received[0].BroadcastKey, Shim.GetTestFullName());
			TEST_ASSERT_FALSE(TEXT("The forwarded key is not empty"), Received[0].BroadcastKey.IsEmpty());

			Shim.FinalizeForReporting(/*bInSuccessful*/ true, /*InDuration*/ 0.1);
			Shim.ReportWarning(TEXT("shim warning"));

			FModularTestRunnerWindowTestAccessor::DriveViewModelTestEnd(*ViewModel, &Shim);
			TEST_REQUIRE_EQUAL_INT(TEXT("The end hook forwards a second state"), Received.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("A finalized passing test forwards Success"), Received[1].Status == EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("A warning entry on a passing test sets the warn flag"), Received[1].bHasWarnings);

			const bool bCarriesWarningEntry = Received[1].Entries.ContainsByPredicate([](const FTestLogMessage& Entry) { return Entry.Text.Contains(TEXT("shim warning")); });
			TEST_ASSERT_TRUE(TEXT("The end state carries the execution entries"), bCarriesWarningEntry);
		});

		It(TEXT("Bus_CascadedSkipReadsAsSkippedNotAsAWarnedPass"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("ModularTest.BusProbePlugin.BusProbeSuite.CascadedTest"), EAutomationTestFlags::None);
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			TArray<ModularTestRunnerUICore::FRunTestState> Received;
			ViewModel->OnRunTestStateChanged.AddLambda([&Received](const ModularTestRunnerUICore::FRunTestState& State)
			{
				Received.Add(State);
			});

			// A skip cascaded from a failed SuiteSetup reports success carrying a Warning-typed skip marker.
			Shim.FinalizeForReporting(/*bInSuccessful*/ true, /*InDuration*/ 0.0);
			Shim.ReportWarning(TEXT("Skipped: SuiteSetup failed"));

			FModularTestRunnerWindowTestAccessor::DriveViewModelTestEnd(*ViewModel, &Shim);

			TEST_REQUIRE_EQUAL_INT(TEXT("The end hook forwards one state"), Received.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("A cascaded skip reads as Skipped"), Received[0].Status == EAutomationState::Skipped);
			TEST_ASSERT_FALSE(TEXT("A skip carries no warn badge, so its own marker cannot read as a warned pass"), Received[0].bHasWarnings);
		});
	});

	Describe(TEXT("RunConfigDialog"), [this]()
	{
		It(TEXT("Widget_RunConfig_PlayOpensPopupInRunMode"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_FALSE(TEXT("No selection leaves the run button out of mount mode"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString().Contains(TEXT("Mount")));
			TEST_REQUIRE_FALSE(TEXT("The popup is absent before the first click"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());

			FModularTestRunnerWindowTestAccessor::OnClickRunButton(*Runner);

			const TSharedPtr<SDockTab> OpenedDialog = FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner);
			TEST_REQUIRE_TRUE(TEXT("A run-mode click opens the run config popup"), OpenedDialog.IsValid());
			TEST_ASSERT_EQUAL_STRING(TEXT("The tab carries the run configuration label"), OpenedDialog->GetTabLabel().ToString(), TEXT("Run Configuration"));

			FModularTestRunnerWindowTestAccessor::OnClickRunButton(*Runner);

			TEST_ASSERT_TRUE(TEXT("A second click focuses the open popup instead of spawning another"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner) == OpenedDialog);
		});

		It(TEXT("Widget_RunConfig_PlayOpensPopupWithoutDispatching"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			// A checked, runnable tree is the only state in which a dispatching Play would actually dispatch, so the guard is worthless without it.
			TEST_REQUIRE_EQUAL_INT(TEXT("The tree carries a checked test Play could have dispatched"), ViewModel->GetCheckedTestItemsCount(), 1);
			TEST_REQUIRE_TRUE(TEXT("The viewmodel reports the run as startable"), ViewModel->CanRun());

			FModularTestRunnerWindowTestAccessor::OnClickRunButton(*Runner);

			TEST_ASSERT_TRUE(TEXT("Play opens the popup"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_FALSE(TEXT("Play never starts the run itself, however runnable the tree is"), ViewModel->IsRunning());
		});

		It(TEXT("Widget_RunConfig_MountModeBypassesPopup"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakePlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetTreeSelection(*Runner, UnmountedPlugin);
			TEST_REQUIRE_EQUAL_STRING(TEXT("A mountable selection puts the button in mount mode"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString(), TEXT("Mount (1)"));

			FModularTestRunnerWindowTestAccessor::OnClickRunButton(*Runner);

			TEST_ASSERT_FALSE(TEXT("A mount-mode click never opens the run config popup"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_EQUAL_STRING(TEXT("The click leaves the button in mount mode"), FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner).ToString(), TEXT("Mount (1)"));
		});

		It(TEXT("Widget_RunConfig_RunCarriesRunCountAndClosesPopup"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			ClearPersistedRunCount();
			ON_SCOPE_EXIT
			{
				RestorePersistedRunCount(SavedRunCount);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			// Asserted before the popup opens: the config tab docks inside this widget tree, so its control would count once open.
			TEST_ASSERT_FALSE(TEXT("The toolbar no longer carries its own backend control"), HasBackendControl(Runner));

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TEST_ASSERT_TRUE(TEXT("The backend control lives in the popup"), HasBackendControl(Dialog.ToSharedRef()));
			TEST_ASSERT_EQUAL_STRING(TEXT("The popup summarises the checked count it is about to run"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked"));

			// The spec host always reads dispatch-busy, so the popup opens here in exactly the state a user sees during someone else's run.
			TEST_REQUIRE_FALSE(TEXT("Run is disabled while the host reports a dispatch in flight"), FModularTestRunConfigDialogTestAccessor::IsRunEnabled(*Dialog));
			// The host's dispatch is not this window's run, so the tooltip has to name someone else's run rather than blame a mount or a local Stop.
			TEST_ASSERT_EQUAL_STRING(TEXT("The disabled Run button says why it is disabled"), FModularTestRunConfigDialogTestAccessor::GetRunButtonToolTip(*Dialog).ToString(), TEXT("Another test run is in progress. Wait for it to finish."));

			FModularTestRunConfigDialogTestAccessor::OnRunCountChanged(*Dialog, 3);

			const TSharedPtr<SSpinBox<int32>> RunCountSpinBox = FindRunCountSpinBox(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts a run count spin box"), RunCountSpinBox.IsValid());

			// The null-renderer host never runs the prepass that binds Slate attributes, so force one before reading the value.
			RunCountSpinBox->SlatePrepass();

			TEST_ASSERT_EQUAL_INT(TEXT("The spin box renders the configured run count"), RunCountSpinBox->GetValue(), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("The configured run count reaches the dispatch state the run params read"), ViewModel->GetRunCount(), 3);

			// The spin box can be collapsed behind Advanced, so the multiplier has to reach the always-visible summary line.
			TEST_ASSERT_EQUAL_STRING(TEXT("A run count above one is surfaced on the summary line"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked, 3 passes"));

			FModularTestRunConfigDialogTestAccessor::OnClickRun(*Dialog);

			TEST_ASSERT_FALSE(TEXT("Run closes the popup"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_FALSE(TEXT("An empty checked set dispatches nothing"), ViewModel->IsRunning());
		});

		It(TEXT("Widget_RunConfig_RunCountClampsToTheSupportedRange"), [this]()
		{
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			// The spin box bounds are a UI courtesy; callers reaching the setter directly must not be able to arm a session-long pass loop.
			ViewModel->SetRunCount(MAX_int32);
			TEST_ASSERT_EQUAL_INT(TEXT("A huge run count clamps to the supported maximum"), ViewModel->GetRunCount(), ModularTestRunnerUICore::MaxRunCount);

			ViewModel->SetRunCount(0);
			TEST_ASSERT_EQUAL_INT(TEXT("A zero run count clamps to the supported minimum"), ViewModel->GetRunCount(), ModularTestRunnerUICore::MinRunCount);

			ViewModel->SetRunCount(-5);
			TEST_ASSERT_EQUAL_INT(TEXT("A negative run count clamps to the supported minimum"), ViewModel->GetRunCount(), ModularTestRunnerUICore::MinRunCount);

			ViewModel->SetRunCount(7);
			TEST_ASSERT_EQUAL_INT(TEXT("An in-range run count is kept as given"), ViewModel->GetRunCount(), 7);
		});

		It(TEXT("Widget_RunConfig_SummaryReadsSingularForOneCheckedTest"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TEST_ASSERT_EQUAL_STRING(TEXT("A single checked test reads singular"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("1 test checked"));

			// The default run count carries no multiplier to surface, so the section stays out of the way.
			const TSharedPtr<SExpandableArea> AdvancedArea = FindAdvancedArea(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the advanced section"), AdvancedArea.IsValid());
			TEST_ASSERT_FALSE(TEXT("A default run count leaves the advanced section collapsed"), AdvancedArea->IsExpanded());
		});

		It(TEXT("Widget_RunConfig_CancelDispatchesNothing"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			ClearPersistedRunCount();
			ON_SCOPE_EXIT
			{
				RestorePersistedRunCount(SavedRunCount);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			FModularTestRunConfigDialogTestAccessor::OnRunCountChanged(*Dialog, 7);
			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*Dialog);

			TEST_ASSERT_FALSE(TEXT("Cancel closes the popup"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_FALSE(TEXT("Cancel dispatches nothing"), ViewModel->IsRunning());
			// Cancel is not a rollback: a committed edit stays committed, and this one was never committed to begin with.
			TEST_ASSERT_FALSE(TEXT("An uncommitted spin box change was never written, so nothing is persisted"), ReadPersistedRunCount().IsSet());
		});

		It(TEXT("Widget_RunConfig_PersistsLastUsedRunCount"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			const TOptional<FString> SavedBackend = ReadPersistedBackend();
			ClearPersistedRunCount();
			ClearPersistedBackend();
			ON_SCOPE_EXIT
			{
				RestorePersistedRunCount(SavedRunCount);
				RestorePersistedBackend(SavedBackend);
			};

			const TSharedRef<FModularTestViewModel> RunViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> RunRunner = SNew(SModularTestRunnerWindow).InjectedViewModel(RunViewModel);
			FRunnerWindowHost RunHost(RunRunner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*RunRunner);

			const TSharedPtr<SModularTestRunConfigDialog> RunDialog = FindRunConfigDialog(*RunRunner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), RunDialog.IsValid());

			// Committing the edit is the whole interaction: the value has to survive even though this popup is abandoned rather than run.
			FModularTestRunConfigDialogTestAccessor::OnRunCountCommitted(*RunDialog, 4);

			const TOptional<int32> PersistedAfterCommit = ReadPersistedRunCount();
			TEST_REQUIRE_TRUE(TEXT("Committing the run count writes the editor config without a run"), PersistedAfterCommit.IsSet());
			TEST_ASSERT_EQUAL_INT(TEXT("The persisted run count matches the committed one"), PersistedAfterCommit.GetValue(), 4);

			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*RunDialog);
			TEST_ASSERT_EQUAL_INT(TEXT("Cancelling the popup does not roll the committed run count back"), ReadPersistedRunCount().Get(0), 4);

			// A viewmodel the window did not inject hydrates through Initialize, so the reload half drives that path rather than the dialog.
			const TSharedRef<FModularTestViewModel> ReloadViewModel = MakeShared<FModularTestViewModel>();

			TEST_REQUIRE_EQUAL_INT(TEXT("A fresh viewmodel starts at the run count default"), ReloadViewModel->GetRunCount(), 1);

			ReloadViewModel->Initialize();
			TEST_ASSERT_EQUAL_INT(TEXT("Initialize hydrates the last-used run count from the editor config"), ReloadViewModel->GetRunCount(), 4);

			// A config file is hand-editable, so hydration has to survive a value no spin box could have produced.
			WritePersistedRunCount(999999);

			const TSharedRef<FModularTestViewModel> ClampedViewModel = MakeShared<FModularTestViewModel>();
			ClampedViewModel->Initialize();

			TEST_ASSERT_EQUAL_INT(TEXT("An out-of-range persisted run count hydrates clamped"), ClampedViewModel->GetRunCount(), ModularTestRunnerUICore::MaxRunCount);

			const TSharedRef<SModularTestRunnerWindow> ReloadRunner = SNew(SModularTestRunnerWindow).InjectedViewModel(ReloadViewModel);
			FRunnerWindowHost ReloadHost(ReloadRunner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*ReloadRunner);

			const TSharedPtr<SModularTestRunConfigDialog> ReloadDialog = FindRunConfigDialog(*ReloadRunner);
			TEST_REQUIRE_TRUE(TEXT("The fresh popup hosts the run config dialog"), ReloadDialog.IsValid());

			TEST_ASSERT_EQUAL_INT(TEXT("The popup opens on the hydrated run count"), FModularTestRunConfigDialogTestAccessor::GetRunCount(*ReloadDialog), 4);
			TEST_ASSERT_EQUAL_STRING(TEXT("The hydrated multiplier is visible on the summary line"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*ReloadDialog).ToString(), TEXT("0 tests checked, 4 passes"));

			// A hydrated multiplier the user cannot see is the trap; the section holding its control has to open with it.
			const TSharedPtr<SExpandableArea> AdvancedArea = FindAdvancedArea(*ReloadRunner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the advanced section"), AdvancedArea.IsValid());
			TEST_ASSERT_TRUE(TEXT("A non-default hydrated run count opens the advanced section"), AdvancedArea->IsExpanded());
		});

		It(TEXT("Widget_RunConfig_FreshProfileBackendMatchesTheRuntimeAuthority"), [this]()
		{
			const TOptional<FString> SavedBackend = ReadPersistedBackend();
			ClearPersistedBackend();

			// The override is process-global; leaking it would poison every later test's backend resolution.
			ON_SCOPE_EXIT
			{
				RestorePersistedBackend(SavedBackend);
				RestoreBackendOverrideFromPersisted(SavedBackend);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Initialize();

			// The runtime skips suites against the backend it resolves and the popup refuses runs against the value it mirrors, so the two have to be one number.
			TEST_ASSERT_TRUE(TEXT("With nothing persisted the viewmodel mirrors the backend the runtime will resolve"), ViewModel->GetBackend() == UMTFEnv::GetRequestedBackend());

			// Stands in for -MTF.Backend=MultiProcess, which is the launch the framework's own skip message walks the user into.
			UMTFEnv::SetRequestedBackendOverride(EMTFBackend::MultiProcess);

			const TSharedRef<FModularTestViewModel> ResolvedViewModel = MakeShared<FModularTestViewModel>();
			ResolvedViewModel->Initialize();

			TEST_ASSERT_TRUE(TEXT("A backend resolved on the cmdline rather than the profile still reaches the viewmodel"), ResolvedViewModel->GetBackend() == EMTFBackend::MultiProcess);
		});

		It(TEXT("Widget_RunConfig_EscapeCancelsAndEnterRespectsRunEnablement"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			ClearPersistedRunCount();
			ON_SCOPE_EXIT
			{
				RestorePersistedRunCount(SavedRunCount);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());
			TEST_REQUIRE_FALSE(TEXT("Run is disabled while the host reports a dispatch in flight"), FModularTestRunConfigDialogTestAccessor::IsRunEnabled(*Dialog));

			const FKeyEvent EnterEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0);
			const FReply EnterReply = FModularTestRunConfigDialogTestAccessor::OnKeyDown(*Dialog, EnterEvent);

			TEST_ASSERT_FALSE(TEXT("Enter never starts a run the Run button itself refuses"), EnterReply.IsEventHandled());
			TEST_ASSERT_TRUE(TEXT("Enter on a disabled Run leaves the popup open"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_FALSE(TEXT("Enter on a disabled Run persists nothing"), ReadPersistedRunCount().IsSet());

			const FKeyEvent EscapeEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
			const FReply EscapeReply = FModularTestRunConfigDialogTestAccessor::OnKeyDown(*Dialog, EscapeEvent);

			TEST_ASSERT_TRUE(TEXT("Escape is consumed by the popup"), EscapeReply.IsEventHandled());
			TEST_ASSERT_FALSE(TEXT("Escape closes the popup"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_FALSE(TEXT("Escape takes the cancel path, so it dispatches nothing"), ViewModel->IsRunning());
		});

		It(TEXT("Widget_RunConfig_PlayButtonOnlyEverPlays"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0));
			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);

			// REQUIRE, not ASSERT: under a stop-morphing button the click below would cancel this very suite.
			Leaf->SetChecked(false);
			TEST_REQUIRE_FALSE(TEXT("Nothing to queue disables the play button; stopping lives in the run tab"), FModularTestRunnerWindowTestAccessor::IsRunButtonEnabled(*Runner));

			Leaf->SetChecked(true);
			TEST_REQUIRE_TRUE(TEXT("A checked set keeps the play button ready to queue"), FModularTestRunnerWindowTestAccessor::IsRunButtonEnabled(*Runner));

			FModularTestRunnerWindowTestAccessor::OnClickRunButton(*Runner);

			TEST_ASSERT_TRUE(TEXT("The play button pops the config menu while a run is live"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_TRUE(TEXT("The click queues, never stops; the live run keeps its headline"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString().Contains(TEXT("RunTest")));
		});

		It(TEXT("Widget_RunConfig_RunButtonReadsQueueWhileLive"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const FText IdleLabel = FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner);
			TEST_ASSERT_FALSE(TEXT("The idle button shows the checked count, not Queue"), IdleLabel.ToString().Contains(TEXT("Queue")));

			const FSlateBrush* IdlePlayBrush = FModularTestRunnerWindowTestAccessor::GetRunAutomationIcon(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The idle button resolves a play brush"), IdlePlayBrush != nullptr);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);

			const FText LiveLabel = FModularTestRunnerWindowTestAccessor::GetRunButtonLabel(*Runner);
			TEST_ASSERT_TRUE(TEXT("The button reads Queue... while a run is live"), LiveLabel.ToString().Contains(TEXT("Queue")));
			TEST_ASSERT_TRUE(TEXT("The live button drops the Play promise from its icon"), FModularTestRunnerWindowTestAccessor::GetRunAutomationIcon(*Runner) != IdlePlayBrush);
		});

		It(TEXT("Widget_RunConfig_SuiteItemsCarryTheirBackendRequirement"), [this]()
		{
			EMTFBackend RequiredBackend = EMTFBackend::InProcess;

			const TSharedPtr<FSuiteItem> PlainSuite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUISuite>());
			TEST_ASSERT_TRUE(TEXT("A non-E2E suite carries no backend concept"), PlainSuite->GetSuiteBackendRequirement().Applicability == UE::MTF::E2E::EMTFBackendApplicability::NoConcept);
			TEST_ASSERT_FALSE(TEXT("A suite with no backend concept names no required backend"), PlainSuite->GetSuiteBackendRequirement().RequiresBackend(RequiredBackend));

			const TSharedPtr<FSuiteItem> AgnosticSuite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UE2EModularTestSuite>());
			TEST_ASSERT_TRUE(TEXT("An E2E suite without RequireBackend is agnostic"), AgnosticSuite->GetSuiteBackendRequirement().Applicability == UE::MTF::E2E::EMTFBackendApplicability::Agnostic);
			TEST_ASSERT_FALSE(TEXT("An agnostic suite names no required backend"), AgnosticSuite->GetSuiteBackendRequirement().RequiresBackend(RequiredBackend));

			const TSharedPtr<FSuiteItem> MultiProcessSuite = MakeShared<FSuiteItem>(TEXT("Plugin"), GetDefault<UModularTestRunnerUIMultiProcessOnlySuite>());
			TEST_REQUIRE_TRUE(TEXT("A suite that declares a backend names it"), MultiProcessSuite->GetSuiteBackendRequirement().RequiresBackend(RequiredBackend));
			TEST_ASSERT_TRUE(TEXT("The named backend is the one DeclareTopology required"), RequiredBackend == EMTFBackend::MultiProcess);
		});

		It(TEXT("Widget_RunConfig_SummaryCountsWillRunAndWillSkip"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host both suites under"), AttachBackendSplitFixture(ViewModel));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_EQUAL_INT(TEXT("The fixture tree carries exactly the five checked tests the summary reports on"), ViewModel->GetCheckedTestItemsCount(), 5);
			TEST_REQUIRE_TRUE(TEXT("The popup opens on the backend the MultiProcess suite cannot run under"), ViewModel->GetBackend() == EMTFBackend::InProcess);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TEST_ASSERT_EQUAL_STRING(TEXT("The summary separates what will run from what the selected backend will skip"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("5 tests checked - 3 will run - 1 suite (2 tests) will skip"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The summary tooltip names the skipped suite and the backend it wants"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummaryToolTip(*Dialog).ToString(), TEXT("ModularTestRunnerUIMultiProcessOnlySuite requires MultiProcess"));
		});

		It(TEXT("Widget_RunConfig_SummaryToolTipCapsTheNamedSkipsAtFive"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const UModularTestSuite* MultiProcessSuiteDefault = GetDefault<UModularTestRunnerUIMultiProcessOnlySuite>();
			for (int32 SuiteIndex = 0; SuiteIndex < 6; ++SuiteIndex)
			{
				const TSharedPtr<FSuiteItem> MultiProcessSuite = AttachSuite(ViewModel, MultiProcessSuiteDefault);
				TEST_REQUIRE_TRUE(TEXT("The fixture attaches each MultiProcess-only suite"), MultiProcessSuite.IsValid());

				MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
			}

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TArray<FString> ToolTipLines;
			FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummaryToolTip(*Dialog).ToString().ParseIntoArrayLines(ToolTipLines);

			// Five named lines plus the remainder line: the cap bounds the names, never the count.
			TEST_REQUIRE_EQUAL_INT(TEXT("Six skipping suites produce five named lines and one remainder line"), ToolTipLines.Num(), 6);
			TEST_ASSERT_EQUAL_STRING(TEXT("The remainder line reconciles the unnamed suite"), ToolTipLines[5], TEXT("and 1 more"));
		});

		It(TEXT("Widget_RunConfig_SummaryToolTipNamesExactlyFiveWithoutARemainder"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const UModularTestSuite* MultiProcessSuiteDefault = GetDefault<UModularTestRunnerUIMultiProcessOnlySuite>();
			for (int32 SuiteIndex = 0; SuiteIndex < 5; ++SuiteIndex)
			{
				const TSharedPtr<FSuiteItem> MultiProcessSuite = AttachSuite(ViewModel, MultiProcessSuiteDefault);
				TEST_REQUIRE_TRUE(TEXT("The fixture attaches each MultiProcess-only suite"), MultiProcessSuite.IsValid());

				MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
			}

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TArray<FString> ToolTipLines;
			FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummaryToolTip(*Dialog).ToString().ParseIntoArrayLines(ToolTipLines);

			TEST_REQUIRE_EQUAL_INT(TEXT("Five skipping suites are all named with no remainder line"), ToolTipLines.Num(), 5);
			TEST_ASSERT_FALSE(TEXT("No line is a remainder"), ToolTipLines.Last().StartsWith(TEXT("and ")));
		});

		It(TEXT("Widget_RunConfig_BreakdownPinsSkipsFirstThenSortsByCount"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host both suites under"), AttachBackendSplitFixture(ViewModel));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			FModularTestRunConfigDialogTestAccessor::RefreshSuiteRows(*Dialog);
			const TArray<FString> RowNames = FModularTestRunConfigDialogTestAccessor::GetSuiteRowNames(*Dialog);

			// The agnostic suite holds three checked tests to the skipping suite's two, so count order alone would put it first.
			TEST_REQUIRE_EQUAL_INT(TEXT("Both suites produce a breakdown row"), RowNames.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The skipping suite is pinned ahead of larger runnable suites"), RowNames[0], TEXT("ModularTestRunnerUIMultiProcessOnlySuite"));
		});

		It(TEXT("Widget_RunConfig_RunButtonCountsOnlyWhatWillRun"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host both suites under"), AttachBackendSplitFixture(ViewModel));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_EQUAL_INT(TEXT("The fixture tree carries five checked tests, three of them runnable here"), ViewModel->GetCheckedTestItemsCount(), 5);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TEST_ASSERT_EQUAL_STRING(TEXT("The accept button counts only what the selected backend will run"), FModularTestRunConfigDialogTestAccessor::GetRunButtonText(*Dialog).ToString(), TEXT("Run 3 tests"));
		});

		It(TEXT("Widget_RunConfig_AllSkipDisablesRunWithReason"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const UModularTestSuite* MultiProcessSuiteDefault = GetDefault<UModularTestRunnerUIMultiProcessOnlySuite>();

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TSharedPtr<FSuiteItem> MultiProcessSuite = AttachSuite(ViewModel, MultiProcessSuiteDefault);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the suite under"), MultiProcessSuite.IsValid());

			MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
			MultiProcessSuite->AddChild(MakeTestLeafInSuite(MultiProcessSuiteDefault, GetDefault<UModularTestRunnerUIFilterLeafTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			TEST_REQUIRE_EQUAL_INT(TEXT("Every checked test in the tree belongs to the suite this backend cannot run"), ViewModel->GetCheckedTestItemsCount(), 2);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			TEST_ASSERT_FALSE(TEXT("A selection the backend would skip end to end cannot start a run"), FModularTestRunConfigDialogTestAccessor::IsRunEnabled(*Dialog));
			TEST_ASSERT_EQUAL_STRING(TEXT("The disabled accept button names the backend as the reason"), FModularTestRunConfigDialogTestAccessor::GetRunButtonToolTip(*Dialog).ToString(), TEXT("Every checked test requires a different backend."));

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);

			// REQUIRE: with the queue gate itself open, the refusal below can only come from the backend skip.
			TEST_REQUIRE_TRUE(TEXT("The queue gate accepts this checked set while a run is live"), ViewModel->CanQueueRun());

			TEST_ASSERT_FALSE(TEXT("Queueing a run that would skip end to end is refused too"), FModularTestRunConfigDialogTestAccessor::IsRunEnabled(*Dialog));
			TEST_ASSERT_EQUAL_STRING(TEXT("The queue branch names the same reason"), FModularTestRunConfigDialogTestAccessor::GetRunButtonToolTip(*Dialog).ToString(), TEXT("Every checked test requires a different backend."));
		});

		It(TEXT("Widget_RunConfig_NoSkipKeepsTodaysSummary"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const UModularTestSuite* AgnosticSuiteDefault = GetDefault<UE2EModularTestSuite>();

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TSharedPtr<FSuiteItem> AgnosticSuite = AttachSuite(ViewModel, AgnosticSuiteDefault);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the suite under"), AgnosticSuite.IsValid());

			AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
			AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUIFilterLeafTest>()));
			AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUILifecycleNamedTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());

			// A backend-agnostic selection skips nothing, so the line stays the one every other summary test reads.
			TEST_ASSERT_EQUAL_STRING(TEXT("A selection with nothing to skip keeps the plain checked-count summary"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("3 tests checked"));
			TEST_ASSERT_TRUE(TEXT("A summary with no skip clause carries no tooltip to explain one"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummaryToolTip(*Dialog).IsEmpty());
		});

		It(TEXT("Widget_RunConfig_BusyGreysCarryTheirReason"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const UModularTestSuite* AgnosticSuiteDefault = GetDefault<UE2EModularTestSuite>();

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TSharedPtr<FSuiteItem> AgnosticSuite = AttachSuite(ViewModel, AgnosticSuiteDefault);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the suite under"), AgnosticSuite.IsValid());

			AgnosticSuite->AddChild(MakeTestLeafInSuite(AgnosticSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			// REQUIRE: the checked leaf declares a backend, so the reasons read below can only be the transient ones.
			TEST_REQUIRE_EQUAL_INT(TEXT("The fixture tree carries exactly the one checked test these controls configure"), ViewModel->GetCheckedTestItemsCount(), 1);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SWidget> BackendControl = FindBackendControl(*Runner);
			const TSharedPtr<SSpinBox<int32>> RunCountControl = FindRunCountSpinBox(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts both configuration controls"), BackendControl.IsValid() && RunCountControl.IsValid());

			TEST_ASSERT_FALSE(TEXT("The backend control greys while the host reports a dispatch in flight"), IsWidgetEnabled(BackendControl));
			TEST_ASSERT_EQUAL_STRING(TEXT("The greyed backend control names the dispatch as the reason"), ReadToolTipText(BackendControl), TEXT("A test dispatch is in progress."));
			TEST_ASSERT_EQUAL_STRING(TEXT("The greyed run count control names the same reason"), ReadToolTipText(RunCountControl), TEXT("A test dispatch is in progress."));

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);

			// A live run is the dispatch the host was already reporting, so the reason it owns has to be the one that wins.
			TEST_ASSERT_FALSE(TEXT("The backend control stays greyed once the run is live"), IsWidgetEnabled(BackendControl));
			TEST_ASSERT_EQUAL_STRING(TEXT("The greyed backend control names the live run as the reason"), ReadToolTipText(BackendControl), TEXT("A run is in flight."));
			TEST_ASSERT_EQUAL_STRING(TEXT("The greyed run count control names the live run too"), ReadToolTipText(RunCountControl), TEXT("A run is in flight."));
		});

		It(TEXT("Widget_RunConfig_NoConceptSelectionGreysBackendWithReason"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const UModularTestSuite* PlainSuiteDefault = GetDefault<UModularTestRunnerUISuite>();

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TSharedPtr<FSuiteItem> PlainSuite = AttachSuite(ViewModel, PlainSuiteDefault);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the suite under"), PlainSuite.IsValid());

			PlainSuite->AddChild(MakeTestLeafInSuite(PlainSuiteDefault, GetDefault<UModularTestRunnerUISmokeTest>()));
			PlainSuite->AddChild(MakeTestLeafInSuite(PlainSuiteDefault, GetDefault<UModularTestRunnerUIFilterLeafTest>()));

			const EMTFBackend BackendBeforePopup = ViewModel->GetBackend();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_EQUAL_INT(TEXT("Every checked test in the tree belongs to a suite that declares no backend"), ViewModel->GetCheckedTestItemsCount(), 2);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SWidget> BackendControl = FindBackendControl(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the backend control"), BackendControl.IsValid());

			TEST_ASSERT_FALSE(TEXT("A selection no backend applies to cannot steer the backend control"), IsWidgetEnabled(BackendControl));
			TEST_ASSERT_EQUAL_STRING(TEXT("The greyed backend control names the selection as the reason"), ReadToolTipText(BackendControl), TEXT("No checked test declares a backend."));
			// Greying reports what the selection means; it is not a decision taken on the user's behalf.
			TEST_ASSERT_TRUE(TEXT("Greying the control leaves the configured backend untouched"), ViewModel->GetBackend() == BackendBeforePopup);
		});

		It(TEXT("Widget_RunConfig_EmptySelectionLeavesTheBackendControlAlone"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_EQUAL_INT(TEXT("Nothing in the fixture tree is checked"), ViewModel->GetCheckedTestItemsCount(), 0);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SWidget> BackendControl = FindBackendControl(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the backend control"), BackendControl.IsValid());

			// An empty selection says nothing about backends, so the rung has to fall through to the transient reasons that leave the control editable once they clear.
			TEST_ASSERT_EQUAL_STRING(TEXT("An empty selection is not reported as a selection without a backend"), ReadToolTipText(BackendControl), TEXT("A test dispatch is in progress."));
		});

		It(TEXT("Widget_RunConfig_TabTakesKeyboardFocusOnOpen"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tab hosts the run config dialog"), Dialog.IsValid());

			// The dock path grants focus only on a real tab click, so a popup invoked from the Run button must claim it itself or Escape and Enter go nowhere.
			TEST_ASSERT_TRUE(TEXT("Opening the popup hands keyboard focus to the dialog"), FSlateApplication::Get().GetKeyboardFocusedWidget() == Dialog);
		});

		It(TEXT("Widget_RunConfig_SecondOpenFocusesWithoutResettingTheDialog"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> FirstDialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The first open hosts the run config dialog"), FirstDialog.IsValid());

			// Transient, uncommitted state: a reopen that rebuilt the widget would lose it, so surviving pins tab reuse.
			FModularTestRunConfigDialogTestAccessor::OnRunCountChanged(*FirstDialog, 7);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> SecondDialog = FindRunConfigDialog(*Runner);
			TEST_ASSERT_TRUE(TEXT("A second open reuses the live dialog instead of rebuilding it"), SecondDialog == FirstDialog);
			TEST_ASSERT_EQUAL_INT(TEXT("The reused dialog keeps its uncommitted edits"), FModularTestRunConfigDialogTestAccessor::GetRunCount(*SecondDialog), 7);
		});

		It(TEXT("Widget_RunConfig_CloseHandsFocusBackToWhereTheUserWas"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			// The filter box stands in for whatever the user had focused before opening the popup; the runner widget itself refuses focus.
			const TSharedPtr<SWidget> SearchBox = FindDescendantWidget(Runner, TEXT("SFilterSearchBox"));
			TEST_REQUIRE_TRUE(TEXT("The runner hosts a focusable filter box"), SearchBox.IsValid());

			FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
			const TSharedPtr<SWidget> PreOpenFocus = FSlateApplication::Get().GetKeyboardFocusedWidget();
			TEST_REQUIRE_TRUE(TEXT("The pre-open focus holder has keyboard focus"), PreOpenFocus.IsValid());

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tab hosts the run config dialog"), Dialog.IsValid());
			TEST_REQUIRE_TRUE(TEXT("Opening the popup moves keyboard focus to the dialog"), FSlateApplication::Get().GetKeyboardFocusedWidget() == Dialog);

			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*Dialog);

			TEST_ASSERT_FALSE(TEXT("Cancel closes the tab"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_TRUE(TEXT("Closing the popup hands keyboard focus back to where the user was"), FSlateApplication::Get().GetKeyboardFocusedWidget() == PreOpenFocus);
		});

		It(TEXT("Widget_RunConfig_ReopenAfterCloseBuildsAFreshDialog"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			ClearPersistedRunCount();
			ON_SCOPE_EXIT
			{
				RestorePersistedRunCount(SavedRunCount);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> FirstDialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The first open hosts the run config dialog"), FirstDialog.IsValid());

			// Committed state reaches the viewmodel, so the fresh dialog below must show it; only the widget is rebuilt.
			FModularTestRunConfigDialogTestAccessor::OnRunCountCommitted(*FirstDialog, 4);

			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*FirstDialog);
			TEST_REQUIRE_FALSE(TEXT("Cancel closes the tab"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> SecondDialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The reopen hosts a run config dialog"), SecondDialog.IsValid());
			TEST_ASSERT_TRUE(TEXT("The reopened tab holds a fresh dialog widget"), SecondDialog != FirstDialog);
			TEST_ASSERT_EQUAL_INT(TEXT("The fresh dialog reads the committed run count"), FModularTestRunConfigDialogTestAccessor::GetRunCount(*SecondDialog), 4);

			// Construct-time evaluation is per spawn, so the hydrated non-default opens Advanced on every reopen, not just the first.
			const TSharedPtr<SExpandableArea> AdvancedArea = FindAdvancedArea(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The reopened dialog hosts the advanced section"), AdvancedArea.IsValid());
			TEST_ASSERT_TRUE(TEXT("A non-default run count opens the advanced section on reopen"), AdvancedArea->IsExpanded());
		});

		It(TEXT("Widget_RunConfig_AdvancedKnobsRoundTripAndResetAll"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			// The rehydration viewmodels call Initialize, which applies the persisted backend to the process-wide override; reset-all persists the run count.
			const TMap<FString, TOptional<FString>> SavedAdvanced = ReadPersistedAdvancedOptions();
			const TOptional<FString> SavedBackend = ReadPersistedBackend();
			const TOptional<int32> SavedRunCount = ReadPersistedRunCount();
			ClearPersistedAdvancedOptions();
			ClearPersistedBackend();
			ClearPersistedRunCount();
			ON_SCOPE_EXIT
			{
				RestorePersistedAdvancedOptions(SavedAdvanced);
				RestorePersistedBackend(SavedBackend);
				RestoreBackendOverrideFromPersisted(SavedBackend);
				RestorePersistedRunCount(SavedRunCount);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());
			TEST_REQUIRE_FALSE(TEXT("Reset-all reads disabled before any knob moves"), FModularTestRunConfigDialogTestAccessor::IsResetAdvancedEnabled(*Dialog));

			FModularTestRunConfigDialogTestAccessor::OnTestDependenciesChanged(*Dialog, ECheckBoxState::Checked);
			FModularTestRunConfigDialogTestAccessor::OnSuspendTimeoutsChanged(*Dialog, ECheckBoxState::Checked);
			FModularTestRunConfigDialogTestAccessor::OnRecycleEnvChanged(*Dialog, EMTFEnvRecycleChoice::ForceOff);
			FModularTestRunConfigDialogTestAccessor::OnRunCountCommitted(*Dialog, 4);

			TEST_ASSERT_TRUE(TEXT("Run-dependencies reaches the viewmodel"), ViewModel->GetTestDependencies());
			TEST_ASSERT_TRUE(TEXT("Suspend timeouts reaches the viewmodel"), ViewModel->GetSuspendTimeouts());
			TEST_ASSERT_TRUE(TEXT("Recycle force-off reaches the viewmodel as an engaged false"), ViewModel->GetRecycleEnvOverride().IsSet() && !ViewModel->GetRecycleEnvOverride().GetValue());
			TEST_ASSERT_FALSE(TEXT("Non-default knobs leave the viewmodel off its defaults"), ViewModel->AreAdvancedRunOptionsDefault());

			// The spec host is itself a running automation test, so the transient grey correctly holds reset-all disabled even with knobs armed.
			TEST_ASSERT_FALSE(TEXT("Reset-all stays greyed while the host reports a dispatch in flight"), FModularTestRunConfigDialogTestAccessor::IsResetAdvancedEnabled(*Dialog));

			// The commit persisted, so a fresh viewmodel must hydrate the same knobs.
			const TSharedRef<FModularTestViewModel> RehydratedViewModel = MakeShared<FModularTestViewModel>();
			RehydratedViewModel->Initialize();
			TEST_ASSERT_TRUE(TEXT("Dependencies persists across viewmodels"), RehydratedViewModel->GetTestDependencies());
			TEST_ASSERT_TRUE(TEXT("Suspend timeouts persists across viewmodels"), RehydratedViewModel->GetSuspendTimeouts());
			TEST_ASSERT_TRUE(TEXT("The recycle override persists its engaged false"), RehydratedViewModel->GetRecycleEnvOverride().IsSet() && !RehydratedViewModel->GetRecycleEnvOverride().GetValue());

			FModularTestRunConfigDialogTestAccessor::OnClickResetAdvanced(*Dialog);

			TEST_ASSERT_TRUE(TEXT("Reset-all restores every knob to default"), ViewModel->AreAdvancedRunOptionsDefault());
			TEST_ASSERT_EQUAL_INT(TEXT("Reset-all restores the run count"), ViewModel->GetRunCount(), 1);
			TEST_ASSERT_TRUE(TEXT("Reset-all restores the backend to InProcess"), ViewModel->GetBackend() == EMTFBackend::InProcess);
			TEST_ASSERT_FALSE(TEXT("Reset-all reads disabled after the reset"), FModularTestRunConfigDialogTestAccessor::IsResetAdvancedEnabled(*Dialog));

			const TSharedRef<FModularTestViewModel> ResetViewModel = MakeShared<FModularTestViewModel>();
			ResetViewModel->Initialize();
			TEST_ASSERT_TRUE(TEXT("Reset-all persists the defaults"), ResetViewModel->AreAdvancedRunOptionsDefault());
		});

		It(TEXT("Widget_RunConfig_TimeoutScaleOverrideStaysExpressible"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TMap<FString, TOptional<FString>> SavedAdvanced = ReadPersistedAdvancedOptions();
			ClearPersistedAdvancedOptions();
			ON_SCOPE_EXIT
			{
				RestorePersistedAdvancedOptions(SavedAdvanced);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());
			TEST_REQUIRE_FALSE(TEXT("The scale override starts unset"), ViewModel->GetTimeoutScaleOverride().IsSet());

			// A committed value with the enable off must not arm the override; unset stays a real state.
			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleCommitted(*Dialog, 4.0);
			TEST_ASSERT_FALSE(TEXT("Committing a value with the override disabled arms nothing"), ViewModel->GetTimeoutScaleOverride().IsSet());

			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleEnabledChanged(*Dialog, ECheckBoxState::Checked);
			TEST_REQUIRE_TRUE(TEXT("Enabling arms the override at the displayed value"), ViewModel->GetTimeoutScaleOverride().IsSet());

			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleCommitted(*Dialog, 1.0);
			TEST_REQUIRE_TRUE(TEXT("An armed override holds an explicit 1.0"), ViewModel->GetTimeoutScaleOverride().IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("The armed value reads back"), static_cast<float>(FModularTestRunConfigDialogTestAccessor::GetTimeoutScaleValue(*Dialog)), 1.0f);

			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleEnabledChanged(*Dialog, ECheckBoxState::Unchecked);
			TEST_ASSERT_FALSE(TEXT("Disabling returns the override to unset"), ViewModel->GetTimeoutScaleOverride().IsSet());
		});

		It(TEXT("Widget_RunConfig_KnobSummaryClausesAndSuspendWinsOverScale"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TMap<FString, TOptional<FString>> SavedAdvanced = ReadPersistedAdvancedOptions();
			ClearPersistedAdvancedOptions();
			ON_SCOPE_EXIT
			{
				RestorePersistedAdvancedOptions(SavedAdvanced);
			};

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The popup hosts the run config dialog"), Dialog.IsValid());
			TEST_REQUIRE_EQUAL_STRING(TEXT("Default knobs add no clause"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked"));

			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleEnabledChanged(*Dialog, ECheckBoxState::Checked);
			FModularTestRunConfigDialogTestAccessor::OnTimeoutScaleCommitted(*Dialog, 4.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("An armed scale earns its clause"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked, timeout scale 4"));

			// Suspension makes the scale irrelevant, so its clause must displace the scale's rather than stack with it.
			FModularTestRunConfigDialogTestAccessor::OnSuspendTimeoutsChanged(*Dialog, ECheckBoxState::Checked);
			TEST_ASSERT_EQUAL_STRING(TEXT("Suspension displaces the scale clause"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked, timeouts suspended"));

			FModularTestRunConfigDialogTestAccessor::OnRecycleEnvChanged(*Dialog, EMTFEnvRecycleChoice::ForceOn);
			TEST_ASSERT_EQUAL_STRING(TEXT("Every non-default knob earns a clause"), FModularTestRunConfigDialogTestAccessor::GetCheckedTestsSummary(*Dialog).ToString(), TEXT("0 tests checked, timeouts suspended, env recycle forced on"));
		});

		It(TEXT("Widget_RunConfig_PushedOverridesFollowTheKnobsAndReleaseRestores"), [this]()
		{
			// The pushed overrides are process-global; a host may hold its own values, so the exit restores rather than clears.
			const TOptional<bool> SavedSuppressed = UE::MTF::GetTimeoutsSuppressedOverride();
			const TOptional<double> SavedScale = UE::MTF::GetTimeoutScaleOverride();
			const TOptional<bool> SavedRecycle = UE::MTF::GetEnvRecycleOverride();
			ON_SCOPE_EXIT
			{
				UE::MTF::SetTimeoutsSuppressedOverride(SavedSuppressed);
				UE::MTF::SetTimeoutScaleOverride(SavedScale);
				UE::MTF::SetEnvRecycleOverride(SavedRecycle);
			};

			// A host-held override would poison the baseline read below, so the It starts from unset.
			UE::MTF::SetTimeoutsSuppressedOverride(TOptional<bool>());
			UE::MTF::SetTimeoutScaleOverride(TOptional<double>());
			UE::MTF::SetEnvRecycleOverride(TOptional<bool>());

			// The suppression fallthrough reads the debugger live, so the assertions pin the effective scale, which only the overrides move.
			const double BaselineScale = UE::MTF::GetEffectiveTimeoutScale();

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			ViewModel->SetTimeoutScaleOverride(4.0);
			ViewModel->SetRecycleEnvOverride(false);
			ViewModel->PushAdvancedRunOptionOverrides();

			TEST_ASSERT_EQUAL_FLOAT(TEXT("The armed scale reaches the framework accessor"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), 4.0f);

			// Suspension makes the scale irrelevant; pushing it anyway would respawn suppressed workers on every scale edit.
			ViewModel->SetSuspendTimeouts(true);
			ViewModel->PushAdvancedRunOptionOverrides();

			TEST_ASSERT_TRUE(TEXT("Suspend pushes suppression"), UE::MTF::AreTimeoutsSuppressed());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Suspend pushes the scale unset, back to the baseline"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), static_cast<float>(BaselineScale));

			ViewModel->SetSuspendTimeouts(false);
			ViewModel->ResetAdvancedRunOptions();
			ViewModel->PushAdvancedRunOptionOverrides();

			TEST_ASSERT_EQUAL_FLOAT(TEXT("Reset pushes the scale back to unset"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), static_cast<float>(BaselineScale));

			// Release undoes the push, so overrides scoped to one host never outlive it into runs that host never dispatched.
			ViewModel->SetTimeoutScaleOverride(4.0);
			ViewModel->PushAdvancedRunOptionOverrides();
			TEST_REQUIRE_EQUAL_FLOAT(TEXT("The re-armed scale reaches the accessor before the release"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), 4.0f);

			ViewModel->ReleaseAdvancedRunOptionOverrides();
			TEST_ASSERT_EQUAL_FLOAT(TEXT("The release restores the baseline scale"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), static_cast<float>(BaselineScale));

			// A viewmodel that never pushed holds no claim on the overrides, so its release must not disturb another pusher's armed state.
			ViewModel->PushAdvancedRunOptionOverrides();
			TEST_REQUIRE_EQUAL_FLOAT(TEXT("The pusher re-arms the scale"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), 4.0f);

			const TSharedRef<FModularTestViewModel> BystanderViewModel = MakeShared<FModularTestViewModel>();
			BystanderViewModel->ReleaseAdvancedRunOptionOverrides();
			TEST_ASSERT_EQUAL_FLOAT(TEXT("A never-pushed viewmodel's release leaves the armed scale standing"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), 4.0f);

			ViewModel->ReleaseAdvancedRunOptionOverrides();
		});

		It(TEXT("Widget_RunConfig_ForegroundingTheConfigTabHandsTheLiveRunToTheBeacon"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(FModularTestRunTabConfig(), Manifest);

			FModularTestLiveStatus LiveRun;
			LiveRun.bRunning = true;
			LiveRun.RunStartSeconds = 1000.0;
			LiveRun.CompletedTests = 1;
			LiveRun.TotalTests = 3;
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, LiveRun);
			TEST_REQUIRE_TRUE(TEXT("The live run tab holds the foreground with the beacon yielded"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Collapsed);

			// The config tab covers the run tab when it opens, so the run's only remaining surface is the beacon row.
			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tab hosts the run config dialog"), FindRunConfigDialog(*Runner).IsValid());
			TEST_ASSERT_TRUE(TEXT("Foregrounding the config tab hands the live run to the beacon"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);

			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*FindRunConfigDialog(*Runner));
			TEST_ASSERT_TRUE(TEXT("Closing the config tab returns the run to its tab and yields the beacon"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Collapsed);
		});

		It(TEXT("Widget_RunConfig_CloseRestoresTheForegroundTabTheUserCameFrom"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			// The config tab inserts at its layout index AHEAD of the run tabs, so the well's neighbour pick on close lands on the FIRST run tab. Coming from the SECOND is what makes the restore observable.
			ModularTestRunnerUICore::FRunManifest FirstManifest;
			FirstManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteA"), TEXT("SoleTest")));
			Tabs->AddRunTab(FModularTestRunTabConfig(), FirstManifest);

			ModularTestRunnerUICore::FRunManifest SecondManifest;
			SecondManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteB"), TEXT("SoleTest")));
			Tabs->AddRunTab(FModularTestRunTabConfig(), SecondManifest);

			FModularTestRunTabsTestAccessor::SelectRunTab(*Tabs, 1);
			TEST_REQUIRE_TRUE(TEXT("The second run tab holds the foreground before the open"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 1));

			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The tab hosts the run config dialog"), FindRunConfigDialog(*Runner).IsValid());
			TEST_REQUIRE_FALSE(TEXT("The config tab takes the foreground from the second run tab"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 1));

			FModularTestRunConfigDialogTestAccessor::OnClickCancel(*FindRunConfigDialog(*Runner));

			TEST_ASSERT_FALSE(TEXT("Cancel closes the config tab"), FModularTestRunnerWindowTestAccessor::GetRunConfigTab(*Runner).IsValid());
			TEST_ASSERT_TRUE(TEXT("Closing the config tab restores the run tab the user came from"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 1));
			TEST_ASSERT_FALSE(TEXT("The well's neighbour pick never wins over the restore"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));
		});
	});

	Describe(TEXT("RunTabs"), [this]()
	{
		It(TEXT("Widget_RunTabs_TestsTabIsPermanentAndRunTabsDock"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_ASSERT_TRUE(TEXT("The Tests dock tab exists and refuses close"), FModularTestRunTabsTestAccessor::IsTestsTabOpenAndPermanent(*Tabs));

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("An accepted run mints a dock tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_TRUE(TEXT("The new run tab has a live SDockTab"), FModularTestRunTabsTestAccessor::HasDockTab(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The newest run tab takes the foreground"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));
		});

		It(TEXT("Widget_RunTabs_DockSuffixCarriesCompactCountsOnly"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_TRUE(TEXT("A run with no reported total carries no suffix, so the label owns the whole tab"), FModularTestRunTabsTestAccessor::GetRunTabDockLabelSuffix(*Tabs, 0).IsEmpty());

			FModularTestLiveStatus LiveStatus = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			LiveStatus.CompletedTests = 252;
			LiveStatus.TotalTests = 598;
			Tabs->UpdateLiveProgress(LiveStatus);

			// The dock's suffix slot is AutoWidth with no overflow policy, so anything verbose here crushes the label and overruns the close button.
			TEST_ASSERT_EQUAL_STRING(TEXT("A reporting run's suffix is the bare counts, never the verbose progress line"), FModularTestRunTabsTestAccessor::GetRunTabDockLabelSuffix(*Tabs, 0).ToString(), TEXT(" 252/598"));

			Tabs->FreezeLiveTab();
			TEST_ASSERT_TRUE(TEXT("A finished run drops its suffix; the outcome reads from the tab icon and the panel"), FModularTestRunTabsTestAccessor::GetRunTabDockLabelSuffix(*Tabs, 0).IsEmpty());
		});

		It(TEXT("Widget_RunTabs_ColdWindowCarriesNoRunTabs"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_ASSERT_EQUAL_INT(TEXT("A cold window carries no run tabs"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 0);
			TEST_ASSERT_TRUE(TEXT("The Tests tab holds the front on a cold window"), FModularTestRunTabsTestAccessor::IsTestsTabForeground(*Tabs));
		});

		It(TEXT("Widget_RunTabs_DispatchBroadcastCreatesAndSelectsTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SoleTest");
			TestRow.DisplayName = TEXT("SoleTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast creates its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The new run tab takes the foreground"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 0);
			TEST_ASSERT_TRUE(TEXT("The new run tab owns a live dock tab"), FModularTestRunTabsTestAccessor::HasDockTab(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The created tab is the live one"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_EQUAL_STRING(TEXT("A single-test dispatch names the tab after the test"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 0), TEXT("SoleTest"));
			TEST_ASSERT_TRUE(TEXT("The tab header counts the manifest's dispatched tests"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("1 test - InProcess")));
			TEST_ASSERT_TRUE(TEXT("The window wires the tab Stop to its cancel path"), FModularTestRunTabsTestAccessor::IsStopRunRequestedBound(*Tabs));
		});

		It(TEXT("Widget_RunTabs_TestStateRoutesByManifestKeyAndFrozenTabsAreImmutable"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const FString ManifestKey = TEXT("ModularTest.Plugin.Suite.SoleTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = ManifestKey;
			TestRow.DisplayName = TEXT("SoleTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			ModularTestRunnerUICore::FRunTestState StartState;
			StartState.BroadcastKey = ManifestKey;
			StartState.Status = EAutomationState::InProcess;
			ViewModel->OnRunTestStateChanged.Broadcast(StartState);

			// Every broadcast can rehash the row-state map, so each read re-finds the row rather than holding a pointer across one.
			const FModularTestRunRowState* StartedRowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("A manifest-keyed start lands a row state on the live tab"), StartedRowState != nullptr);
			TEST_ASSERT_TRUE(TEXT("The started row reads InProcess"), StartedRowState->LatestStatus == EAutomationState::InProcess);

			ModularTestRunnerUICore::FRunTestState ForeignState;
			ForeignState.BroadcastKey = TEXT("ModularTest.ForeignPlugin.ForeignSuite.ForeignTest");
			ForeignState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(ForeignState);

			TEST_ASSERT_TRUE(TEXT("A key outside the manifest is dropped, never adopted as a row"), FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ForeignState.BroadcastKey) == nullptr);

			ModularTestRunnerUICore::FRunTestState EndState;
			EndState.BroadcastKey = ManifestKey;
			EndState.Status = EAutomationState::Success;
			EndState.DurationSeconds = 1.25;
			EndState.bHasWarnings = true;
			EndState.Entries.Add(FTestLogMessage{ TEXT("warned once"), EAutomationEventType::Warning });
			ViewModel->OnRunTestStateChanged.Broadcast(EndState);

			const FModularTestRunRowState* CompletedRowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("The completion keeps the row state"), CompletedRowState != nullptr);
			TEST_ASSERT_TRUE(TEXT("The completed row merges to Success"), CompletedRowState->MergedStatus == EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("The completed row keeps its warn flag"), CompletedRowState->bHasWarnings);
			TEST_ASSERT_EQUAL_INT(TEXT("The completed row carries its entries"), CompletedRowState->Entries.Num(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The completion is counted once"), CompletedRowState->CompletionCount, 1);

			Tabs->FreezeLiveTab();

			ModularTestRunnerUICore::FRunTestState LateState;
			LateState.BroadcastKey = ManifestKey;
			LateState.Status = EAutomationState::Fail;
			ViewModel->OnRunTestStateChanged.Broadcast(LateState);

			const FModularTestRunRowState* FrozenRowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("The frozen tab keeps the row state it collected"), FrozenRowState != nullptr);
			TEST_ASSERT_TRUE(TEXT("A frozen tab never mutates, so the late fail is dropped"), FrozenRowState->MergedStatus == EAutomationState::Success);
			TEST_ASSERT_EQUAL_INT(TEXT("The frozen row's completion count is unchanged"), FrozenRowState->CompletionCount, 1);
		});

		It(TEXT("Widget_RunTabs_RowEntriesKeepTheLatestLoudPass"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const FString ManifestKey = TEXT("ModularTest.Plugin.Suite.RepeatedTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = ManifestKey;
			TestRow.DisplayName = TEXT("RepeatedTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			ModularTestRunnerUICore::FRunTestState FailPass;
			FailPass.BroadcastKey = ManifestKey;
			FailPass.Status = EAutomationState::Fail;
			FailPass.Entries.Add(FTestLogMessage{ TEXT("first pass blew up"), EAutomationEventType::Error });
			FailPass.Entries.Add(FTestLogMessage{ TEXT("first pass context"), EAutomationEventType::Info });
			ViewModel->OnRunTestStateChanged.Broadcast(FailPass);

			const FModularTestRunRowState* AfterFail = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("The failing pass lands a row state"), AfterFail != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("The failing pass carries both of its entries"), AfterFail->Entries.Num(), 2);

			ModularTestRunnerUICore::FRunTestState WarnPass;
			WarnPass.BroadcastKey = ManifestKey;
			WarnPass.Status = EAutomationState::Success;
			WarnPass.bHasWarnings = true;
			WarnPass.Entries.Add(FTestLogMessage{ TEXT("second pass looked sideways"), EAutomationEventType::Warning });
			ViewModel->OnRunTestStateChanged.Broadcast(WarnPass);

			const FModularTestRunRowState* AfterWarn = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("The warning pass keeps the row state"), AfterWarn != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("A warning pass replaces the stored entries rather than appending to them"), AfterWarn->Entries.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The stored entry is the latest loud pass's own"), AfterWarn->Entries[0].Text, TEXT("second pass looked sideways"));

			ModularTestRunnerUICore::FRunTestState CleanPass;
			CleanPass.BroadcastKey = ManifestKey;
			CleanPass.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(CleanPass);

			const FModularTestRunRowState* AfterClean = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, ManifestKey);
			TEST_REQUIRE_TRUE(TEXT("The clean pass keeps the row state"), AfterClean != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("A clean pass never clears what the loud pass left to read"), AfterClean->Entries.Num(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Every pass still counts as a completion"), AfterClean->CompletionCount, 3);
		});

		It(TEXT("Widget_RunTabs_ForeignRunSnapshotsDropOnceTheRunClockIsAdopted"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			FModularTestLiveStatus OwnSnapshot = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			OwnSnapshot.CompletedTests = 3;
			Tabs->UpdateLiveProgress(OwnSnapshot);

			// A Session Frontend or command-line run drives the same channel, and only its run clock tells it apart.
			FModularTestLiveStatus ForeignSnapshot = OwnSnapshot;
			ForeignSnapshot.RunStartSeconds = OwnSnapshot.RunStartSeconds - 60.0;
			ForeignSnapshot.PhaseDisplayName = TEXT("ForeignPhase");
			ForeignSnapshot.CompletedTests = 99;
			ForeignSnapshot.TotalTests = 400;
			Tabs->UpdateLiveProgress(ForeignSnapshot);

			TEST_ASSERT_EQUAL_INT(TEXT("A snapshot from another run's clock never lands its counts"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 0), 3);
			TEST_ASSERT_EQUAL_STRING(TEXT("A snapshot from another run's clock never lands its phase"), FModularTestRunTabsTestAccessor::GetEntryLiveSnapshot(*Tabs, 0).PhaseDisplayName, TEXT("RunTest"));

			FModularTestLiveStatus OwnFollowUp = OwnSnapshot;
			OwnFollowUp.CompletedTests = 6;
			Tabs->UpdateLiveProgress(OwnFollowUp);

			TEST_ASSERT_EQUAL_INT(TEXT("The adopted run's own follow-up still lands"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 0), 6);
		});

		It(TEXT("Widget_RunTabs_PhaseEventsAppendToTheLiveLogOnly"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TEXT("ModularTest.PluginA.Suite.SoleTest");
			TestRow.DisplayName = TEXT("SoleTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("PluginA");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			FModularTestPhaseEvent RunStarted;
			RunStarted.Type = EModularTestPhaseEventType::RunStarted;
			ViewModel->OnRunPhaseEvent.Broadcast(RunStarted);

			FModularTestPhaseEvent Milestone;
			Milestone.Type = EModularTestPhaseEventType::Milestone;
			Milestone.PluginName = TEXT("PluginA");
			Milestone.SuiteDisplayName = TEXT("Suite");
			Milestone.MilestoneText = TEXT("Halfway there");
			Milestone.DurationSeconds = 1.5;
			ViewModel->OnRunPhaseEvent.Broadcast(Milestone);

			FModularTestPhaseEvent ForeignPhase;
			ForeignPhase.Type = EModularTestPhaseEventType::PhaseCompleted;
			ForeignPhase.PluginName = TEXT("ForeignPlugin");
			ForeignPhase.PhaseDisplayName = TEXT("RunTest");
			ViewModel->OnRunPhaseEvent.Broadcast(ForeignPhase);

			// The spotlight and the header already carry the live phase, so a start row would only pad the stream.
			FModularTestPhaseEvent LocalPhaseStarted;
			LocalPhaseStarted.Type = EModularTestPhaseEventType::PhaseStarted;
			LocalPhaseStarted.PluginName = TEXT("PluginA");
			LocalPhaseStarted.SuiteDisplayName = TEXT("Suite");
			LocalPhaseStarted.PhaseDisplayName = TEXT("RunTest");
			ViewModel->OnRunPhaseEvent.Broadcast(LocalPhaseStarted);

			TEST_REQUIRE_EQUAL_INT(TEXT("The run boundary and the milestone land; the foreign completion and every phase start are dropped"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);
			TEST_ASSERT_TRUE(TEXT("The first row is the run boundary"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).Text.Contains(TEXT("Run started")));
			TEST_ASSERT_TRUE(TEXT("The second row is the milestone with its suite bracket"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 1).Text.Contains(TEXT("[Suite] Halfway there")));
			TEST_ASSERT_FALSE(TEXT("Log rows are stamped once at receipt"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).TimeStamp.IsEmpty());

			Tabs->FreezeLiveTab();
			ViewModel->OnRunPhaseEvent.Broadcast(Milestone);

			TEST_ASSERT_EQUAL_INT(TEXT("A frozen tab accepts no further log rows"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);
		});

		It(TEXT("Widget_RunTabs_TestCompletionsGroupEntriesWithSeverity"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow FailingRow;
			FailingRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.FailingTest");
			FailingRow.DisplayName = TEXT("FailingTest");
			FailingRow.SuiteDisplayName = TEXT("Suite");
			FailingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(FailingRow);

			ModularTestRunnerUICore::FRunManifestRow WarnedRow = FailingRow;
			WarnedRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.WarnedTest");
			WarnedRow.DisplayName = TEXT("WarnedTest");
			Manifest.Rows.Add(WarnedRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = FailingRow.BroadcastKey;
			FailState.Status = EAutomationState::Fail;
			FailState.DurationSeconds = 0.5;
			FailState.Entries.Add(FTestLogMessage{ TEXT("assertion blew up"), EAutomationEventType::Error });
			FailState.Entries.Add(FTestLogMessage{ TEXT("context line"), EAutomationEventType::Info });
			ViewModel->OnRunTestStateChanged.Broadcast(FailState);

			ModularTestRunnerUICore::FRunTestState WarnState;
			WarnState.BroadcastKey = WarnedRow.BroadcastKey;
			WarnState.Status = EAutomationState::Success;
			WarnState.DurationSeconds = 0.25;
			WarnState.bHasWarnings = true;
			WarnState.Entries.Add(FTestLogMessage{ TEXT("looked sideways"), EAutomationEventType::Warning });
			ViewModel->OnRunTestStateChanged.Broadcast(WarnState);

			TEST_REQUIRE_EQUAL_INT(TEXT("Each completion appends one group row"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);

			const FModularTestRunLogNode& FailNode = FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0);
			TEST_ASSERT_TRUE(TEXT("The failed group row names the test and outcome"), FailNode.Text.Contains(TEXT("FailingTest")) && FailNode.Text.Contains(TEXT("Fail")));
			TEST_ASSERT_TRUE(TEXT("The failed group row reads as an error"), FailNode.Severity == EAutomationEventType::Error);
			TEST_ASSERT_EQUAL_INT(TEXT("The failed group carries its entries as children"), FailNode.Children.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("A failure expands by default"), FailNode.bDefaultExpanded);

			const FModularTestRunLogNode& WarnNode = FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 1);
			TEST_ASSERT_TRUE(TEXT("A passing test with warnings reads as a warning"), WarnNode.Severity == EAutomationEventType::Warning);
			TEST_ASSERT_FALSE(TEXT("A pass stays collapsed by default"), WarnNode.bDefaultExpanded);
		});

		It(TEXT("Widget_RunTabs_KindTogglesAndScopeFilterTheLog"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow PassingRow;
			PassingRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.PassingTest");
			PassingRow.DisplayName = TEXT("PassingTest");
			PassingRow.SuiteDisplayName = TEXT("Suite");
			PassingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(PassingRow);

			ModularTestRunnerUICore::FRunManifestRow FailingRow = PassingRow;
			FailingRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.FailingTest");
			FailingRow.DisplayName = TEXT("FailingTest");
			Manifest.Rows.Add(FailingRow);

			ModularTestRunnerUICore::FRunManifestRow WarnedRow = PassingRow;
			WarnedRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.WarnedTest");
			WarnedRow.DisplayName = TEXT("WarnedTest");
			Manifest.Rows.Add(WarnedRow);

			ModularTestRunnerUICore::FRunManifestRow SkippedRow = PassingRow;
			SkippedRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SkippedTest");
			SkippedRow.DisplayName = TEXT("SkippedTest");
			Manifest.Rows.Add(SkippedRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			FModularTestPhaseEvent RunStarted;
			RunStarted.Type = EModularTestPhaseEventType::RunStarted;
			ViewModel->OnRunPhaseEvent.Broadcast(RunStarted);

			ModularTestRunnerUICore::FRunTestState PassState;
			PassState.BroadcastKey = PassingRow.BroadcastKey;
			PassState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(PassState);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = FailingRow.BroadcastKey;
			FailState.Status = EAutomationState::Fail;
			FailState.Entries.Add(FTestLogMessage{ TEXT("assertion blew up"), EAutomationEventType::Error });
			ViewModel->OnRunTestStateChanged.Broadcast(FailState);

			ModularTestRunnerUICore::FRunTestState WarnState;
			WarnState.BroadcastKey = WarnedRow.BroadcastKey;
			WarnState.Status = EAutomationState::Success;
			WarnState.bHasWarnings = true;
			ViewModel->OnRunTestStateChanged.Broadcast(WarnState);

			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = SkippedRow.BroadcastKey;
			SkipState.Status = EAutomationState::Skipped;
			ViewModel->OnRunTestStateChanged.Broadcast(SkipState);

			TEST_ASSERT_EQUAL_INT(TEXT("The phase count covers the run boundary"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Phase), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Each outcome classifies its own group row"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Fail), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("A warned pass classifies as a warn row, not a pass row"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Warn), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("A clean pass classifies as a pass row"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Pass), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("A skip classifies as a skip row"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Skip), 1);

			// The tree owns the per-test roll call, so the log opens on the failure, the warn and the phase progress.
			TEST_REQUIRE_EQUAL_INT(TEXT("Passes and skips are hidden by default, leaving the boundary, the failure and the warn"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 3);

			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Pass, true);
			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Skip, true);
			TEST_ASSERT_EQUAL_INT(TEXT("Showing passes and skips brings the whole stream back"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 5);

			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Phase, false);
			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Pass, false);
			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Skip, false);
			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Fail, false);
			TEST_ASSERT_EQUAL_INT(TEXT("A warn row has no toggle to hide behind, so it survives every filter"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 1);

			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Phase, true);
			FModularTestRunTabsTestAccessor::ToggleLogKind(*Tabs, 0, EModularTestRunLogKind::Fail, true);
			FModularTestRunTabsTestAccessor::SetLogScope(*Tabs, 0, FailingRow.BroadcastKey);
			TEST_ASSERT_EQUAL_INT(TEXT("Scoping to one test filters the stream to its rows"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 1);

			FModularTestRunTabsTestAccessor::SetLogScope(*Tabs, 0, FString());
			TEST_ASSERT_EQUAL_INT(TEXT("Clearing the scope restores the default stream"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 3);
		});

		It(TEXT("Widget_RunTabs_LogNodeCapEvictsTheOldestChunk"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			for (int32 MilestoneIndex = 0; MilestoneIndex < 5; ++MilestoneIndex)
			{
				FModularTestPhaseEvent Milestone;
				Milestone.Type = EModularTestPhaseEventType::Milestone;
				Milestone.MilestoneText = FString::Printf(TEXT("milestone %d"), MilestoneIndex);
				Tabs->RoutePhaseEvent(Milestone);
			}

			TEST_REQUIRE_EQUAL_INT(TEXT("Every milestone landed a row"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 5);

			FModularTestRunTabsTestAccessor::EvictLogNodes(*Tabs, 0, /*MaxNodes*/ 2, /*EvictionChunk*/ 2);

			TEST_ASSERT_EQUAL_INT(TEXT("Passing the cap by more than a chunk evicts from the front down to the cap"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The oldest rows are the ones that go"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).Text, TEXT("milestone 3 (0.0s)"));
			TEST_ASSERT_EQUAL_INT(TEXT("The kind counts drop with the evicted rows"), FModularTestRunTabsTestAccessor::GetLogKindCount(*Tabs, 0, EModularTestRunLogKind::Phase), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("The filtered stream rebuilds around what is left"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 2);

			FModularTestRunTabsTestAccessor::EvictLogNodes(*Tabs, 0, /*MaxNodes*/ 2, /*EvictionChunk*/ 2);
			TEST_ASSERT_EQUAL_INT(TEXT("A stream within a chunk of the cap keeps every row"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);
		});

		It(TEXT("Widget_RunTabs_TabLabelUsesTheRunScopeAndHeaderDropsStarted"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SoleTest");
			TestRow.DisplayName = TEXT("SoleTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			TEST_ASSERT_EQUAL_STRING(TEXT("A single-test run names its tab after the test"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 0), TEXT("SoleTest"));
			TEST_ASSERT_FALSE(TEXT("The header no longer stamps a start time"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("started")));

			ViewModel->OnRunDispatched.Broadcast(ModularTestRunnerUICore::FRunManifest());
			TEST_REQUIRE_EQUAL_INT(TEXT("A scopeless dispatch staged a second tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("No scope falls back to the run ordinal"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 1), TEXT("Run 2"));
		});

		It(TEXT("Widget_RunTabs_ElapsedAdoptsTheRunClockAndFrozenReadsTook"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			// The snapshot's run clock started well before the tab; adopting it must swing the elapsed reading.
			FModularTestLiveStatus Snapshot = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			Snapshot.RunStartSeconds = FPlatformTime::Seconds() - 100.0;
			Tabs->UpdateLiveProgress(Snapshot);

			const FString LiveElapsed = FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).ToString();
			TEST_REQUIRE_TRUE(TEXT("A live tab reads as elapsed"), LiveElapsed.StartsWith(TEXT("Elapsed: ")));

			const int32 LiveSeconds = FCString::Atoi(*LiveElapsed.RightChop(9));
			TEST_ASSERT_TRUE(TEXT("The elapsed clock adopted the snapshot's run start"), LiveSeconds >= 99);

			// The executor's clock starts at its first test, so its 42s must lose to the span the tab actually lived.
			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			RunCompleted.DurationSeconds = 42.0;
			Tabs->RoutePhaseEvent(RunCompleted);

			TEST_REQUIRE_FALSE(TEXT("The run completion froze the tab"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_EQUAL_STRING(TEXT("A frozen tab reads the span it lived, not the executor's duration or the adopted run clock"), FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).ToString(), TEXT("Took 0s"));
		});

		It(TEXT("Widget_RunTabs_TookCountsFromDispatchNotFirstTest"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			// The editor holds every interactive dispatch for a fixed wait before the first test; the injected gap stands in for it.
			FModularTestRunTabsTestAccessor::SetRunTabDispatchedAtSeconds(*Tabs, 0, FPlatformTime::Seconds() - 5.0);

			Tabs->UpdateLiveProgress(MakeRunningStatus(TEXT("RunTest"), 0.0, 0.0));

			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			RunCompleted.DurationSeconds = 0.15;
			Tabs->RoutePhaseEvent(RunCompleted);

			TEST_REQUIRE_FALSE(TEXT("The run completion froze the tab"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_EQUAL_STRING(TEXT("A rerun of fast tests reports the wall time from its dispatch"), FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).ToString(), TEXT("Took 5s"));
		});

		It(TEXT("Widget_RunTabs_UnreportedFreezeStillReadsAWallClockDuration"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			Tabs->FreezeLiveTab();

			// A poll-driven freeze never hears a run completion, so the wall clock is the only duration there is.
			TEST_ASSERT_TRUE(TEXT("A tab frozen without a run completion still reads a final duration"), FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).ToString().StartsWith(TEXT("Took ")));
			TEST_ASSERT_FALSE(TEXT("A tab frozen without a run completion shows no outcome badge"), FModularTestRunTabsTestAccessor::HasTerminalOutcome(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The badge stays collapsed until an outcome arrives"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeVisibility(*Tabs, 0) == EVisibility::Collapsed);
		});

		It(TEXT("Widget_RunTabs_RunCompletedStampsTheOutcomeAndFreezes"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const auto MakeRow = [](const TCHAR* Name, ModularTestRunnerUICore::ERunManifestDispatch Dispatch) -> ModularTestRunnerUICore::FRunManifestRow
			{
				ModularTestRunnerUICore::FRunManifestRow Row;
				Row.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.%ls"), Name);
				Row.DisplayName = Name;
				Row.SuiteDisplayName = TEXT("Suite");
				Row.PluginName = TEXT("Plugin");
				Row.Dispatch = Dispatch;

				return Row;
			};

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeRow(TEXT("WarnedTest"), ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("FailingTest"), ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("AbsentTest"), ModularTestRunnerUICore::ERunManifestDispatch::Dispatched));
			Manifest.Rows.Add(MakeRow(TEXT("ExcludedTest"), ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded));
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			ModularTestRunnerUICore::FRunTestState WarnState;
			WarnState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.WarnedTest");
			WarnState.Status = EAutomationState::Success;
			WarnState.bHasWarnings = true;
			ViewModel->OnRunTestStateChanged.Broadcast(WarnState);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.FailingTest");
			FailState.Status = EAutomationState::Fail;
			ViewModel->OnRunTestStateChanged.Broadcast(FailState);

			const FModularTestRunTabTally Tally = FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("A passing test with warnings counts as warned, not passed"), Tally.Warned, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The failure counts"), Tally.Failed, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The never-reported test counts as not run"), Tally.NotRun, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The context-excluded row counts as excluded"), Tally.Excluded, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Nothing counts as a plain pass"), Tally.Passed, 0);

			// No running snapshot ever landed, so only the RunCompleted stamp can carry a real outcome.
			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Cancelled;
			RunCompleted.DurationSeconds = 3.2;
			ViewModel->OnRunPhaseEvent.Broadcast(RunCompleted);

			TEST_ASSERT_FALSE(TEXT("RunCompleted freezes the tab without waiting for an idle poll"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			TEST_ASSERT_TRUE(TEXT("The completion stamps an outcome to show"), FModularTestRunTabsTestAccessor::HasTerminalOutcome(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The outcome badge is visible once stamped"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeVisibility(*Tabs, 0) == EVisibility::Visible);
			TEST_ASSERT_EQUAL_STRING(TEXT("The badge names the executor's outcome"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(*Tabs, 0).ToString(), TEXT("Run cancelled"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The frozen tab reads the span it lived, not the completion's duration"), FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).ToString(), TEXT("Took 0s"));

			ModularTestRunnerUICore::FRunTestState LateState;
			LateState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.AbsentTest");
			LateState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(LateState);

			// This run dispatched AbsentTest, so its late completion fills the row the freeze left empty.
			TEST_ASSERT_EQUAL_INT(TEXT("A dispatched row's late completion clears its not-run state"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0).NotRun, 0);

			// A second run dispatching the same key is the ambiguous case: a frozen tab still awaiting the row and a
			// live tab that dispatched it both have a claim. The live run wins, because a frozen run that had actually
			// reached that test would already hold its report; an unreported row means that run never ran it.
			ViewModel->OnRunDispatched.Broadcast(Manifest);
			TEST_REQUIRE_EQUAL_INT(TEXT("The second run opened its own tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);

			ModularTestRunnerUICore::FRunTestState SharedKeyState;
			SharedKeyState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.AbsentTest");
			SharedKeyState.Status = EAutomationState::Fail;
			ViewModel->OnRunTestStateChanged.Broadcast(SharedKeyState);

			TEST_ASSERT_EQUAL_INT(TEXT("The live run owns a completion for a key it dispatched"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 1).Failed, 1);

			// The frozen tab already failed FailingTest during its own run; the newer run's AbsentTest result must not
			// add a second failure to that history.
			TEST_ASSERT_EQUAL_INT(TEXT("The frozen run's history is not rewritten by the newer run's completion"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0).Failed, 1);

			// The excluded chip reads "excluded" beside a context-only count elsewhere, so a collision keeps its own figure.
			TEST_ASSERT_EQUAL_INT(TEXT("A context exclusion counts as excluded"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0).Excluded, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("No collision row means no collision count"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0).CollisionExcluded, 0);
		});

		It(TEXT("Widget_RunTabs_LateCompletionOfADispatchedKeyStillLands"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SlowTest");
			TestRow.RegisteredPath = TEXT("ModularTest.Plugin.Suite.SlowTest");
			TestRow.DisplayName = TEXT("SlowTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			// The executor's deferred teardown report lands after RunCompleted, so the boundary can outrun a completion.
			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			ViewModel->OnRunPhaseEvent.Broadcast(RunCompleted);

			TEST_REQUIRE_FALSE(TEXT("RunCompleted froze the tab"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			ModularTestRunnerUICore::FRunTestState LateState;
			LateState.BroadcastKey = TestRow.BroadcastKey;
			LateState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(LateState);

			const FModularTestRunTabTally Tally = FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0);

			TEST_ASSERT_EQUAL_INT(TEXT("A test that ran is not left labelled not-run by its own freeze"), Tally.NotRun, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("The late completion counts where it belongs"), Tally.Passed, 1);
		});

		It(TEXT("Widget_RunTabs_OutcomeBadgeReadsTheExecutorNotTheTally"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.PassingTest");
			TestRow.DisplayName = TEXT("PassingTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			ModularTestRunnerUICore::FRunTestState PassState;
			PassState.BroadcastKey = TestRow.BroadcastKey;
			PassState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(PassState);

			// A run can fail on suite work no dispatched row carried, so the badge reads the executor's outcome, not the tally.
			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Failed;
			ViewModel->OnRunPhaseEvent.Broadcast(RunCompleted);

			TEST_REQUIRE_EQUAL_INT(TEXT("Every dispatched test passed, so the chips count no failure"), FModularTestRunTabsTestAccessor::GetRunTabTally(*Tabs, 0).Failed, 0);
			TEST_ASSERT_EQUAL_STRING(TEXT("A failed run reads FAILED on the badge even with a clean test tally"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(*Tabs, 0).ToString(), TEXT("Run FAILED"));
			TEST_ASSERT_TRUE(TEXT("The strip glyph follows the executor's outcome, not the tally"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) == ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::Fail));
		});

		It(TEXT("Widget_RunTabs_LifecycleScopeKeepsItsPhaseRows"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SetupKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SetupRow;
			SetupRow.BroadcastKey = SetupKey;
			SetupRow.RegisteredPath = SetupKey;
			SetupRow.DisplayName = TEXT("SuiteSetup");
			SetupRow.SuiteDisplayName = TEXT("Suite");
			SetupRow.PluginName = TEXT("Plugin");
			SetupRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup;
			Manifest.Rows.Add(SetupRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestPhaseEvent SetupCompleted;
			SetupCompleted.Type = EModularTestPhaseEventType::PhaseCompleted;
			SetupCompleted.PluginName = TEXT("Plugin");
			SetupCompleted.SuiteDisplayName = TEXT("Suite");
			SetupCompleted.PhaseDisplayName = TEXT("SuiteSetup");
			SetupCompleted.DurationSeconds = 1.5;
			Tabs->RoutePhaseEvent(SetupCompleted);

			FModularTestPhaseEvent SetupMilestone;
			SetupMilestone.Type = EModularTestPhaseEventType::Milestone;
			SetupMilestone.PluginName = TEXT("Plugin");
			SetupMilestone.SuiteDisplayName = TEXT("Suite");
			SetupMilestone.PhaseDisplayName = TEXT("SuiteSetup");
			SetupMilestone.MilestoneText = TEXT("backend ready");
			Tabs->RoutePhaseEvent(SetupMilestone);

			TEST_REQUIRE_EQUAL_INT(TEXT("Both lifecycle events append"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("A lifecycle completion carries its row's key"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).BroadcastKey, SetupKey);
			TEST_ASSERT_EQUAL_STRING(TEXT("A lifecycle milestone carries the same key"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 1).BroadcastKey, SetupKey);

			FModularTestRunTabsTestAccessor::SetLogScope(*Tabs, 0, SetupKey);
			TEST_ASSERT_EQUAL_INT(TEXT("Scoping to the lifecycle row keeps its phase rows"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 2);

			FModularTestPhaseEvent TestPhase;
			TestPhase.Type = EModularTestPhaseEventType::PhaseCompleted;
			TestPhase.PluginName = TEXT("Plugin");
			TestPhase.SuiteDisplayName = TEXT("Suite");
			TestPhase.PhaseDisplayName = TEXT("RunTest");
			Tabs->RoutePhaseEvent(TestPhase);

			TEST_ASSERT_EQUAL_INT(TEXT("A non-lifecycle phase stays outside the lifecycle scope"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 2);

			FModularTestRunTabsTestAccessor::SetLogScope(*Tabs, 0, FString());
			TEST_ASSERT_EQUAL_INT(TEXT("Clearing the scope restores the full stream"), FModularTestRunTabsTestAccessor::GetFilteredLogNodeCount(*Tabs, 0), 3);
		});

		It(TEXT("Widget_RunTabs_LogCapCountsEntryChildren"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString TestKey = TEXT("ModularTest.Plugin.Suite.ChattyTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = TestKey;
			TestRow.RegisteredPath = TestKey;
			TestRow.DisplayName = TEXT("ChattyTest");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState ChattyState;
			ChattyState.BroadcastKey = TestKey;
			ChattyState.Status = EAutomationState::Fail;
			for (int32 EntryIndex = 0; EntryIndex < 300; ++EntryIndex)
			{
				ChattyState.Entries.Add(FTestLogMessage{ FString::Printf(TEXT("entry %d"), EntryIndex), EAutomationEventType::Error });
			}

			Tabs->RouteTestState(ChattyState);
			TEST_REQUIRE_EQUAL_INT(TEXT("One completion appends one group"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 1);

			const FModularTestRunLogNode& FirstGroup = FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("A chatty completion's children truncate to the per-group cap plus the tail row"), FirstGroup.Children.Num(), 257);
			TEST_ASSERT_TRUE(TEXT("The tail row says what was cut"), FirstGroup.Children.Last()->Text.Contains(TEXT("44 more")));

			for (int32 CompletionIndex = 0; CompletionIndex < 90; ++CompletionIndex)
			{
				Tabs->RouteTestState(ChattyState);
			}

			int64 TotalNodes = 0;
			for (int32 NodeIndex = 0; NodeIndex < FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0); ++NodeIndex)
			{
				TotalNodes += 1 + FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, NodeIndex).Children.Num();
			}

			// The ring deliberately rides one eviction chunk over the cap between sweeps.
			TEST_ASSERT_TRUE(TEXT("The ring counts entry children, so chatty groups cannot hold unbounded nodes"), TotalNodes <= 22000);
		});

		It(TEXT("Widget_RunTabs_ActiveRunTabOwnsOnlyItsOwnLiveRun"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestLiveStatus OwnRun;
			OwnRun.bRunning = true;
			OwnRun.RunStartSeconds = 1000.0;
			OwnRun.CompletedTests = 1;
			OwnRun.TotalTests = 3;
			Tabs->UpdateLiveProgress(OwnRun);

			TEST_ASSERT_TRUE(TEXT("The active run tab owns the run whose clock it adopted"), FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(*Tabs, OwnRun));

			FModularTestLiveStatus ForeignRun = OwnRun;
			ForeignRun.RunStartSeconds = 2000.0;
			TEST_ASSERT_FALSE(TEXT("A run on another clock is not the active tab's run"), FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(*Tabs, ForeignRun));

			FModularTestRunTabsTestAccessor::SelectTestsTab(*Tabs);
			TEST_ASSERT_FALSE(TEXT("The Tests tab shows no run, so it owns none"), FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(*Tabs, OwnRun));

			FModularTestRunTabsTestAccessor::SelectRunTab(*Tabs, 0);
			TEST_ASSERT_TRUE(TEXT("Returning to the run tab restores its ownership"), FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(*Tabs, OwnRun));

			Tabs->FreezeLiveTab();
			TEST_ASSERT_FALSE(TEXT("A frozen tab shows a finished run, so a live one is not its own"), FModularTestRunTabsTestAccessor::DoesActiveTabOwnLiveRun(*Tabs, OwnRun));
		});

		It(TEXT("Widget_Window_BeaconYieldsToTheTabThatShowsTheRun"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(FModularTestRunTabConfig(), Manifest);

			FModularTestLiveStatus OwnRun;
			OwnRun.bRunning = true;
			OwnRun.RunStartSeconds = 1000.0;
			OwnRun.CompletedTests = 1;
			OwnRun.TotalTests = 3;
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, OwnRun);

			TEST_ASSERT_TRUE(TEXT("The beacon yields while the active tab shows the same run"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Collapsed);

			FModularTestRunTabsTestAccessor::SelectTestsTab(*Tabs);
			TEST_ASSERT_TRUE(TEXT("The Tests tab hides the run, so the beacon carries it"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);

			FModularTestRunTabsTestAccessor::SelectRunTab(*Tabs, 0);
			FModularTestLiveStatus ForeignRun = OwnRun;
			ForeignRun.RunStartSeconds = 2000.0;
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, ForeignRun);
			TEST_ASSERT_TRUE(TEXT("A foreign run is not on the active tab, so the beacon carries it"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);
		});

		It(TEXT("Widget_RunTabs_LifecycleOutcomeDetailLandsOnTheRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SetupKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");
			const FString TeardownKey = TEXT("ModularTest.Plugin.Suite.SuiteTeardown");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SetupRow;
			SetupRow.BroadcastKey = SetupKey;
			SetupRow.RegisteredPath = SetupKey;
			SetupRow.DisplayName = TEXT("SuiteSetup");
			SetupRow.SuiteDisplayName = TEXT("Suite");
			SetupRow.PluginName = TEXT("Plugin");
			SetupRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup;
			Manifest.Rows.Add(SetupRow);

			ModularTestRunnerUICore::FRunManifestRow TeardownRow = SetupRow;
			TeardownRow.BroadcastKey = TeardownKey;
			TeardownRow.RegisteredPath = TeardownKey;
			TeardownRow.DisplayName = TEXT("SuiteTeardown");
			TeardownRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown;
			Manifest.Rows.Add(TeardownRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestPhaseEvent TimedOutSetup;
			TimedOutSetup.Type = EModularTestPhaseEventType::PhaseCompleted;
			TimedOutSetup.PluginName = TEXT("Plugin");
			TimedOutSetup.SuiteDisplayName = TEXT("Suite");
			TimedOutSetup.PhaseDisplayName = TEXT("SuiteSetup");
			TimedOutSetup.Outcome = EModularTestPhaseOutcome::TimedOut;
			TimedOutSetup.DurationSeconds = 12.3;
			Tabs->RoutePhaseEvent(TimedOutSetup);

			const FModularTestRunRowState* SetupState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SetupKey);
			TEST_REQUIRE_TRUE(TEXT("A timed-out setup mints row state for its lifecycle row"), SetupState != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The row carries the outcome the completion cannot"), SetupState->DetailText, TEXT("timed out"));

			FModularTestPhaseEvent CleanTeardown;
			CleanTeardown.Type = EModularTestPhaseEventType::PhaseCompleted;
			CleanTeardown.PluginName = TEXT("Plugin");
			CleanTeardown.SuiteDisplayName = TEXT("Suite");
			CleanTeardown.PhaseDisplayName = TEXT("SuiteTeardown");
			CleanTeardown.Outcome = EModularTestPhaseOutcome::Completed;
			Tabs->RoutePhaseEvent(CleanTeardown);

			TEST_ASSERT_TRUE(TEXT("A clean completion has no nuance to add, so it mints no row state"), FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, TeardownKey) == nullptr);

			// A later pass that completes clean must not leave the earlier pass's nuance beside a green icon.
			FModularTestPhaseEvent CleanSetup = CleanTeardown;
			CleanSetup.PhaseDisplayName = TEXT("SuiteSetup");
			Tabs->RoutePhaseEvent(CleanSetup);

			const FModularTestRunRowState* ClearedState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SetupKey);
			TEST_REQUIRE_TRUE(TEXT("The timed-out pass's row state survives the clean pass"), ClearedState != nullptr);
			TEST_ASSERT_TRUE(TEXT("A clean completion clears the stale outcome nuance"), ClearedState->DetailText.IsEmpty());
		});

		It(TEXT("Widget_RunTabs_LifecycleEventsSkipACollidingTestRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			// The collision manifest carries the shared key on the TEST row; the lazy lifecycle still emits phase events.
			const FString SharedKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow TestRow;
			TestRow.BroadcastKey = SharedKey;
			TestRow.RegisteredPath = SharedKey;
			TestRow.DisplayName = TEXT("SuiteSetup");
			TestRow.SuiteDisplayName = TEXT("Suite");
			TestRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(TestRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestPhaseEvent TimedOutSetup;
			TimedOutSetup.Type = EModularTestPhaseEventType::PhaseCompleted;
			TimedOutSetup.PluginName = TEXT("Plugin");
			TimedOutSetup.SuiteDisplayName = TEXT("Suite");
			TimedOutSetup.PhaseDisplayName = TEXT("SuiteSetup");
			TimedOutSetup.Outcome = EModularTestPhaseOutcome::TimedOut;
			Tabs->RoutePhaseEvent(TimedOutSetup);

			const FModularTestRunRowState* TestState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SharedKey);
			TEST_ASSERT_TRUE(TEXT("Suite outcome nuance never decorates the test that owns the colliding key"), TestState == nullptr || TestState->DetailText.IsEmpty());

			FModularTestPhaseEvent Milestone;
			Milestone.Type = EModularTestPhaseEventType::Milestone;
			Milestone.PluginName = TEXT("Plugin");
			Milestone.SuiteDisplayName = TEXT("Suite");
			Milestone.PhaseDisplayName = TEXT("SuiteSetup");
			Milestone.MilestoneText = TEXT("backend ready");
			Tabs->RoutePhaseEvent(Milestone);

			TEST_ASSERT_EQUAL_INT(TEXT("Suite milestones never hang under the test that owns the colliding key"), FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SharedKey).Num(), 0);
		});

		It(TEXT("Widget_RunTabs_LifecycleCompletionLightsItsRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SetupKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SetupRow;
			SetupRow.BroadcastKey = SetupKey;
			SetupRow.RegisteredPath = SetupKey;
			SetupRow.DisplayName = TEXT("SuiteSetup");
			SetupRow.SuiteDisplayName = TEXT("Suite");
			SetupRow.PluginName = TEXT("Plugin");
			SetupRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup;
			Manifest.Rows.Add(SetupRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			// Lifecycle phases complete as first-class automation tests, so the generic completion path lights their rows.
			ModularTestRunnerUICore::FRunTestState SetupCompletion;
			SetupCompletion.BroadcastKey = SetupKey;
			SetupCompletion.Status = EAutomationState::Success;
			SetupCompletion.DurationSeconds = 42.31;
			Tabs->RouteTestState(SetupCompletion);

			const FModularTestRunRowState* SetupState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SetupKey);
			TEST_REQUIRE_TRUE(TEXT("The lifecycle completion mints row state"), SetupState != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("The lifecycle row reads the completion's status"), (int32)SetupState->MergedStatus, (int32)EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("The lifecycle row reads the completion's duration"), FMath::IsNearlyEqual(SetupState->DurationSeconds, 42.31, 0.001));
			TEST_ASSERT_EQUAL_INT(TEXT("The completion counts once"), SetupState->CompletionCount, 1);
		});

		It(TEXT("Widget_RunTabs_FailureEntriesHangUnderTheirRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString FailingKey = TEXT("ModularTest.Plugin.Suite.FailingTest");
			const FString PassingKey = TEXT("ModularTest.Plugin.Suite.PassingTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow FailingRow;
			FailingRow.BroadcastKey = FailingKey;
			FailingRow.RegisteredPath = FailingKey;
			FailingRow.DisplayName = TEXT("FailingTest");
			FailingRow.SuiteDisplayName = TEXT("Suite");
			FailingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(FailingRow);

			ModularTestRunnerUICore::FRunManifestRow PassingRow = FailingRow;
			PassingRow.BroadcastKey = PassingKey;
			PassingRow.RegisteredPath = PassingKey;
			PassingRow.DisplayName = TEXT("PassingTest");
			Manifest.Rows.Add(PassingRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = FailingKey;
			FailState.Status = EAutomationState::Fail;
			for (int32 EntryIndex = 0; EntryIndex < 12; ++EntryIndex)
			{
				FailState.Entries.Add(FTestLogMessage{ FString::Printf(TEXT("entry %d"), EntryIndex), EAutomationEventType::Error });
			}
			Tabs->RouteTestState(FailState);

			const TArray<FString> FailDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, FailingKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The failing row hangs a capped page of entries plus the overflow tail"), FailDetails.Num(), 9);
			TEST_ASSERT_EQUAL_STRING(TEXT("The row's own label already carries entry 0, so the page leads with entry 1"), FailDetails[0], TEXT("entry 1"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The tail counts what was cut without claiming a kind"), FailDetails[8], TEXT("3 more"));
			TEST_ASSERT_TRUE(TEXT("A failing row opens so its entries read at a glance"), FModularTestRunTabsTestAccessor::IsManifestRowExpanded(*Tabs, 0, FailingKey));

			ModularTestRunnerUICore::FRunTestState PassState;
			PassState.BroadcastKey = PassingKey;
			PassState.Status = EAutomationState::Success;
			PassState.Entries.Add(FTestLogMessage{ TEXT("quiet pass entry"), EAutomationEventType::Info });
			Tabs->RouteTestState(PassState);

			TEST_ASSERT_EQUAL_INT(TEXT("A quiet pass hangs nothing under its row"), FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, PassingKey).Num(), 0);
		});

		It(TEXT("Widget_RunTabs_FailureDetailPageDoesNotRepeatTheRowsExcerpt"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString FailingKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow FailingRow;
			FailingRow.BroadcastKey = FailingKey;
			FailingRow.RegisteredPath = FailingKey;
			FailingRow.DisplayName = TEXT("SuiteSetup");
			FailingRow.SuiteDisplayName = TEXT("Suite");
			FailingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(FailingRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = FailingKey;
			FailState.Status = EAutomationState::Fail;
			FailState.Entries.Add(FTestLogMessage{ TEXT("JoinIslandByLinkCode failed: player controller is not at the frontend"), EAutomationEventType::Error });
			FailState.Entries.Add(FTestLogMessage{ TEXT("Project limits failed to be queried from online service"), EAutomationEventType::Warning });
			FailState.Entries.Add(FTestLogMessage{ TEXT("FAIL: TriggerIslandSuite"), EAutomationEventType::Error });
			Tabs->RouteTestState(FailState);

			const FString InlineExcerpt = FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, FailingKey);
			TEST_ASSERT_EQUAL_STRING(TEXT("The row leads with the first error"), InlineExcerpt, TEXT("JoinIslandByLinkCode failed: player controller is not at the frontend"));

			const TArray<FString> FailDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, FailingKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The page keeps the two entries the row's own label does not already show"), FailDetails.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("The first entry, already shown inline, does not repeat in the page"), !FailDetails.Contains(InlineExcerpt));
			TEST_ASSERT_EQUAL_STRING(TEXT("The remaining entries keep their arrival order"), FailDetails[0], TEXT("Project limits failed to be queried from online service"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The second error still reads once its own line"), FailDetails[1], TEXT("FAIL: TriggerIslandSuite"));
		});

		It(TEXT("Widget_RunTabs_SkipReasonReadsInlineAndHangsUnderItsRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SkippedKey = TEXT("ModularTest.Plugin.Suite.SkippedTest");
			const FString CascadeKey = TEXT("ModularTest.Plugin.Suite.CascadeSkippedTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SkippedRow;
			SkippedRow.BroadcastKey = SkippedKey;
			SkippedRow.RegisteredPath = SkippedKey;
			SkippedRow.DisplayName = TEXT("SkippedTest");
			SkippedRow.SuiteDisplayName = TEXT("Suite");
			SkippedRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(SkippedRow);

			ModularTestRunnerUICore::FRunManifestRow CascadeRow = SkippedRow;
			CascadeRow.BroadcastKey = CascadeKey;
			CascadeRow.RegisteredPath = CascadeKey;
			CascadeRow.DisplayName = TEXT("CascadeSkippedTest");
			Manifest.Rows.Add(CascadeRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = SkippedKey;
			SkipState.Status = EAutomationState::Skipped;
			SkipState.Entries.Add(FTestLogMessage{ TEXT("Skipped: requires MultiProcess backend"), EAutomationEventType::Info });
			Tabs->RouteTestState(SkipState);

			const FModularTestRunRowState* RowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SkippedKey);
			TEST_REQUIRE_TRUE(TEXT("The skip completion mints row state"), RowState != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The marker's reason lands on the row state"), RowState->SkipReason, TEXT("requires MultiProcess backend"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The skipped row reads its reason inline"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SkippedKey), TEXT("requires MultiProcess backend"));

			const TArray<FString> SkipDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SkippedKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The skip hangs its marker entry under the row"), SkipDetails.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The detail leaf carries the full marker"), SkipDetails[0], TEXT("Skipped: requires MultiProcess backend"));
			TEST_ASSERT_FALSE(TEXT("A skip stays collapsed instead of opening like a failure"), FModularTestRunTabsTestAccessor::IsManifestRowExpanded(*Tabs, 0, SkippedKey));

			TEST_REQUIRE_EQUAL_INT(TEXT("The completion appended its log group"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The log line says why"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).Text, TEXT("SkippedTest: Skipped - requires MultiProcess backend (0.00s)"));

			ModularTestRunnerUICore::FRunTestState CascadeState;
			CascadeState.BroadcastKey = CascadeKey;
			CascadeState.Status = EAutomationState::Skipped;
			CascadeState.Entries.Add(FTestLogMessage{ TEXT("Skipped: prerequisite for 'Suite' unsatisfied"), EAutomationEventType::Warning });
			Tabs->RouteTestState(CascadeState);

			TEST_ASSERT_EQUAL_STRING(TEXT("A Warning-typed cascade marker still yields its reason"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, CascadeKey), TEXT("prerequisite for 'Suite' unsatisfied"));
		});

		It(TEXT("Widget_RunTabs_LaterPassClearsTheSkipReasonAndItsPage"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SkippedKey = TEXT("ModularTest.Plugin.Suite.SkippedTest");
			const FString BareKey = TEXT("ModularTest.Plugin.Suite.BareSkipTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SkippedRow;
			SkippedRow.BroadcastKey = SkippedKey;
			SkippedRow.RegisteredPath = SkippedKey;
			SkippedRow.DisplayName = TEXT("SkippedTest");
			SkippedRow.SuiteDisplayName = TEXT("Suite");
			SkippedRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(SkippedRow);

			ModularTestRunnerUICore::FRunManifestRow BareRow = SkippedRow;
			BareRow.BroadcastKey = BareKey;
			BareRow.RegisteredPath = BareKey;
			BareRow.DisplayName = TEXT("BareSkipTest");
			Manifest.Rows.Add(BareRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState ReasonedSkip;
			ReasonedSkip.BroadcastKey = SkippedKey;
			ReasonedSkip.Status = EAutomationState::Skipped;
			ReasonedSkip.Entries.Add(FTestLogMessage{ TEXT("Skipped: requires MultiProcess backend"), EAutomationEventType::Info });
			Tabs->RouteTestState(ReasonedSkip);

			// The suite gate can lift between passes, so the same row skips with a reason and then runs clean.
			ModularTestRunnerUICore::FRunTestState CleanPass;
			CleanPass.BroadcastKey = SkippedKey;
			CleanPass.Status = EAutomationState::Success;
			Tabs->RouteTestState(CleanPass);

			const FModularTestRunRowState* RowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SkippedKey);
			TEST_REQUIRE_TRUE(TEXT("The completions minted row state"), RowState != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("A clean pass resolves the row out of Skipped"), (int32)RowState->MergedStatus, (int32)EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("The resolving pass clears the reason"), RowState->SkipReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("The resolving pass shows nothing inline"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SkippedKey).IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("The resolving pass takes the skip page with it"), FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SkippedKey).Num(), 0);

			ModularTestRunnerUICore::FRunTestState FirstReasoned;
			FirstReasoned.BroadcastKey = BareKey;
			FirstReasoned.Status = EAutomationState::Skipped;
			FirstReasoned.Entries.Add(FTestLogMessage{ TEXT("Skipped: pool exhausted"), EAutomationEventType::Info });
			Tabs->RouteTestState(FirstReasoned);

			ModularTestRunnerUICore::FRunTestState BareSkip;
			BareSkip.BroadcastKey = BareKey;
			BareSkip.Status = EAutomationState::Skipped;
			BareSkip.Entries.Add(FTestLogMessage{ TEXT("Skipped"), EAutomationEventType::Info });
			Tabs->RouteTestState(BareSkip);

			TEST_ASSERT_TRUE(TEXT("A bare skip does not keep the earlier pass's reason"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, BareKey).IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("A bare skip takes the reasoned page with it"), FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, BareKey).Num(), 0);
		});

		It(TEXT("Widget_RunTabs_SkipPageCarriesTheMarkerOnAnEntryHeavyRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SkippedKey = TEXT("ModularTest.Plugin.Suite.SkippedTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SkippedRow;
			SkippedRow.BroadcastKey = SkippedKey;
			SkippedRow.RegisteredPath = SkippedKey;
			SkippedRow.DisplayName = TEXT("SkippedTest");
			SkippedRow.SuiteDisplayName = TEXT("Suite");
			SkippedRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(SkippedRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			// The executor appends the marker after the test's own entries, past the detail page's head slice.
			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = SkippedKey;
			SkipState.Status = EAutomationState::Skipped;
			for (int32 EntryIndex = 0; EntryIndex < 12; ++EntryIndex)
			{
				SkipState.Entries.Add(FTestLogMessage{ FString::Printf(TEXT("entry %d"), EntryIndex), EAutomationEventType::Info });
			}
			SkipState.Entries.Add(FTestLogMessage{ TEXT("Skipped: requires MultiProcess backend"), EAutomationEventType::Info });
			Tabs->RouteTestState(SkipState);

			const TArray<FString> SkipDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SkippedKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The skip page is the marker alone"), SkipDetails.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The marker survives an entry-heavy completion"), SkipDetails[0], TEXT("Skipped: requires MultiProcess backend"));
		});

		It(TEXT("Widget_RunTabs_BareSkipStaysQuiet"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SkippedKey = TEXT("ModularTest.Plugin.Suite.SkippedTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SkippedRow;
			SkippedRow.BroadcastKey = SkippedKey;
			SkippedRow.RegisteredPath = SkippedKey;
			SkippedRow.DisplayName = TEXT("SkippedTest");
			SkippedRow.SuiteDisplayName = TEXT("Suite");
			SkippedRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(SkippedRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = SkippedKey;
			SkipState.Status = EAutomationState::Skipped;
			SkipState.Entries.Add(FTestLogMessage{ TEXT("Skipped"), EAutomationEventType::Info });
			Tabs->RouteTestState(SkipState);

			const FModularTestRunRowState* RowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, SkippedKey);
			TEST_REQUIRE_TRUE(TEXT("The skip completion mints row state"), RowState != nullptr);
			TEST_ASSERT_TRUE(TEXT("A bare marker yields no reason"), RowState->SkipReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("A reasonless skip shows nothing inline"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SkippedKey).IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("A reasonless skip hangs nothing under its row"), FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SkippedKey).Num(), 0);

			TEST_REQUIRE_EQUAL_INT(TEXT("The completion appended its log group"), FModularTestRunTabsTestAccessor::GetLogNodeCount(*Tabs, 0), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The log line stays the plain skip"), FModularTestRunTabsTestAccessor::GetLogNode(*Tabs, 0, 0).Text, TEXT("SkippedTest: Skipped (0.00s)"));
		});

		It(TEXT("Widget_RunTabs_SkipReasonBeatsTheLifecycleNuanceWord"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SetupKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SetupRow;
			SetupRow.BroadcastKey = SetupKey;
			SetupRow.RegisteredPath = SetupKey;
			SetupRow.DisplayName = TEXT("SuiteSetup");
			SetupRow.SuiteDisplayName = TEXT("Suite");
			SetupRow.PluginName = TEXT("Plugin");
			SetupRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup;
			Manifest.Rows.Add(SetupRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestPhaseEvent PhaseSkipped;
			PhaseSkipped.Type = EModularTestPhaseEventType::PhaseCompleted;
			PhaseSkipped.PluginName = TEXT("Plugin");
			PhaseSkipped.SuiteDisplayName = TEXT("Suite");
			PhaseSkipped.PhaseDisplayName = TEXT("SuiteSetup");
			PhaseSkipped.Outcome = EModularTestPhaseOutcome::Skipped;
			Tabs->RoutePhaseEvent(PhaseSkipped);

			TEST_ASSERT_EQUAL_STRING(TEXT("Before the completion arrives the row reads the bare nuance word"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SetupKey), TEXT("skipped"));

			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = SetupKey;
			SkipState.Status = EAutomationState::Skipped;
			SkipState.Entries.Add(FTestLogMessage{ TEXT("Skipped: backend cannot host this suite"), EAutomationEventType::Info });
			Tabs->RouteTestState(SkipState);

			TEST_ASSERT_EQUAL_STRING(TEXT("The completion's reason replaces the nuance word"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SetupKey), TEXT("backend cannot host this suite"));

			Tabs->RoutePhaseEvent(PhaseSkipped);

			TEST_ASSERT_EQUAL_STRING(TEXT("A late nuance word never clobbers the reason"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, SetupKey), TEXT("backend cannot host this suite"));
		});

		It(TEXT("Widget_RunTabs_FailureKeepsItsExcerptOverALaterSkip"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString FailingKey = TEXT("ModularTest.Plugin.Suite.FailingTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow FailingRow;
			FailingRow.BroadcastKey = FailingKey;
			FailingRow.RegisteredPath = FailingKey;
			FailingRow.DisplayName = TEXT("FailingTest");
			FailingRow.SuiteDisplayName = TEXT("Suite");
			FailingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(FailingRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = FailingKey;
			FailState.Status = EAutomationState::Fail;
			FailState.Entries.Add(FTestLogMessage{ TEXT("assertion blew up"), EAutomationEventType::Error });
			FailState.Entries.Add(FTestLogMessage{ TEXT("stack unwound cleanly"), EAutomationEventType::Info });
			Tabs->RouteTestState(FailState);

			ModularTestRunnerUICore::FRunTestState SkipState;
			SkipState.BroadcastKey = FailingKey;
			SkipState.Status = EAutomationState::Skipped;
			SkipState.Entries.Add(FTestLogMessage{ TEXT("Skipped: late skip request"), EAutomationEventType::Info });
			Tabs->RouteTestState(SkipState);

			const FModularTestRunRowState* RowState = FModularTestRunTabsTestAccessor::FindRowState(*Tabs, 0, FailingKey);
			TEST_REQUIRE_TRUE(TEXT("The completions minted row state"), RowState != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("The failure stays the merged truth"), (int32)RowState->MergedStatus, (int32)EAutomationState::Fail);
			TEST_ASSERT_EQUAL_STRING(TEXT("The row keeps leading with its error excerpt"), FModularTestRunTabsTestAccessor::GetManifestRowInlineDetailText(*Tabs, 0, FailingKey), TEXT("assertion blew up"));

			const TArray<FString> FailDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, FailingKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The error page drops the entry the row's own excerpt already shows"), FailDetails.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The skip page never replaces the failure's remaining entries"), FailDetails[0], TEXT("stack unwound cleanly"));
		});

		It(TEXT("Widget_RunTabs_AllSkippedGroupRollsUpItsCount"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString FirstKey = TEXT("ModularTest.Plugin.Suite.FirstTest");
			const FString SecondKey = TEXT("ModularTest.Plugin.Suite.SecondTest");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow FirstRow;
			FirstRow.BroadcastKey = FirstKey;
			FirstRow.RegisteredPath = FirstKey;
			FirstRow.DisplayName = TEXT("FirstTest");
			FirstRow.SuiteDisplayName = TEXT("Suite");
			FirstRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(FirstRow);

			ModularTestRunnerUICore::FRunManifestRow SecondRow = FirstRow;
			SecondRow.BroadcastKey = SecondKey;
			SecondRow.RegisteredPath = SecondKey;
			SecondRow.DisplayName = TEXT("SecondTest");
			Manifest.Rows.Add(SecondRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FirstSkip;
			FirstSkip.BroadcastKey = FirstKey;
			FirstSkip.Status = EAutomationState::Skipped;
			Tabs->RouteTestState(FirstSkip);

			ModularTestRunnerUICore::FRunTestState SecondSkip;
			SecondSkip.BroadcastKey = SecondKey;
			SecondSkip.Status = EAutomationState::Skipped;
			Tabs->RouteTestState(SecondSkip);

			TEST_ASSERT_EQUAL_STRING(TEXT("A fully skipped group says so folded"), FModularTestRunTabsTestAccessor::GetManifestGroupRollupText(*Tabs, 0, 0), TEXT("2 skipped"));

			ModularTestRunnerUICore::FRunTestState SecondFail;
			SecondFail.BroadcastKey = SecondKey;
			SecondFail.Status = EAutomationState::Fail;
			Tabs->RouteTestState(SecondFail);

			TEST_ASSERT_EQUAL_STRING(TEXT("A failure outranks the skip count"), FModularTestRunTabsTestAccessor::GetManifestGroupRollupText(*Tabs, 0, 0), TEXT("1 failed"));
		});

		It(TEXT("Widget_RunTabs_MilestonesHangUnderTheirLifecycleRow"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const FString SetupKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow SetupRow;
			SetupRow.BroadcastKey = SetupKey;
			SetupRow.RegisteredPath = SetupKey;
			SetupRow.DisplayName = TEXT("SuiteSetup");
			SetupRow.SuiteDisplayName = TEXT("Suite");
			SetupRow.PluginName = TEXT("Plugin");
			SetupRow.Kind = ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup;
			Manifest.Rows.Add(SetupRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestPhaseEvent Milestone;
			Milestone.Type = EModularTestPhaseEventType::Milestone;
			Milestone.PluginName = TEXT("Plugin");
			Milestone.SuiteDisplayName = TEXT("Suite");
			Milestone.PhaseDisplayName = TEXT("SuiteSetup");
			Milestone.MilestoneText = TEXT("backend ready");
			Tabs->RoutePhaseEvent(Milestone);

			Milestone.MilestoneText = TEXT("map loaded");
			Milestone.DurationSeconds = 2.5;
			Tabs->RoutePhaseEvent(Milestone);

			const TArray<FString> SetupDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SetupKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both milestones hang under the lifecycle row"), SetupDetails.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("The detail leaf reads as the log's milestone row"), SetupDetails[0].Contains(TEXT("backend ready")));
			TEST_ASSERT_TRUE(TEXT("Milestones keep their arrival order"), SetupDetails[1].Contains(TEXT("map loaded")));

			// A failed pass replaces the page; a following milestone joins the tail count without claiming to be an entry.
			ModularTestRunnerUICore::FRunTestState SetupFailure;
			SetupFailure.BroadcastKey = SetupKey;
			SetupFailure.Status = EAutomationState::Fail;
			for (int32 EntryIndex = 0; EntryIndex < 12; ++EntryIndex)
			{
				SetupFailure.Entries.Add(FTestLogMessage{ FString::Printf(TEXT("entry %d"), EntryIndex), EAutomationEventType::Error });
			}
			Tabs->RouteTestState(SetupFailure);

			Milestone.MilestoneText = TEXT("late milestone");
			Tabs->RoutePhaseEvent(Milestone);

			const TArray<FString> PagedDetails = FModularTestRunTabsTestAccessor::GetManifestRowDetailTexts(*Tabs, 0, SetupKey);
			TEST_REQUIRE_EQUAL_INT(TEXT("The page keeps its shape after the late milestone"), PagedDetails.Num(), 9);
			TEST_ASSERT_EQUAL_STRING(TEXT("The tail counts the milestone alongside the cut entries, minus the one the row's label already shows"), PagedDetails[8], TEXT("4 more"));
		});

		It(TEXT("Widget_RunTabs_GroupRowCountsCompletedOfDispatched"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			for (int32 TestIndex = 0; TestIndex < 3; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}

			ModularTestRunnerUICore::FRunManifestRow ExcludedRow;
			ExcludedRow.RegisteredPath = TEXT("ModularTest.Plugin.Suite.ExcludedTest");
			ExcludedRow.DisplayName = TEXT("ExcludedTest");
			ExcludedRow.SuiteDisplayName = TEXT("Suite");
			ExcludedRow.PluginName = TEXT("Plugin");
			ExcludedRow.Dispatch = ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded;
			Manifest.Rows.Add(ExcludedRow);
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			for (int32 TestIndex = 0; TestIndex < 2; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunTestState Completion;
				Completion.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				Completion.Status = EAutomationState::Success;
				Tabs->RouteTestState(Completion);
			}

			TEST_ASSERT_EQUAL_STRING(TEXT("The group counts completed of dispatched tests, ignoring the excluded row"), FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(*Tabs, 0, 0), TEXT("2 / 3"));

			// A later pass restarts the group's count instead of saturating at the total.
			ModularTestRunnerUICore::FRunTestState SecondPass;
			SecondPass.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test0");
			SecondPass.Status = EAutomationState::Success;
			Tabs->RouteTestState(SecondPass);

			TEST_ASSERT_EQUAL_STRING(TEXT("The group counts the current pass, not lifetime completions"), FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(*Tabs, 0, 0), TEXT("1 / 3"));

			ModularTestRunnerUICore::FRunTestState FailedCompletion;
			FailedCompletion.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test1");
			FailedCompletion.Status = EAutomationState::Fail;
			Tabs->RouteTestState(FailedCompletion);

			TEST_ASSERT_EQUAL_STRING(TEXT("A folded group still says where the failures are"), FModularTestRunTabsTestAccessor::GetManifestGroupRollupText(*Tabs, 0, 0), TEXT("1 failed"));
		});

		It(TEXT("Widget_RunTabs_GroupRowCountsRestartWithPhasesEachPass"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("Test0")));
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("Test1")));

			FModularTestRunTabConfig PassesConfig = MakeRunTabConfig();
			PassesConfig.RunCount = 2;
			Tabs->AddRunTab(PassesConfig, Manifest);

			const auto Complete = [&Tabs](const TCHAR* Key)
			{
				ModularTestRunnerUICore::FRunTestState Completion;
				Completion.BroadcastKey = Key;
				Completion.Status = EAutomationState::Success;

				Tabs->RouteTestState(Completion);
			};

			Complete(TEXT("ModularTest.Plugin.Suite.SuiteSetup"));
			Complete(TEXT("ModularTest.Plugin.Suite.Test0"));
			Complete(TEXT("ModularTest.Plugin.Suite.Test1"));

			TEST_ASSERT_EQUAL_STRING(TEXT("The first pass counts the phase beside its tests"), FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(*Tabs, 0, 0), TEXT("3 / 3"));

			// Suite phases dispatch and report again every pass, so the re-reported setup is what opens pass two.
			Complete(TEXT("ModularTest.Plugin.Suite.SuiteSetup"));

			TEST_ASSERT_EQUAL_STRING(TEXT("A new pass restarts the count at its re-reported phase"), FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(*Tabs, 0, 0), TEXT("1 / 3"));

			Complete(TEXT("ModularTest.Plugin.Suite.Test0"));
			Complete(TEXT("ModularTest.Plugin.Suite.Test1"));

			TEST_ASSERT_EQUAL_STRING(TEXT("The second pass climbs back through phase and tests alike"), FModularTestRunTabsTestAccessor::GetManifestGroupProgressText(*Tabs, 0, 0), TEXT("3 / 3"));
		});

		It(TEXT("Widget_RunTabs_NotDispatchedRowsSinkToTheGroupBottom"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow ExcludedRow;
			ExcludedRow.RegisteredPath = TEXT("ModularTest.Plugin.Suite.ExcludedTest");
			ExcludedRow.DisplayName = TEXT("ExcludedTest");
			ExcludedRow.SuiteDisplayName = TEXT("Suite");
			ExcludedRow.PluginName = TEXT("Plugin");
			ExcludedRow.Dispatch = ModularTestRunnerUICore::ERunManifestDispatch::ContextExcluded;
			Manifest.Rows.Add(ExcludedRow);

			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteTeardown"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown));
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			const TArray<FString> RowNames = FModularTestRunTabsTestAccessor::GetManifestGroupRowNames(*Tabs, 0, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("All four rows land in the suite group"), RowNames.Num(), 4);
			TEST_ASSERT_EQUAL_STRING(TEXT("Setup pins the top"), RowNames[0], TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Dispatched tests read next"), RowNames[1], TEXT("SoleTest"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Teardown closes the dispatched rows"), RowNames[2], TEXT("SuiteTeardown"));
			TEST_ASSERT_EQUAL_STRING(TEXT("What never dispatched sinks below everything that did"), RowNames[3], TEXT("ExcludedTest"));
		});

		It(TEXT("Widget_RunTabs_LargeManifestsStartCollapsedAndFollowTheRun"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest SmallManifest;
			SmallManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SmallSuite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), SmallManifest);

			TEST_ASSERT_TRUE(TEXT("A small manifest opens with its groups readable"), FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(*Tabs, 0, 0));

			ModularTestRunnerUICore::FRunManifest LargeManifest;
			for (int32 TestIndex = 0; TestIndex < 201; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.SuiteDisplayName = TestIndex < 100 ? TEXT("SuiteA") : TEXT("SuiteB");
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.%ls.Test%d"), *TestRow.SuiteDisplayName, TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.PluginName = TEXT("Plugin");
				LargeManifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), LargeManifest);

			TEST_ASSERT_FALSE(TEXT("A RunAll-scale manifest opens navigable, not as a 200-row wall"), FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(*Tabs, 1, 0));
			TEST_ASSERT_FALSE(TEXT("Every group starts folded at that scale"), FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(*Tabs, 1, 1));

			FModularTestLiveStatus Spotlight;
			Spotlight.bRunning = true;
			Spotlight.RunStartSeconds = 1000.0;
			Spotlight.CurrentTestPath = TEXT("ModularTest.Plugin.SuiteB.Test150");
			Tabs->UpdateLiveProgress(Spotlight);

			TEST_ASSERT_TRUE(TEXT("The spotlight opens the group the run is inside"), FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(*Tabs, 1, 1));
			TEST_ASSERT_FALSE(TEXT("Groups the run has not reached stay folded"), FModularTestRunTabsTestAccessor::IsManifestGroupExpanded(*Tabs, 1, 0));
		});

		It(TEXT("Widget_RunTabs_ProblemChipsFilterTheTreeToProblems"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			const TCHAR* TestNames[] = { TEXT("FailingTest"), TEXT("WarningTest"), TEXT("PassingTest") };
			for (const TCHAR* TestName : TestNames)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.%ls"), TestName);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = TestName;
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.FailingTest");
			FailState.Status = EAutomationState::Fail;
			Tabs->RouteTestState(FailState);

			ModularTestRunnerUICore::FRunTestState WarnState;
			WarnState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.WarningTest");
			WarnState.Status = EAutomationState::Success;
			WarnState.bHasWarnings = true;
			Tabs->RouteTestState(WarnState);

			FModularTestRunTabsTestAccessor::ToggleProblemsOnly(*Tabs, 0, true);

			const TArray<FString> ProblemRows = FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("Problems-only keeps the failing and warning rows alone"), ProblemRows.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The failing row survives the filter"), ProblemRows[0], TEXT("FailingTest"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The warning row survives the filter"), ProblemRows[1], TEXT("WarningTest"));

			// A problem arriving while filtered must appear without retoggling.
			ModularTestRunnerUICore::FRunTestState LateFail;
			LateFail.BroadcastKey = TEXT("ModularTest.Plugin.Suite.PassingTest");
			LateFail.Status = EAutomationState::Fail;
			Tabs->RouteTestState(LateFail);

			TEST_ASSERT_EQUAL_INT(TEXT("A fresh failure joins the filtered view as it lands"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);

			FModularTestRunTabsTestAccessor::ToggleProblemsOnly(*Tabs, 0, false);
			TEST_ASSERT_EQUAL_INT(TEXT("Toggling off restores the full manifest"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);
		});

		It(TEXT("Widget_RunTabs_TimelineDrawerStartsCollapsed"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			TEST_REQUIRE_TRUE(TEXT("The run tab hosts the timeline drawer"), FModularTestRunTabsTestAccessor::HasTimelineDrawer(*Tabs, 0));
			TEST_ASSERT_FALSE(TEXT("The timeline opens on request, never by default"), FModularTestRunTabsTestAccessor::IsTimelineDrawerExpanded(*Tabs, 0));
		});

		It(TEXT("Widget_RunTabs_RerunOpensItsTabBesideTheSourceTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			// The window's rerun handler dispatches straight through to AddRunTab, so the origin is armed for exactly this window.
			TSharedPtr<SModularTestRunTabs> Tabs;
			bool bOriginArmedDuringDispatch = false;

			SAssignNew(Tabs, SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				]
				.OnRerunRequested(SModularTestRunTabs::FOnRerunRequested::CreateLambda([&Tabs, &bOriginArmedDuringDispatch](const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config)
				{
					bOriginArmedDuringDispatch = FModularTestRunTabsTestAccessor::HasPendingInsertOrigin(*Tabs);

					Tabs->AddRunTab(Config, Manifest);
				}));

			FWidgetHost Host(Tabs.ToSharedRef());

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);
			Tabs->FreezeLiveTab();

			TEST_REQUIRE_FALSE(TEXT("No run carries an insert origin before a rerun is asked for"), FModularTestRunTabsTestAccessor::HasPendingInsertOrigin(*Tabs));

			FModularTestRunTabsTestAccessor::ClickRerun(*Tabs, 0);

			TEST_REQUIRE_EQUAL_INT(TEXT("The rerun minted its own tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_ASSERT_TRUE(TEXT("The rerun's dispatch runs with the source tab armed as the insert origin"), bOriginArmedDuringDispatch);
			TEST_ASSERT_FALSE(TEXT("The one-shot origin is released by the dispatch it belongs to, so no later run can claim it"), FModularTestRunTabsTestAccessor::HasPendingInsertOrigin(*Tabs));
			TEST_ASSERT_TRUE(TEXT("The rerun's tab opens in the stack its source tab lives in"), FModularTestRunTabsTestAccessor::DoRunTabsShareAStack(*Tabs, 0, 1));
		});

		It(TEXT("Widget_RunTabs_RerunRebroadcastsTheExactManifest"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			ModularTestRunnerUICore::FRunManifest CapturedManifest;
			FModularTestRunTabConfig CapturedConfig;
			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				]
				.OnRerunRequested(SModularTestRunTabs::FOnRerunRequested::CreateLambda([&CapturedManifest, &CapturedConfig](const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config)
				{
					CapturedManifest = Manifest;
					CapturedConfig = Config;
				}));

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			for (int32 TestIndex = 0; TestIndex < 2; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}

			FModularTestRunTabConfig Config;
			Config.CheckedTestCount = 2;
			Config.RunCount = 3;
			Tabs->AddRunTab(Config, Manifest);

			TEST_ASSERT_TRUE(TEXT("A live tab cannot re-dispatch on top of its own run"), FModularTestRunTabsTestAccessor::GetRerunVisibility(*Tabs, 0) == EVisibility::Collapsed);

			Tabs->FreezeLiveTab();
			TEST_ASSERT_TRUE(TEXT("A frozen tab offers its run again"), FModularTestRunTabsTestAccessor::GetRerunVisibility(*Tabs, 0) == EVisibility::Visible);

			FModularTestRunTabsTestAccessor::ClickRerun(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The rebroadcast manifest carries the exact row set"), CapturedManifest.Rows.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The rebroadcast keys match the source run"), CapturedManifest.Rows[0].BroadcastKey, Manifest.Rows[0].BroadcastKey);
			TEST_ASSERT_EQUAL_INT(TEXT("The source config rides along"), CapturedConfig.RunCount, 3);
		});

		It(TEXT("Widget_RunTabs_RerunFailedCarriesOnlyTheFailures"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			ModularTestRunnerUICore::FRunManifest CapturedManifest;
			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				]
				.OnRerunRequested(SModularTestRunTabs::FOnRerunRequested::CreateLambda([&CapturedManifest](const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config)
				{
					CapturedManifest = Manifest;
				}));

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));

			for (int32 TestIndex = 0; TestIndex < 3; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}

			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteTeardown"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test1");
			FailState.Status = EAutomationState::Fail;
			Tabs->RouteTestState(FailState);

			Tabs->FreezeLiveTab();
			TEST_ASSERT_TRUE(TEXT("A frozen tab with failures offers them again"), FModularTestRunTabsTestAccessor::GetRerunFailedVisibility(*Tabs, 0) == EVisibility::Visible);

			FModularTestRunTabsTestAccessor::ClickRerunFailed(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The subset carries the failed test and its suite's lifecycle pair alone"), CapturedManifest.Rows.Num(), 3);

			const bool bCarriesFailure = CapturedManifest.Rows.ContainsByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.DisplayName == TEXT("Test1"); });
			const bool bCarriesPass = CapturedManifest.Rows.ContainsByPredicate([](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.DisplayName == TEXT("Test0"); });
			TEST_ASSERT_TRUE(TEXT("The failed test rides the subset"), bCarriesFailure);
			TEST_ASSERT_FALSE(TEXT("Passing tests stay out of the subset"), bCarriesPass);
		});

		It(TEXT("Widget_RunTabs_SearchFiltersTheTreeByName"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			const TCHAR* TestNames[] = { TEXT("FailingTest"), TEXT("WarningTest"), TEXT("PassingTest") };
			for (const TCHAR* TestName : TestNames)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.%ls"), TestName);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = TestName;
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			FModularTestRunTabsTestAccessor::SetTreeSearchText(*Tabs, 0, TEXT("failing"));

			const TArray<FString> MatchedRows = FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The search keeps only name matches, case-blind"), MatchedRows.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The match is the searched row"), MatchedRows[0], TEXT("FailingTest"));

			FModularTestRunTabsTestAccessor::SetTreeSearchText(*Tabs, 0, FString());
			TEST_ASSERT_EQUAL_INT(TEXT("Clearing the search restores the full manifest"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);
		});

		It(TEXT("Widget_RunTabs_DurationSortRanksSlowestFirst"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));

			const double Durations[] = { 1.0, 5.0, 3.0 };
			for (int32 TestIndex = 0; TestIndex < 3; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			for (int32 TestIndex = 0; TestIndex < 3; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunTestState Completion;
				Completion.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				Completion.Status = EAutomationState::Success;
				Completion.DurationSeconds = Durations[TestIndex];
				Tabs->RouteTestState(Completion);
			}

			FModularTestRunTabsTestAccessor::ToggleSortByDuration(*Tabs, 0, true);

			const TArray<FString> RankedRows = FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("Every row survives the sort"), RankedRows.Num(), 4);
			TEST_ASSERT_EQUAL_STRING(TEXT("Setup keeps the top edge"), RankedRows[0], TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The slowest test leads"), RankedRows[1], TEXT("Test1"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The middle duration follows"), RankedRows[2], TEXT("Test2"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The fastest test closes"), RankedRows[3], TEXT("Test0"));

			FModularTestRunTabsTestAccessor::ToggleSortByDuration(*Tabs, 0, false);
			TEST_ASSERT_EQUAL_STRING(TEXT("Toggling off restores manifest order"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0)[1], TEXT("Test0"));
		});

		It(TEXT("Widget_RunTabs_LensRebuildKeepsUserCollapsedGroups"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			const TCHAR* SuiteNames[] = { TEXT("SuiteA"), TEXT("SuiteB") };
			for (const TCHAR* SuiteName : SuiteNames)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.%ls.SoleTest"), SuiteName);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = TEXT("SoleTest");
				TestRow.SuiteDisplayName = SuiteName;
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			// Fold the original before the lens so the spotlight's expand below genuinely flips it.
			FModularTestRunTabsTestAccessor::SetFilteredGroupExpansion(*Tabs, 0, 0, false);

			FModularTestRunTabsTestAccessor::ToggleSortByDuration(*Tabs, 0, true);
			TEST_REQUIRE_TRUE(TEXT("The lens opens its groups"), FModularTestRunTabsTestAccessor::IsFilteredGroupExpanded(*Tabs, 0, 0));

			FModularTestRunTabsTestAccessor::SetFilteredGroupExpansion(*Tabs, 0, 0, false);

			// The spotlight follows the run through the ORIGINAL groups; it must not wipe the lens collapse memory.
			FModularTestLiveStatus Spotlight;
			Spotlight.bRunning = true;
			Spotlight.RunStartSeconds = 1000.0;
			Spotlight.CurrentTestPath = TEXT("ModularTest.Plugin.SuiteA.SoleTest");
			Tabs->UpdateLiveProgress(Spotlight);

			ModularTestRunnerUICore::FRunTestState Completion;
			Completion.BroadcastKey = TEXT("ModularTest.Plugin.SuiteB.SoleTest");
			Completion.Status = EAutomationState::Success;
			Completion.DurationSeconds = 2.0;
			Tabs->RouteTestState(Completion);

			TEST_ASSERT_FALSE(TEXT("A completion-driven re-rank keeps the group the user collapsed"), FModularTestRunTabsTestAccessor::IsFilteredGroupExpanded(*Tabs, 0, 0));
			TEST_ASSERT_TRUE(TEXT("Untouched groups stay open"), FModularTestRunTabsTestAccessor::IsFilteredGroupExpanded(*Tabs, 0, 1));
		});

		It(TEXT("Widget_RunTabs_ReclassifyCountsLifecycleWork"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			const auto MakeLifecycleManifest = []() -> ModularTestRunnerUICore::FRunManifest
			{
				ModularTestRunnerUICore::FRunManifest Manifest;
				Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));
				Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
				Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteTeardown"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown));

				return Manifest;
			};

			const auto Complete = [&Tabs](const TCHAR* Key, EAutomationState Status)
			{
				ModularTestRunnerUICore::FRunTestState Completion;
				Completion.BroadcastKey = Key;
				Completion.Status = Status;
				Tabs->RouteTestState(Completion);
			};

			FModularTestPhaseEvent CancelledBoundary;
			CancelledBoundary.Type = EModularTestPhaseEventType::RunCompleted;
			CancelledBoundary.Outcome = EModularTestPhaseOutcome::Cancelled;
			CancelledBoundary.DurationSeconds = 12.0;

			// A cancel that interrupts the suite teardown cancelled real work; the tests alone do not make a run.
			Tabs->AddRunTab(MakeRunTabConfig(), MakeLifecycleManifest());
			Complete(TEXT("ModularTest.Plugin.Suite.SuiteSetup"), EAutomationState::Success);
			Complete(TEXT("ModularTest.Plugin.Suite.SoleTest"), EAutomationState::Success);
			Tabs->RoutePhaseEvent(CancelledBoundary);

			TEST_ASSERT_EQUAL_STRING(TEXT("An unfinished teardown keeps the honest cancelled stamp"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(*Tabs, 0).ToString(), TEXT("Run cancelled"));

			// A failed teardown is a failed run even when every test passed.
			Tabs->AddRunTab(MakeRunTabConfig(), MakeLifecycleManifest());
			Complete(TEXT("ModularTest.Plugin.Suite.SuiteSetup"), EAutomationState::Success);
			Complete(TEXT("ModularTest.Plugin.Suite.SoleTest"), EAutomationState::Success);
			Complete(TEXT("ModularTest.Plugin.Suite.SuiteTeardown"), EAutomationState::Fail);
			Tabs->RoutePhaseEvent(CancelledBoundary);

			TEST_ASSERT_EQUAL_STRING(TEXT("The reclassified outcome reads lifecycle failures too"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(*Tabs, 1).ToString(), TEXT("Run FAILED"));
		});

		It(TEXT("Widget_RunTabs_TriageBannerCountsLifecycleProblems"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SuiteSetup"), ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup));
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState SetupFailure;
			SetupFailure.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SuiteSetup");
			SetupFailure.Status = EAutomationState::Fail;
			Tabs->RouteTestState(SetupFailure);

			ModularTestRunnerUICore::FRunTestState TestSkip;
			TestSkip.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SoleTest");
			TestSkip.Status = EAutomationState::Skipped;
			Tabs->RouteTestState(TestSkip);

			// The problems filter surfaces the failed setup row, so the banner must count it too.
			TEST_ASSERT_EQUAL_STRING(TEXT("The banner counts every row the triage lens shows"), FModularTestRunTabsTestAccessor::GetTriageBannerText(*Tabs, 0).ToString(), TEXT("Showing failures and warnings only (1 of 2 rows)"));
		});

		It(TEXT("Widget_RunTabs_CancelledBoundaryAfterAllChecksReclassifies"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			// No live snapshot on purpose: the poll can be a whole period stale when the boundary lands.
			ModularTestRunnerUICore::FRunTestState Completion;
			Completion.BroadcastKey = TEXT("ModularTest.Plugin.Suite.SoleTest");
			Completion.Status = EAutomationState::Success;
			Tabs->RouteTestState(Completion);

			// A cancel boundary landing after the last completion cancelled nothing; the tally is the honest outcome.
			FModularTestPhaseEvent CancelledBoundary;
			CancelledBoundary.Type = EModularTestPhaseEventType::RunCompleted;
			CancelledBoundary.Outcome = EModularTestPhaseOutcome::Cancelled;
			CancelledBoundary.DurationSeconds = 12.0;
			Tabs->RoutePhaseEvent(CancelledBoundary);

			TEST_ASSERT_EQUAL_STRING(TEXT("A run whose every check landed reads from its results, not the teardown"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeText(*Tabs, 0).ToString(), TEXT("Run complete"));
		});

		It(TEXT("Widget_RunTabs_FirstFailureEngagesFailureTriage"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			for (int32 TestIndex = 0; TestIndex < 3; ++TestIndex)
			{
				ModularTestRunnerUICore::FRunManifestRow TestRow;
				TestRow.BroadcastKey = FString::Printf(TEXT("ModularTest.Plugin.Suite.Test%d"), TestIndex);
				TestRow.RegisteredPath = TestRow.BroadcastKey;
				TestRow.DisplayName = FString::Printf(TEXT("Test%d"), TestIndex);
				TestRow.SuiteDisplayName = TEXT("Suite");
				TestRow.PluginName = TEXT("Plugin");
				Manifest.Rows.Add(TestRow);
			}
			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			ModularTestRunnerUICore::FRunTestState PassState;
			PassState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test0");
			PassState.Status = EAutomationState::Success;
			Tabs->RouteTestState(PassState);

			TEST_REQUIRE_EQUAL_INT(TEXT("A clean run keeps the full manifest in view"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test1");
			FailState.Status = EAutomationState::Fail;
			Tabs->RouteTestState(FailState);

			const TArray<FString> TriageRows = FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The first failure flips the tree to failure triage"), TriageRows.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The triage view holds the failure"), TriageRows[0], TEXT("Test1"));

			// A user opting back to the full view has decided; later failures must not fight that.
			FModularTestRunTabsTestAccessor::ToggleProblemsOnly(*Tabs, 0, false);
			TEST_REQUIRE_EQUAL_INT(TEXT("Opting out restores the full manifest"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);

			ModularTestRunnerUICore::FRunTestState SecondFail;
			SecondFail.BroadcastKey = TEXT("ModularTest.Plugin.Suite.Test2");
			SecondFail.Status = EAutomationState::Fail;
			Tabs->RouteTestState(SecondFail);

			TEST_ASSERT_EQUAL_INT(TEXT("Later failures respect the opt-out"), FModularTestRunTabsTestAccessor::GetFilteredManifestRowNames(*Tabs, 0).Num(), 3);
		});

		It(TEXT("Widget_RunTabs_AcceptWhileLiveQueuesInsteadOfRefusing"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			const TSharedPtr<FTestCaseItem> Leaf = MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>());
			Suite->AddChild(Leaf);

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			int32 DispatchCount = 0;
			ViewModel->OnRunDispatched.AddLambda([&DispatchCount](const ModularTestRunnerUICore::FRunManifest&) { ++DispatchCount; });

			int32 QueuedId = INDEX_NONE;
			ViewModel->OnRunQueued.AddLambda([&QueuedId](const ModularTestRunnerUICore::FRunManifest& Queued) { QueuedId = Queued.QueueId; });

			// The live run's tree state must survive the enqueue; only the later dispatch resets it.
			Leaf->SetStatus(EAutomationState::Success);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			FModularTestRunnerWindowTestAccessor::HandleRunConfigAccepted(*Runner);

			TEST_ASSERT_EQUAL_INT(TEXT("An accept during a live run parks in the queue"), ViewModel->GetQueuedRunCount(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Nothing dispatches until the live run releases the gate"), DispatchCount, 0);
			TEST_ASSERT_TRUE(TEXT("The enqueue leaves the live run's results alone"), Leaf->GetStatus() == EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("The parked manifest carries the identity its dispatch answers to"), QueuedId != INDEX_NONE);
		});

		It(TEXT("Widget_RunTabs_DispatchUpgradesItsQueuedTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Manifest.QueueId = 7;

			Tabs->AddQueuedTab(MakeRunTabConfig(), Manifest);
			TEST_REQUIRE_TRUE(TEXT("The parked tab starts queued"), FModularTestRunTabsTestAccessor::IsRunTabQueued(*Tabs, 0));
			TEST_REQUIRE_FALSE(TEXT("The parked tab waits behind the Tests tab"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));

			Tabs->AddRunTab(MakeRunTabConfig(), Manifest);

			TEST_ASSERT_EQUAL_INT(TEXT("The dispatch upgrades its queued tab instead of minting a twin"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_FALSE(TEXT("The upgraded tab is no longer queued"), FModularTestRunTabsTestAccessor::IsRunTabQueued(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The upgraded tab owns the live run"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_FALSE(TEXT("The queued header gives way to the run header"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("Queued")));
			TEST_ASSERT_TRUE(TEXT("The upgraded tab takes the front so the run it answers to is on screen"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));
			TEST_ASSERT_FALSE(TEXT("The Tests tab hands the front to the upgraded run"), FModularTestRunTabsTestAccessor::IsTestsTabForeground(*Tabs));
		});

		It(TEXT("Widget_RunTabs_AcceptWhileLiveMintsAQueuedTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			FModularTestRunnerWindowTestAccessor::HandleRunConfigAccepted(*Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_REQUIRE_EQUAL_INT(TEXT("The parked run surfaces as a tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_TRUE(TEXT("The new tab is queued, not live"), FModularTestRunTabsTestAccessor::IsRunTabQueued(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("A queued tab shows its place in line"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("Queued")));
		});

		It(TEXT("Widget_RunTabs_ClosingAQueuedTabDequeuesIt"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			FModularTestRunnerWindowTestAccessor::HandleRunConfigAccepted(*Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The accept parked one run"), ViewModel->GetQueuedRunCount(), 1);
			TEST_REQUIRE_EQUAL_INT(TEXT("The parked run surfaces as a tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);

			TEST_ASSERT_EQUAL_INT(TEXT("Closing the queued tab removes it from the strip"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Closing the queued tab pulls its run out of the line"), ViewModel->GetQueuedRunCount(), 0);
		});

		It(TEXT("Widget_RunConfig_PopupQueuesWhileARunIsLive"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			FModularTestRunnerWindowTestAccessor::OpenRunConfigDialog(*Runner);

			const TSharedPtr<SModularTestRunConfigDialog> Dialog = FindRunConfigDialog(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The run config popup opens while a run is live"), Dialog.IsValid());

			TEST_ASSERT_EQUAL_STRING(TEXT("The accept button offers to queue behind the live run"), FModularTestRunConfigDialogTestAccessor::GetRunButtonText(*Dialog).ToString(), TEXT("Queue 1 test"));
			TEST_ASSERT_TRUE(TEXT("Queueing stays enabled while a run is live"), FModularTestRunConfigDialogTestAccessor::IsRunEnabled(*Dialog));

			// A stop is in flight; queueing another run must not repaint the cancel away.
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0));
			FModularTestRunnerWindowTestAccessor::SetCancelRequested(*Runner, true);

			FModularTestRunConfigDialogTestAccessor::OnClickRun(*Dialog);

			TEST_ASSERT_EQUAL_INT(TEXT("The accept parked the run behind the live one"), ViewModel->GetQueuedRunCount(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The live run's cancel stays painted through the enqueue"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString(), TEXT("Cancelling..."));
		});

		It(TEXT("Widget_RunTabs_AdvanceWaitsForTheRunBoundary"), [this]()
		{
			// The queued plugin name resolves to nothing, so the advance exercises the real dispatch path and refuses harmlessly.
			AddExpectedError(TEXT("No TestConfig found for 'NoSuchQueuePlugin'"), -1);

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			ModularTestRunnerUICore::FRunManifest QueuedManifest;
			QueuedManifest.Rows.Add(MakeManifestRow(TEXT("NoSuchQueuePlugin"), TEXT("Suite"), TEXT("SoleTest")));
			QueuedManifest.RunCount = 1;
			FModularTestRunnerWindowTestAccessor::QueueRunForTest(*ViewModel, QueuedManifest);

			FModularTestRunnerWindowTestAccessor::DriveViewModelBeforeAllTests(*ViewModel);
			FModularTestRunnerWindowTestAccessor::DriveViewModelAfterAllTests(*ViewModel);

			// The finishing run still owes its deferred teardown report at the gate release; only its boundary frees the queue.
			TEST_ASSERT_EQUAL_INT(TEXT("The gate release alone leaves the queue parked"), ViewModel->GetQueuedRunCount(), 1);

			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			FModularTestRunnerWindowTestAccessor::DriveViewModelPhaseEvent(*ViewModel, RunCompleted);

			TEST_ASSERT_EQUAL_INT(TEXT("The boundary schedules the advance instead of dispatching inside its own broadcast"), ViewModel->GetQueuedRunCount(), 1);

			FModularTestRunnerWindowTestAccessor::DriveViewModelQueueAdvanceTick(*ViewModel);

			TEST_ASSERT_EQUAL_INT(TEXT("The deferred advance drains the queue"), ViewModel->GetQueuedRunCount(), 0);
		});

		It(TEXT("Widget_RunTabs_QueuedTabNeverTakesTheForeground"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest LiveManifest;
			LiveManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteA"), TEXT("SoleTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), LiveManifest);
			TEST_REQUIRE_TRUE(TEXT("The dispatched run takes the front on arrival"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));

			ModularTestRunnerUICore::FRunManifest FirstQueuedManifest;
			FirstQueuedManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteB"), TEXT("SoleTest")));
			FirstQueuedManifest.QueueId = 21;
			Tabs->AddQueuedTab(MakeRunTabConfig(), FirstQueuedManifest);

			TEST_REQUIRE_EQUAL_INT(TEXT("The parked run mints its own tab beside the live one"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_ASSERT_TRUE(TEXT("The parked run owns a dock tab"), FModularTestRunTabsTestAccessor::HasDockTab(*Tabs, 1));
			TEST_ASSERT_FALSE(TEXT("A parked run never takes the screen from the run that is reporting"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 1));
			TEST_ASSERT_EQUAL_INT(TEXT("The live tab keeps the front through the arrival"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 0);

			FModularTestRunTabsTestAccessor::SelectTestsTab(*Tabs);
			TEST_REQUIRE_TRUE(TEXT("The Tests tab holds the front before the next arrival"), FModularTestRunTabsTestAccessor::IsTestsTabForeground(*Tabs));

			ModularTestRunnerUICore::FRunManifest SecondQueuedManifest;
			SecondQueuedManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteC"), TEXT("SoleTest")));
			SecondQueuedManifest.QueueId = 22;
			Tabs->AddQueuedTab(MakeRunTabConfig(), SecondQueuedManifest);

			TEST_REQUIRE_EQUAL_INT(TEXT("The second parked run mints its own tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 3);
			TEST_ASSERT_TRUE(TEXT("A parked run leaves the Tests tab in front too"), FModularTestRunTabsTestAccessor::IsTestsTabForeground(*Tabs));
			TEST_ASSERT_FALSE(TEXT("The second parked run stays unfocused"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 2));
		});

		It(TEXT("Widget_RunTabs_ClosingAQueuedTabRenumbersTheLine"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest FirstManifest;
			FirstManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteA"), TEXT("SoleTest")));
			FirstManifest.QueueId = 11;
			Tabs->AddQueuedTab(MakeRunTabConfig(), FirstManifest);

			ModularTestRunnerUICore::FRunManifest SecondManifest;
			SecondManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteB"), TEXT("SoleTest")));
			SecondManifest.QueueId = 12;
			Tabs->AddQueuedTab(MakeRunTabConfig(), SecondManifest);
			TEST_REQUIRE_TRUE(TEXT("The second arrival takes the second place in line"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 1).ToString().Contains(TEXT("#2")));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);

			TEST_ASSERT_TRUE(TEXT("The survivor moves up when the head of the line closes"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("#1")));
		});

		It(TEXT("Widget_RunTabs_DequeueRenumbersRemainingQueuedLabels"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest LiveManifest;
			LiveManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteA"), TEXT("LiveTest")));
			Tabs->AddRunTab(MakeRunTabConfig(), LiveManifest);

			ModularTestRunnerUICore::FRunManifest FirstQueuedManifest;
			FirstQueuedManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteB"), TEXT("FirstQueuedTest")));
			FirstQueuedManifest.QueueId = 31;
			Tabs->AddQueuedTab(MakeRunTabConfig(), FirstQueuedManifest);

			ModularTestRunnerUICore::FRunManifest SecondQueuedManifest;
			SecondQueuedManifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("SuiteC"), TEXT("SecondQueuedTest")));
			SecondQueuedManifest.QueueId = 32;
			Tabs->AddQueuedTab(MakeRunTabConfig(), SecondQueuedManifest);

			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatched run and both parked runs each own a tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 3);
			TEST_REQUIRE_EQUAL_STRING(TEXT("The dispatched tab's label carries no place in line"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 0), TEXT("LiveTest"));
			TEST_REQUIRE_EQUAL_STRING(TEXT("The first parked tab's label reads first in line"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 1), TEXT("(1) FirstQueuedTest"));
			TEST_REQUIRE_EQUAL_STRING(TEXT("The second parked tab's label reads second in line"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 2), TEXT("(2) SecondQueuedTest"));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 1);

			TEST_REQUIRE_EQUAL_INT(TEXT("Closing the head of the line drops its entry"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The surviving parked tab's label moves up to first in line"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 1), TEXT("(1) SecondQueuedTest"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A dequeue leaves the dispatched tab's label alone"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 0), TEXT("LiveTest"));
		});

		It(TEXT("Widget_RunTabs_QueuedTabShowsNoClock"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));
			Manifest.QueueId = 3;
			Tabs->AddQueuedTab(MakeRunTabConfig(), Manifest);

			TEST_ASSERT_TRUE(TEXT("A run that has not started owns no clock"), FModularTestRunTabsTestAccessor::GetRunTabElapsedText(*Tabs, 0).IsEmpty());
		});

		It(TEXT("Widget_RunTabs_RefusedQueuedDispatchFreezesItsTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			// The queued plugin name resolves to nothing, so the advance exercises the real dispatch path and refuses harmlessly.
			AddExpectedError(TEXT("No TestConfig found for 'NoSuchQueuePlugin'"), -1);

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest QueuedManifest;
			QueuedManifest.Rows.Add(MakeManifestRow(TEXT("NoSuchQueuePlugin"), TEXT("Suite"), TEXT("SoleTest")));
			QueuedManifest.RunCount = 1;
			QueuedManifest.QueueId = 9;

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			Tabs->AddQueuedTab(MakeRunTabConfig(), QueuedManifest);
			FModularTestRunnerWindowTestAccessor::QueueRunForTest(*ViewModel, QueuedManifest);

			FModularTestRunnerWindowTestAccessor::DriveViewModelBeforeAllTests(*ViewModel);
			FModularTestRunnerWindowTestAccessor::DriveViewModelAfterAllTests(*ViewModel);

			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			FModularTestRunnerWindowTestAccessor::DriveViewModelPhaseEvent(*ViewModel, RunCompleted);
			FModularTestRunnerWindowTestAccessor::DriveViewModelQueueAdvanceTick(*ViewModel);

			TEST_ASSERT_EQUAL_INT(TEXT("The refused run leaves the queue"), ViewModel->GetQueuedRunCount(), 0);
			TEST_ASSERT_FALSE(TEXT("The refused tab is no longer waiting in line"), FModularTestRunTabsTestAccessor::IsRunTabQueued(*Tabs, 0));
			TEST_ASSERT_FALSE(TEXT("The refused tab never went live"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The refused tab says it never started"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 0).ToString().Contains(TEXT("Did not start")));
		});

		It(TEXT("Widget_RunTabs_RunGateReleaseDispatchesTheNextQueuedRun"), [this]()
		{
			// The queued plugin name resolves to nothing, so the advance exercises the real dispatch path and refuses harmlessly.
			AddExpectedError(TEXT("No TestConfig found for 'NoSuchQueuePlugin'"), -1);

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();

			ModularTestRunnerUICore::FRunManifest QueuedManifest;
			QueuedManifest.Rows.Add(MakeManifestRow(TEXT("NoSuchQueuePlugin"), TEXT("Suite"), TEXT("SoleTest")));
			QueuedManifest.RunCount = 1;
			FModularTestRunnerWindowTestAccessor::QueueRunForTest(*ViewModel, QueuedManifest);
			TEST_REQUIRE_EQUAL_INT(TEXT("The synthetic run is parked"), ViewModel->GetQueuedRunCount(), 1);

			int32 RunStateChanges = 0;
			ViewModel->OnRunStateChanged.AddLambda([&RunStateChanges]() { ++RunStateChanges; });

			FModularTestRunnerWindowTestAccessor::DriveViewModelBeforeAllTests(*ViewModel);
			FModularTestRunnerWindowTestAccessor::DriveViewModelAfterAllTests(*ViewModel);

			FModularTestPhaseEvent RunCompleted;
			RunCompleted.Type = EModularTestPhaseEventType::RunCompleted;
			RunCompleted.Outcome = EModularTestPhaseOutcome::Completed;
			FModularTestRunnerWindowTestAccessor::DriveViewModelPhaseEvent(*ViewModel, RunCompleted);
			FModularTestRunnerWindowTestAccessor::DriveViewModelQueueAdvanceTick(*ViewModel);

			TEST_ASSERT_EQUAL_INT(TEXT("The run-gate release drains the queue"), ViewModel->GetQueuedRunCount(), 0);
			TEST_ASSERT_TRUE(TEXT("The queued manifest reached the dispatch path"), RunStateChanges >= 1);
			TEST_ASSERT_FALSE(TEXT("A refused queued dispatch releases the run gate"), ViewModel->IsRunning());
		});

		It(TEXT("Widget_RunTabs_RefusedDispatchLeavesNoTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			TEST_REQUIRE_FALSE(TEXT("Nothing is checked, so the accept's dispatch will refuse"), ViewModel->CanRun());

			FModularTestRunnerWindowTestAccessor::HandleRunConfigAccepted(*Runner);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_ASSERT_EQUAL_INT(TEXT("A refused dispatch leaves no tab behind"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 0);
		});

		It(TEXT("Widget_RunTabs_ExternalRunCreatesNoTab"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RunTest"), 12.0, 0.0));

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());

			TEST_ASSERT_TRUE(TEXT("A run this window never started still pins the status row"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);
			TEST_ASSERT_EQUAL_INT(TEXT("A run this window never started opens no tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 0);
		});

		It(TEXT("Widget_RunTabs_LiveProgressRoutesToTheLiveTabAndFreezesOnCompletion"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedPtr<FSuiteItem> Suite = AttachFixtureSuite(ViewModel);
			TEST_REQUIRE_TRUE(TEXT("The fixture viewmodel exposes a registry root to host the tree under"), Suite.IsValid());

			Suite->AddChild(MakeTestLeaf(GetDefault<UModularTestRunnerUISmokeTest>()));

			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			// The staged flag emulates a dispatched run's pending state; the broadcast is what creates the tab.
			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			ViewModel->OnRunDispatched.Broadcast(ModularTestRunnerUICore::FRunManifest());

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_EQUAL_INT(TEXT("The dispatch broadcast created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_REQUIRE_TRUE(TEXT("The created tab is live"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, FModularTestLiveStatus());
			TEST_ASSERT_TRUE(TEXT("An idle snapshot while the run has not started reporting leaves the tab live, because the dispatch can lag the accept"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			const FModularTestLiveStatus RunningStatus = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, RunningStatus);
			TEST_ASSERT_EQUAL_STRING(TEXT("A running snapshot lands its counts and phase on the live tab"), FModularTestRunTabsTestAccessor::GetRunTabProgressText(*Tabs, 0).ToString(), TEXT("2 / 12 tests - RunTest"));

			// A dropped executor reports no run clock at all, which is a test re-registering the framework mid-run
			// rather than this run ending, so a clockless idle snapshot must not retire the tab.
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, FModularTestLiveStatus());
			TEST_ASSERT_TRUE(TEXT("A status with no run clock leaves the tab live, because the executor was dropped mid-run"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			// The viewmodel flag stays staged, so only the reported run going idle can be what freezes the tab here.
			FModularTestLiveStatus FinishedStatus;
			FinishedStatus.RunStartSeconds = RunningStatus.RunStartSeconds;
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, FinishedStatus);

			TEST_ASSERT_FALSE(TEXT("An idle snapshot freezes a tab whose run already reported, even while the viewmodel flag lags"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The frozen tab drops its progress line"), FModularTestRunTabsTestAccessor::GetRunTabProgressVisibility(*Tabs, 0) == EVisibility::Collapsed);
			TEST_ASSERT_EQUAL_INT(TEXT("The frozen tab still holds the counts its run reported"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 0), 2);
			TEST_ASSERT_TRUE(TEXT("A frozen tab can close"), FModularTestRunTabsTestAccessor::CanCloseRunTab(*Tabs, 0));

			ViewModel->OnRunDispatched.Broadcast(ModularTestRunnerUICore::FRunManifest());
			TEST_REQUIRE_EQUAL_INT(TEXT("A second dispatch broadcast staged the follow-up tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_REQUIRE_TRUE(TEXT("The follow-up tab is live and its run never reported"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 1));

			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, false);
			FModularTestRunnerWindowTestAccessor::ApplyLiveStatusSnapshot(*Runner, FModularTestLiveStatus());

			TEST_ASSERT_FALSE(TEXT("An idle snapshot with no viewmodel run freezes a tab whose run never reported"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 1));
		});

		It(TEXT("Widget_RunTabs_SecondRunFreezesTheFirst"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The first run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			Tabs->UpdateLiveProgress(MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0));
			TEST_ASSERT_EQUAL_STRING(TEXT("Pushed progress lands on the live tab"), FModularTestRunTabsTestAccessor::GetRunTabProgressText(*Tabs, 0).ToString(), TEXT("2 / 12 tests - RunTest"));

			FModularTestRunTabConfig PassesConfig = MakeRunTabConfig();
			PassesConfig.RunCount = 3;
			Tabs->AddRunTab(PassesConfig);

			TEST_REQUIRE_EQUAL_INT(TEXT("The second run accumulates a second tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);
			TEST_ASSERT_FALSE(TEXT("Only the newest tab can be live, so a new run freezes its predecessor"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The new tab is the live one"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 1));
			TEST_ASSERT_EQUAL_INT(TEXT("The new tab takes the foreground"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The frozen tab keeps the counts its run reported"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 0), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The second tab takes the next run ordinal"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 1), TEXT("Run 2"));
			TEST_ASSERT_TRUE(TEXT("A multi-pass config is named on the header"), FModularTestRunTabsTestAccessor::GetRunTabHeaderText(*Tabs, 1).ToString().Contains(TEXT("1 test, 3 passes - InProcess")));

			FModularTestLiveStatus SecondProgress = MakeRunningStatus(TEXT("SuiteSetup"), 5.0, 900.0);
			SecondProgress.CompletedTests = 7;
			Tabs->UpdateLiveProgress(SecondProgress);

			TEST_ASSERT_EQUAL_STRING(TEXT("New progress lands on the new live tab, against the pass it reports"), FModularTestRunTabsTestAccessor::GetRunTabProgressText(*Tabs, 1).ToString(), TEXT("pass 1/3 - 7 / 12 tests - SuiteSetup"));
			TEST_ASSERT_EQUAL_INT(TEXT("The new run's progress never mutates the frozen tab"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 0), 2);

			Tabs->FreezeLiveTab();
			TEST_REQUIRE_FALSE(TEXT("The explicit freeze lands on the live tab"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 1));

			FModularTestLiveStatus OrphanProgress = MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0);
			OrphanProgress.CompletedTests = 9;
			Tabs->UpdateLiveProgress(OrphanProgress);

			TEST_ASSERT_EQUAL_INT(TEXT("Progress with no live tab is dropped, never misrouted to a frozen one"), FModularTestRunTabsTestAccessor::GetRunTabCompletedTests(*Tabs, 1), 7);
		});

		It(TEXT("Widget_RunTabs_LiveTabRefusesCloseUntilFrozen"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			// The runner can refuse a dispatch async with nothing ever reported; such a tab must stay dismissable by hand.
			TEST_ASSERT_TRUE(TEXT("A live tab whose run has not reported can close"), FModularTestRunTabsTestAccessor::CanCloseRunTab(*Tabs, 0));

			Tabs->UpdateLiveProgress(MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0));

			TEST_ASSERT_FALSE(TEXT("A live tab with a reporting run cannot close"), FModularTestRunTabsTestAccessor::CanCloseRunTab(*Tabs, 0));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The close click on a reporting live tab is refused"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			Tabs->FreezeLiveTab();
			TEST_REQUIRE_TRUE(TEXT("The frozen tab reports closable"), FModularTestRunTabsTestAccessor::CanCloseRunTab(*Tabs, 0));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Closing a frozen tab releases its snapshot"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 0);
			TEST_ASSERT_TRUE(TEXT("The Tests tab takes the front back when the last run tab closes"), FModularTestRunTabsTestAccessor::IsTestsTabForeground(*Tabs));
		});

		It(TEXT("Widget_RunTabs_LiveTabRefusesDockClose"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];
			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_REQUIRE_TRUE(TEXT("The dock offers the close affordance while the run has not reported"), FModularTestRunTabsTestAccessor::IsRunTabDockClosable(*Tabs, 0));

			Tabs->UpdateLiveProgress(MakeRunningStatus(TEXT("RunTest"), 5.0, 0.0));

			TEST_ASSERT_FALSE(TEXT("The dock's own close gate consults the run and refuses a reporting tab"), FModularTestRunTabsTestAccessor::IsRunTabDockClosable(*Tabs, 0));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);

			TEST_REQUIRE_EQUAL_INT(TEXT("A reporting run survives a dock close request"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_TRUE(TEXT("The refused request leaves the run its dock tab"), FModularTestRunTabsTestAccessor::HasDockTab(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("The refused request leaves the reporting run in front"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));

			Tabs->FreezeLiveTab();

			TEST_ASSERT_TRUE(TEXT("The dock's close gate reopens once the run stops reporting"), FModularTestRunTabsTestAccessor::IsRunTabDockClosable(*Tabs, 0));
		});

		It(TEXT("Widget_RunTabs_CloseKeepsTheActiveTabSelected"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			Tabs->FreezeLiveTab();
			Tabs->AddRunTab(MakeRunTabConfig());
			Tabs->FreezeLiveTab();
			Tabs->AddRunTab(MakeRunTabConfig());
			Tabs->FreezeLiveTab();

			TEST_REQUIRE_EQUAL_INT(TEXT("Three frozen tabs accumulated"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 3);
			TEST_REQUIRE_EQUAL_INT(TEXT("The newest tab holds the foreground"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 2);

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("The earlier tab closed"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 2);

			TEST_ASSERT_EQUAL_INT(TEXT("Closing an earlier tab keeps the foreground tab in front"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The foreground tab is still the newest run"), FModularTestRunTabsTestAccessor::GetRunTabLabel(*Tabs, 1), TEXT("Run 3"));

			FModularTestRunTabsTestAccessor::ClickCloseRunTab(*Tabs, 1);

			TEST_REQUIRE_EQUAL_INT(TEXT("One tab remains"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Closing the foreground tab hands the front to its neighbour, not back to Tests"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 0);

			FModularTestRunTabsTestAccessor::SelectTestsTab(*Tabs);
			TEST_ASSERT_EQUAL_INT(TEXT("The Tests tab can be reselected"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), INDEX_NONE);

			FModularTestRunTabsTestAccessor::SelectRunTab(*Tabs, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("A remaining tab can be reselected"), FModularTestRunTabsTestAccessor::GetForegroundEntryIndex(*Tabs), 0);
		});

		It(TEXT("Widget_RunTabs_StopShowsOnLiveTabAndRoutes"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			int32 StopRequestCount = 0;

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs)
				.OnStopRunRequested(SModularTestRunTabs::FOnStopRunRequested::CreateLambda([&StopRequestCount]() { ++StopRequestCount; }))
				.TestsContent()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Tests content")))
				];

			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);

			TEST_ASSERT_TRUE(TEXT("The live tab offers Stop"), FModularTestRunTabsTestAccessor::GetStopButtonVisibility(*Tabs, 0) == EVisibility::Visible);

			const FReply StopReply = FModularTestRunTabsTestAccessor::ClickStop(*Tabs);
			TEST_ASSERT_TRUE(TEXT("The Stop click is handled"), StopReply.IsEventHandled());
			TEST_ASSERT_EQUAL_INT(TEXT("Stop routes to the window's cancel delegate"), StopRequestCount, 1);

			Tabs->FreezeLiveTab();
			TEST_ASSERT_TRUE(TEXT("A finished run offers no Stop"), FModularTestRunTabsTestAccessor::GetStopButtonVisibility(*Tabs, 0) == EVisibility::Collapsed);
		});

		It(TEXT("Widget_LiveRunTabCarriesAStatusIconAndStaysMarkedWhenUnselected"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the run tabs"), FSlateApplication::IsInitialized());

			const TSharedRef<SModularTestRunTabs> Tabs = SNew(SModularTestRunTabs);
			FWidgetHost Host(Tabs);

			Tabs->AddRunTab(MakeRunTabConfig());
			TEST_REQUIRE_EQUAL_INT(TEXT("The run created its tab"), FModularTestRunTabsTestAccessor::GetRunTabCount(*Tabs), 1);
			TEST_REQUIRE_TRUE(TEXT("The new tab is the live one"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			TEST_ASSERT_TRUE(TEXT("A live tab wears the in-process glyph, not the not-run glyph of a parked run"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) == ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::InProcess));

			FModularTestRunTabsTestAccessor::SelectTestsTab(*Tabs);

			TEST_REQUIRE_FALSE(TEXT("The tests tab is now the foreground one"), FModularTestRunTabsTestAccessor::IsRunTabForeground(*Tabs, 0));
			TEST_ASSERT_TRUE(TEXT("Switching away keeps the running mark on the live tab"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) == ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::InProcess));

			Tabs->FreezeLiveTab();

			TEST_ASSERT_TRUE(TEXT("A finished tab wears its outcome glyph, not the in-process one"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) != ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::InProcess));
		});

		It(TEXT("Widget_LiveRunTabDoesNotClaimSuccessWhileTestsStillPass"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			ModularTestRunnerUICore::FRunManifest Manifest;
			ModularTestRunnerUICore::FRunManifestRow PassingRow;
			PassingRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.PassingTest");
			PassingRow.DisplayName = TEXT("PassingTest");
			PassingRow.SuiteDisplayName = TEXT("Suite");
			PassingRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(PassingRow);

			ModularTestRunnerUICore::FRunManifestRow LaterRow;
			LaterRow.BroadcastKey = TEXT("ModularTest.Plugin.Suite.LaterTest");
			LaterRow.DisplayName = TEXT("LaterTest");
			LaterRow.SuiteDisplayName = TEXT("Suite");
			LaterRow.PluginName = TEXT("Plugin");
			Manifest.Rows.Add(LaterRow);

			ViewModel->OnRunDispatched.Broadcast(Manifest);

			const TSharedPtr<SModularTestRunTabs> Tabs = FModularTestRunnerWindowTestAccessor::GetRunTabs(*Runner);
			TEST_REQUIRE_TRUE(TEXT("The window hosts the run tabs shell"), Tabs.IsValid());
			TEST_REQUIRE_TRUE(TEXT("The dispatched run owns a live tab"), FModularTestRunTabsTestAccessor::IsRunTabLive(*Tabs, 0));

			ModularTestRunnerUICore::FRunTestState PassState;
			PassState.BroadcastKey = PassingRow.BroadcastKey;
			PassState.Status = EAutomationState::Success;
			ViewModel->OnRunTestStateChanged.Broadcast(PassState);

			// The tally accumulates from the first result, so a tally-driven glyph declares success with tests still queued.
			TEST_ASSERT_TRUE(TEXT("A live tab with passes so far still wears the in-process glyph"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) == ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::InProcess));

			ModularTestRunnerUICore::FRunTestState FailState;
			FailState.BroadcastKey = LaterRow.BroadcastKey;
			FailState.Status = EAutomationState::Fail;
			ViewModel->OnRunTestStateChanged.Broadcast(FailState);

			TEST_ASSERT_TRUE(TEXT("A failure still overrides the in-process glyph mid-run"), FModularTestRunTabsTestAccessor::GetRunTabOutcomeBrush(*Tabs, 0) == ModularTestRunnerUICore::GetTestStatusBrush(EAutomationState::Fail));
		});
	});

	Describe(TEXT("LiveStatusRow"), [this]()
	{
		It(TEXT("Widget_LiveStatusRowCollapsesUntilRunning"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, FModularTestLiveStatus());
			TEST_ASSERT_TRUE(TEXT("An idle snapshot collapses the row instead of leaving a blank strip"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Collapsed);

			// Nothing about this window's own run state changes across the two reads, so only the injected snapshot can drive them.
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 145.0, 900.0));
			TEST_ASSERT_TRUE(TEXT("A running snapshot pins the row"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);

			const FString Headline = FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString();
			TEST_ASSERT_TRUE(TEXT("The pinned headline names the live phase"), Headline.Contains(TEXT("SuiteSetup")));
			TEST_ASSERT_TRUE(TEXT("The pinned headline clocks the phase against its budget"), Headline.Contains(TEXT("/900s")));
		});

		It(TEXT("Widget_LiveStatusBarSwitchesBudgetToRunCount"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			// Count mode reads 2 of 12; each count-mode snapshot below is phase-less or unbudgeted, so drift cannot change its mode or bring a time reading near that fill.
			const float ExpectedRunFill = 2.0f / 12.0f;

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, FModularTestLiveStatus());
			TEST_ASSERT_TRUE(TEXT("An idle snapshot collapses the bar"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Collapsed);

			FModularTestLiveStatus Stale = MakeRunningStatus(TEXT("SuiteSetup"), 450.0, 900.0);
			Stale.PhaseDisplayName.Reset();
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, Stale);

			TEST_ASSERT_TRUE(TEXT("A phase-less snapshot still shows a bar rather than leaving a gap mid-run"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Visible);
			const TOptional<float> StaleFill = FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(*Runner);
			TEST_REQUIRE_TRUE(TEXT("A phase-less snapshot reports a fraction"), StaleFill.IsSet());
			TEST_ASSERT_TRUE(TEXT("A phase-less snapshot counts tests instead of filling from a lingering phase stamp"), FMath::IsNearlyEqual(StaleFill.GetValue(), ExpectedRunFill, 0.01f));

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 450.0, 900.0));
			TEST_ASSERT_TRUE(TEXT("A live phase shows the budget bar"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Visible);

			const TOptional<float> HalfSpent = FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(*Runner);
			TEST_REQUIRE_TRUE(TEXT("A budgeted phase reports a fraction"), HalfSpent.IsSet());
			TEST_ASSERT_TRUE(TEXT("Half the budget elapsed reads as a half-filled bar"), FMath::IsNearlyEqual(HalfSpent.GetValue(), 0.5f, 0.01f));

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RunTest"), 12.0, 0.0));
			TEST_ASSERT_TRUE(TEXT("An unbudgeted phase still shows the bar"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Visible);
			const TOptional<float> UnbudgetedFill = FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(*Runner);
			TEST_REQUIRE_TRUE(TEXT("An unbudgeted phase reports a fraction from the run count"), UnbudgetedFill.IsSet());
			TEST_ASSERT_TRUE(TEXT("An unbudgeted phase counts tests"), FMath::IsNearlyEqual(UnbudgetedFill.GetValue(), ExpectedRunFill, 0.01f));

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 1.0, 900.0));
			TEST_ASSERT_TRUE(TEXT("A fresh suite phase shows the bar from its first second"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Visible);
			const TOptional<float> FreshSuiteFill = FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(*Runner);
			TEST_REQUIRE_TRUE(TEXT("A fresh suite phase reports a fraction"), FreshSuiteFill.IsSet());
			TEST_ASSERT_TRUE(TEXT("A fresh suite phase takes its budget, so the bar reads near empty rather than at the run count"), FreshSuiteFill.GetValue() < ExpectedRunFill);

			FModularTestLiveStatus Uncounted = MakeRunningStatus(TEXT("RunTest"), 145.0, 0.0);
			Uncounted.CompletedTests = 0;
			Uncounted.TotalTests = 0;
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, Uncounted);
			TEST_ASSERT_TRUE(TEXT("A run counting no tests still shows the bar"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetVisibility(*Runner) == EVisibility::Visible);
			TEST_ASSERT_FALSE(TEXT("A run counting no tests leaves the fraction unset so the bar runs as a marquee"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetFraction(*Runner).IsSet());
		});

		It(TEXT("Widget_LiveStatusBudgetColorFlipsPastBudget"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 145.0, 900.0));
			TEST_ASSERT_TRUE(TEXT("A phase inside its budget fills in the ordinary bar color"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetColor(*Runner) == FStyleColors::Primary);

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 1000.0, 900.0));
			TEST_ASSERT_TRUE(TEXT("A phase past its budget fills in the warning color"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetColor(*Runner) == FStyleColors::Warning);

			// Amber has to mean "past a budget", so a bar counting tests keeps the ordinary color however stale its stamp reads.
			FModularTestLiveStatus StaleOverBudget = MakeRunningStatus(TEXT("SuiteSetup"), 1000.0, 900.0);
			StaleOverBudget.PhaseDisplayName.Reset();
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, StaleOverBudget);
			TEST_ASSERT_TRUE(TEXT("A phase-less bar counting tests never borrows the over-budget warning color"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetColor(*Runner) == FStyleColors::Primary);

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RunTest"), 145.0, 0.0));
			TEST_ASSERT_TRUE(TEXT("An unbudgeted test phase counts tests in the ordinary color"), FModularTestRunnerWindowTestAccessor::GetLiveStatusBudgetColor(*Runner) == FStyleColors::Primary);
		});

		It(TEXT("Widget_LiveStatusDetailLineCollapsesWhenEmpty"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			const FModularTestLiveStatus WithoutDetail = MakeRunningStatus(TEXT("SuiteSetup"), 145.0, 900.0);
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, WithoutDetail);
			TEST_ASSERT_TRUE(TEXT("An empty detail leaves no blank second line"), FModularTestRunnerWindowTestAccessor::GetLiveStatusDetailVisibility(*Runner) == EVisibility::Collapsed);

			FModularTestLiveStatus WithDetail = WithoutDetail;
			WithDetail.DetailText = TEXT("server ready 1/1, clients ready 0/2");
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, WithDetail);

			TEST_ASSERT_TRUE(TEXT("A populated detail shows the second line"), FModularTestRunnerWindowTestAccessor::GetLiveStatusDetailVisibility(*Runner) == EVisibility::Visible);
			TEST_ASSERT_EQUAL_STRING(TEXT("The detail line renders the snapshot text verbatim"), FModularTestRunnerWindowTestAccessor::GetLiveStatusDetailText(*Runner).ToString(), TEXT("server ready 1/1, clients ready 0/2"));
		});

		It(TEXT("Widget_LiveStatusHeadlineReadsCancellingOnStop"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("SuiteSetup"), 145.0, 900.0));
			TEST_REQUIRE_TRUE(TEXT("The headline names the phase before the cancel"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString().Contains(TEXT("SuiteSetup")));

			FModularTestRunnerWindowTestAccessor::SetCancelRequested(*Runner, true);
			TEST_ASSERT_EQUAL_STRING(TEXT("A requested cancel replaces the whole headline"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString(), TEXT("Cancelling..."));
			TEST_ASSERT_TRUE(TEXT("The row stays pinned through the cancel so the wait stays visible"), FModularTestRunnerWindowTestAccessor::GetLiveStatusRowVisibility(*Runner) == EVisibility::Visible);
		});

		It(TEXT("Widget_RerunClearsTheCancelRequest"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			// The poll gap: the cancelled run's flag is still set when the frozen tab's Re-run can already fire.
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, MakeRunningStatus(TEXT("RerunTest"), 5.0, 0.0));
			FModularTestRunnerWindowTestAccessor::SetCancelRequested(*Runner, true);
			TEST_REQUIRE_TRUE(TEXT("The stale request still paints as a cancel"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString() == TEXT("Cancelling..."));

			ModularTestRunnerUICore::FRunManifest Manifest;
			Manifest.Rows.Add(MakeManifestRow(TEXT("Plugin"), TEXT("Suite"), TEXT("SoleTest")));

			// Wedged running keeps the harness out of the real dispatcher; the clear must not depend on the outcome.
			FModularTestRunnerWindowTestAccessor::SetViewModelRunning(*Runner, true);
			FModularTestRunnerWindowTestAccessor::HandleRerunRequested(*Runner, Manifest, MakeRunTabConfig());

			TEST_ASSERT_TRUE(TEXT("A rerun repaints the run, not the stale cancel"), FModularTestRunnerWindowTestAccessor::GetLiveStatusHeadline(*Runner).ToString().Contains(TEXT("RerunTest")));
		});

		It(TEXT("Widget_LiveRowMarkerFollowsTheSnapshot"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the runner window"), FSlateApplication::IsInitialized());

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			const TSharedRef<SModularTestRunnerWindow> Runner = SNew(SModularTestRunnerWindow).InjectedViewModel(ViewModel);
			FRunnerWindowHost Host(Runner);

			FModularTestRunnerWindowTestAccessor::PauseLiveStatusPolling(*Runner);

			const FString LiveTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTest");

			// A test-phase age stays far from the threshold because the wall clock moves between injection and read; tier-1 pins own the boundary.
			FModularTestLiveStatus TestPhase = MakeRunningStatus(TEXT("RunTest"), 145.0, 900.0);
			TestPhase.CurrentTestPath = LiveTestPath;
			TestPhase.SuiteDisplayName = TEXT("FixtureSuite");
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, TestPhase);

			TEST_ASSERT_TRUE(TEXT("The running test row shows its marker"), FModularTestRunnerWindowTestAccessor::GetLiveTestRowVisibility(*Runner, LiveTestPath) == EVisibility::Visible);
			TEST_ASSERT_TRUE(TEXT("Every other test row stays unmarked"), FModularTestRunnerWindowTestAccessor::GetLiveTestRowVisibility(*Runner, TEXT("ModularTest.FixturePlugin.FixtureSuite.OtherTest")) == EVisibility::Collapsed);
			TEST_ASSERT_TRUE(TEXT("A test phase leaves the owning suite row unmarked"), FModularTestRunnerWindowTestAccessor::GetLiveSuiteRowVisibility(*Runner, TEXT("FixtureSuite")) == EVisibility::Collapsed);
			TEST_ASSERT_FALSE(TEXT("A test phase well past the threshold clocks the marked row"), FModularTestRunnerWindowTestAccessor::GetLiveRowElapsedText(*Runner).ToString().IsEmpty());

			// This age sits below the threshold on purpose: a suite phase clocks regardless, so the read proves the bypass rather than the threshold.
			FModularTestLiveStatus SuitePhase = MakeRunningStatus(TEXT("SuiteSetup"), 0.5, 900.0);
			SuitePhase.CurrentTestPath = LiveTestPath;
			SuitePhase.SuiteDisplayName = TEXT("FixtureSuite");
			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, SuitePhase);

			TEST_ASSERT_TRUE(TEXT("A suite phase moves the marker onto the suite row"), FModularTestRunnerWindowTestAccessor::GetLiveSuiteRowVisibility(*Runner, TEXT("FixtureSuite")) == EVisibility::Visible);
			TEST_ASSERT_TRUE(TEXT("A suite phase takes the marker off the test row its path still names"), FModularTestRunnerWindowTestAccessor::GetLiveTestRowVisibility(*Runner, LiveTestPath) == EVisibility::Collapsed);
			TEST_ASSERT_FALSE(TEXT("A suite phase clocks its row from the first second, with no threshold to cross"), FModularTestRunnerWindowTestAccessor::GetLiveRowElapsedText(*Runner).ToString().IsEmpty());

			FModularTestRunnerWindowTestAccessor::SetLiveStatusSnapshot(*Runner, FModularTestLiveStatus());

			TEST_ASSERT_TRUE(TEXT("An idle snapshot marks no test row"), FModularTestRunnerWindowTestAccessor::GetLiveTestRowVisibility(*Runner, LiveTestPath) == EVisibility::Collapsed);
			TEST_ASSERT_TRUE(TEXT("An idle snapshot marks no suite row"), FModularTestRunnerWindowTestAccessor::GetLiveSuiteRowVisibility(*Runner, TEXT("FixtureSuite")) == EVisibility::Collapsed);
			TEST_ASSERT_EQUAL_STRING(TEXT("An idle snapshot prints no clock"), FModularTestRunnerWindowTestAccessor::GetLiveRowElapsedText(*Runner).ToString(), TEXT(""));
		});
	});

	Describe(TEXT("WorkerPoolPanel"), [this]()
	{
		It(TEXT("Widget_WorkerPool_RowPerSlotAndSummaryCounts"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("FSlateApplication is initialized before hosting the panel"), FSlateApplication::IsInitialized());

			// An isolated, guid-seeded pool - never the real process-wide singleton - so this spec cannot corrupt, or be corrupted by, real warm workers sharing the bus.
			UE::MTF::E2E::FMTFE2EWarmPool Pool(FGuid::NewGuid());

			const FGuid TopologyGuid = FGuid::NewGuid();
			const FName ServerRole(TEXT("Server"));
			const FName ClientRole(TEXT("Client0"));

			Pool.AdoptAdvertisedWorker(ServerRole, FMessageAddress::NewAddress(), UE::MTF::E2E::EWorkerLifetime::Foreign, TopologyGuid);
			Pool.AdoptAdvertisedWorker(ClientRole, FMessageAddress::NewAddress(), UE::MTF::E2E::EWorkerLifetime::Foreign, TopologyGuid);

			const TSharedRef<SWorkerPoolPanel> Panel = SNew(SWorkerPoolPanel)
				.PoolOverrideForTest(&Pool);
			FWidgetHost Host(Panel);

			// The panel's own 0.5s active timer has not necessarily fired yet under a test clock; call the refresh directly rather than waiting on Slate's timer tick.
			FWorkerPoolPanelTestAccessor::RefreshWorkerPoolPanel(*Panel);

			TEST_ASSERT_EQUAL_INT(TEXT("One row per adopted slot"), FWorkerPoolPanelTestAccessor::GetWorkerPoolRowCount(*Panel), 2);

			const FString SummaryString = FWorkerPoolPanelTestAccessor::GetWorkerPoolSummaryText(*Panel).ToString();
			TEST_ASSERT_TRUE(TEXT("Summary counts the idle client"), SummaryString.Contains(TEXT("1 client(s) idle")));
			TEST_ASSERT_TRUE(TEXT("Summary counts the idle server"), SummaryString.Contains(TEXT("1 server(s) idle")));
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}
