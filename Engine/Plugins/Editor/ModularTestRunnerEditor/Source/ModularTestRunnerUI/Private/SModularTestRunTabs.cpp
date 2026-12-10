// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularTestRunTabs.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestLog.h"
#include "ModularTestRunnerStyle.h"
#include "SWorkerPoolPanel.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "TestItems.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "ModularTestRunTabs"

namespace ModularTestRunTabs::Private
{
	// A hundred-pass soak streams past any readable history, and every append walks the visible rows again.
	constexpr int32 RunLogNodeCap = 20000;
	constexpr int32 RunLogEvictionChunk = 2000;
	constexpr int32 RunLogEntriesPerGroupCap = 256;
	constexpr int32 RunTreeDetailChildrenCap = 8;
	constexpr int32 RunTreePreExpandRowCap = 200;
	constexpr int32 RunTreeDetailTextMaxChars = 160;

	constexpr int32 RowErrorExcerptMaxChars = 120;

	// The executor's deferred teardown report follows its run boundary within a tick or two.
	constexpr double DeferredReportGraceSeconds = 5.0;

	// A floor, not a per-pass cadence: one completion proves the suite work ran; tests owe every pass.
	int32 RequiredCompletionsForRow(const ModularTestRunnerUICore::FRunManifestRow& Row, int32 RunCount)
	{
		return Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::Test ? FMath::Max(1, RunCount) : 1;
	}

	EModularTestRunLogKind ClassifyCompletion(EAutomationState Status, bool bHasWarnings)
	{
		if (Status == EAutomationState::Fail)
		{
			return EModularTestRunLogKind::Fail;
		}

		if (bHasWarnings)
		{
			return EModularTestRunLogKind::Warn;
		}

		return Status == EAutomationState::Skipped ? EModularTestRunLogKind::Skip : EModularTestRunLogKind::Pass;
	}

	// Slowest-first sorts by rank before duration, so a group keeps its lifecycle shape.
	constexpr int32 SortRankSuiteSetup = 0;
	constexpr int32 SortRankTest = 1;
	constexpr int32 SortRankSuiteTeardown = 2;
	constexpr int32 SortRankNotDispatched = 3;

	int32 ManifestRowKindRank(const ModularTestRunnerUICore::FRunManifestRow& Row)
	{
		if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			return SortRankNotDispatched;
		}

		switch (Row.Kind)
		{
		case ModularTestRunnerUICore::ERunManifestRowKind::SuiteSetup:
			return SortRankSuiteSetup;
		case ModularTestRunnerUICore::ERunManifestRowKind::Test:
			return SortRankTest;
		case ModularTestRunnerUICore::ERunManifestRowKind::SuiteTeardown:
			return SortRankSuiteTeardown;
		}

		return SortRankTest;
	}

	// Completed and Failed add nothing the automation completion does not already say, so only the other outcomes read here.
	const TCHAR* DescribePhaseOutcomeDetail(EModularTestPhaseOutcome Outcome)
	{
		if (Outcome == EModularTestPhaseOutcome::TimedOut)
		{
			return TEXT("timed out");
		}

		if (Outcome == EModularTestPhaseOutcome::Cancelled)
		{
			return TEXT("cancelled");
		}

		return Outcome == EModularTestPhaseOutcome::Skipped ? TEXT("skipped") : nullptr;
	}

	constexpr TCHAR SkipMarkerPrefix[] = TEXT("Skipped: ");

	// Mirrors the executor's skip marker convention: appended last, and a cascade from a failed phase types it Warning.
	// The reverse scan keeps a test-authored "Skipped: " line from shadowing the executor's marker.
	FString ExtractSkipReason(const TArray<FTestLogMessage>& Entries)
	{
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			const FTestLogMessage& Entry = Entries[EntryIndex];
			const bool bMarkerType = Entry.Type == EAutomationEventType::Info || Entry.Type == EAutomationEventType::Warning;

			if (bMarkerType && Entry.Text.StartsWith(SkipMarkerPrefix))
			{
				return Entry.Text.Mid(UE_ARRAY_COUNT(SkipMarkerPrefix) - 1);
			}
		}

		return FString();
	}

	FString MakeInlineExcerpt(const FString& Text, int32 MaxChars)
	{
		FString Excerpt = Text;
		Excerpt.ReplaceInline(TEXT("\r"), TEXT(""));
		Excerpt.ReplaceInline(TEXT("\n"), TEXT(" "));

		if (Excerpt.Len() > MaxChars)
		{
			Excerpt = Excerpt.Left(FMath::Max(MaxChars - 3, 0)) + TEXT("...");
		}

		return Excerpt;
	}

	EAutomationState MapOutcomeToStatus(EModularTestPhaseOutcome Outcome)
	{
		switch (Outcome)
		{
		case EModularTestPhaseOutcome::Completed: return EAutomationState::Success;
		case EModularTestPhaseOutcome::Failed: return EAutomationState::Fail;
		case EModularTestPhaseOutcome::TimedOut: return EAutomationState::Fail;
		default: return EAutomationState::Skipped;
		}
	}

	FSlateColor MapOutcomeToColor(EModularTestPhaseOutcome Outcome)
	{
		switch (Outcome)
		{
		case EModularTestPhaseOutcome::Completed: return FStyleColors::AccentGreen;
		case EModularTestPhaseOutcome::Failed: return FStyleColors::Error;
		case EModularTestPhaseOutcome::TimedOut: return FStyleColors::Error;
		case EModularTestPhaseOutcome::Cancelled: return FStyleColors::Warning;
		default: return FSlateColor::UseSubduedForeground();
		}
	}

	// The layout's placeholder record pins one stack, so a document tab inserted against it lands there however the user has since split the area.
	// Returning a live tab instead makes the manager open the new tab in that tab's own stack, keeping every other insert step intact.
	class FOriginStackSearch : public FTabManager::FSearchPreference
	{
	public:
		explicit FOriginStackSearch(const TSharedPtr<SDockTab>& InOriginTab)
			: OriginTab(InOriginTab)
		{
		}

		virtual TSharedPtr<SDockTab> Search(const FTabManager& Manager, FName PlaceholderId, const TSharedRef<SDockTab>& UnmanagedTab) const override
		{
			// A null return degrades to the placeholder stack, and the manager dereferences this chain without checking it.
			if (!OriginTab.IsValid() || !OriginTab->GetParentDockTabStack().IsValid())
			{
				return nullptr;
			}

			return OriginTab;
		}

	private:
		TSharedPtr<SDockTab> OriginTab;
	};

	FText BuildRunTabHeaderText(const FModularTestRunTabConfig& Config)
	{
		const FText CheckedText = FText::FormatOrdered(LOCTEXT("RunTabCheckedTests", "{0} {0}|plural(one=test,other=tests)"), Config.CheckedTestCount);
		const FText BackendText = FText::FromString(LexToString(Config.Backend));

		if (Config.RunCount == 1)
		{
			return FText::FormatOrdered(LOCTEXT("RunTabHeader", "{0} - {1}"), CheckedText, BackendText);
		}

		return FText::FormatOrdered(LOCTEXT("RunTabHeaderWithPasses", "{0}, {1} {1}|plural(one=pass,other=passes) - {2}"), CheckedText, Config.RunCount, BackendText);
	}
}

const FName SModularTestRunTabs::TestsTabId("ModularTestRunnerTests");
const FName SModularTestRunTabs::RunTabPlaceholderId("ModularTestRunnerRun");
const FName SModularTestRunTabs::RunConfigTabId("ModularTestRunnerRunConfig");
const FName SModularTestRunTabs::WorkersTabId("ModularTestRunnerWorkers");

void SModularTestRunTabs::Construct(const FArguments& InArgs)
{
	OnSpawnRunConfigContent = InArgs._OnSpawnRunConfigContent;
	OnStopRunRequested = InArgs._OnStopRunRequested;
	OnDequeueRequested = InArgs._OnDequeueRequested;
	OnRerunRequested = InArgs._OnRerunRequested;
	IsRerunEnabledAttribute = InArgs._IsRerunEnabled;

	// The Tests spawner runs inside RestoreFrom, so its content has to be stored first.
	TestsContentWidget = InArgs._TestsContent.Widget;

	const TSharedPtr<SDockTab> ProvidedOwner = InArgs._OwnerTab;
	if (!ProvidedOwner.IsValid())
	{
		InternalOwnerTab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
	}

	RunAreaTabManager = FGlobalTabmanager::Get()->NewTabManager(ProvidedOwner.IsValid() ? ProvidedOwner.ToSharedRef() : InternalOwnerTab.ToSharedRef());

	RunAreaTabManager->RegisterTabSpawner(TestsTabId, FOnSpawnTab::CreateSP(this, &SModularTestRunTabs::SpawnTestsTab))
		.SetDisplayName(LOCTEXT("TestsTabLabel", "All tests"))
		.SetTooltipText(LOCTEXT("TestsTabTooltip", "Browse, select and run tests"));

	RunAreaTabManager->RegisterTabSpawner(RunConfigTabId, FOnSpawnTab::CreateSP(this, &SModularTestRunTabs::SpawnRunConfigTab))
		.SetDisplayName(LOCTEXT("RunConfigTabLabel", "Run Configuration"))
		.SetTooltipText(LOCTEXT("RunConfigTabTooltip", "Configure and start a run of the checked tests"));

	RunAreaTabManager->RegisterTabSpawner(WorkersTabId, FOnSpawnTab::CreateSP(this, &SModularTestRunTabs::SpawnWorkersTab))
		.SetDisplayName(LOCTEXT("WorkersTabLabel", "Workers"))
		.SetTooltipText(LOCTEXT("WorkersTabTooltip", "Live warm-pool workers: role, status, PID, and kill"));

	// Tests is the shell, not a document: the main tab hides its close button, refuses every close path and cannot be dragged out.
	RunAreaTabManager->SetMainTab(FTabId(TestsTabId));

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("ModularTestRunnerRunArea_v1")
	->AddArea
	(
		FTabManager::NewPrimaryArea()
		->SetOrientation(Orient_Horizontal)
		->Split
		(
			FTabManager::NewStack()
			->AddTab(TestsTabId, ETabState::OpenedTab)
			// Ahead of the placeholder: a persistable tab opens at its layout index, and run tabs append past it.
			->AddTab(RunConfigTabId, ETabState::ClosedTab)
			->AddTab(WorkersTabId, ETabState::ClosedTab)
			->AddTab(RunTabPlaceholderId, ETabState::ClosedTab)
			->SetForegroundTab(TestsTabId)
		)
	);

	ChildSlot
	[
		RunAreaTabManager->RestoreFrom(Layout, TSharedPtr<SWindow>()).ToSharedRef()
	];
}

SModularTestRunTabs::~SModularTestRunTabs()
{
	// A run tab the user floated lives in its own window; that window must not outlive the widget that fills it.
	if (RunAreaTabManager.IsValid())
	{
		RunAreaTabManager->CloseAllAreas();
	}
}

TSharedRef<SDockTab> SModularTestRunTabs::SpawnTestsTab(const FSpawnTabArgs& Args)
{
	const TSharedRef<SDockTab> TestsTab = SNew(SDockTab)
		.TabRole(ETabRole::PanelTab)
		.Label(LOCTEXT("TestsTabLabel", "All tests"))
		[
			TestsContentWidget.ToSharedRef()
		];

	TestsTab->SetTabIcon(FAppStyle::Get().GetBrush("AutomationTools.TestAutomation"));

	return TestsTab;
}

TSharedRef<SDockTab> SModularTestRunTabs::SpawnRunConfigTab(const FSpawnTabArgs& Args)
{
	const TSharedRef<SDockTab> ConfigTab = SNew(SDockTab)
		.TabRole(ETabRole::PanelTab)
		.Label(LOCTEXT("RunConfigTabLabel", "Run Configuration"))
		[
			OnSpawnRunConfigContent.IsBound() ? OnSpawnRunConfigContent.Execute() : SNullWidget::NullWidget
		];

	ConfigTab->SetTabIcon(FAppStyle::Get().GetBrush("Icons.Settings"));

	// On the tab, not on CloseRunConfigTab: the dock well's own close button never routes through this widget.
	ConfigTab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(this, &SModularTestRunTabs::HandleRunConfigTabClosed));

	return ConfigTab;
}

TSharedRef<SDockTab> SModularTestRunTabs::SpawnWorkersTab(const FSpawnTabArgs& /*Args*/)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::PanelTab)
		.Label(LOCTEXT("WorkersTabLabel", "Workers"))
		[
			SNew(SWorkerPoolPanel)
		];
}

void SModularTestRunTabs::OpenWorkersTab()
{
	RunAreaTabManager->TryInvokeTab(WorkersTabId);
}

void SModularTestRunTabs::OpenRunConfigTab()
{
	// The dock well foregrounds a closing tab's neighbour, so returning the user to where they came from needs this snapshot.
	// Skipped on a re-open: focus may already sit inside the config tab, and restoring into a destroyed tab would strand the keyboard.
	if (!FindRunConfigTab().IsValid())
	{
		TabBeforeRunConfig = FindForegroundTab();
		WidgetFocusedBeforeRunConfig = FSlateApplication::Get().GetKeyboardFocusedWidget();
	}

	const TSharedPtr<SDockTab> ConfigTab = RunAreaTabManager->TryInvokeTab(RunConfigTabId);
	if (!ConfigTab.IsValid())
	{
		return;
	}

	FocusRunConfigContent(ConfigTab.ToSharedRef());
}

void SModularTestRunTabs::CloseRunConfigTab()
{
	const TSharedPtr<SDockTab> ConfigTab = FindRunConfigTab();
	if (ConfigTab.IsValid())
	{
		ConfigTab->RequestCloseTab();
	}
}

// Runs before the tab leaves its well: re-foregrounding the prior tab here is what defeats the well's own neighbour pick on removal.
void SModularTestRunTabs::HandleRunConfigTabClosed(TSharedRef<SDockTab> ClosedTab)
{
	const TSharedPtr<SDockTab> PriorTab = TabBeforeRunConfig.Pin();
	if (PriorTab.IsValid())
	{
		PriorTab->ActivateInParent(ETabActivationCause::SetDirectly);
	}

	// The docking layer only moves focus on a real tab click, so what the open took must be handed back the same way.
	const TSharedPtr<SWidget> PriorFocus = WidgetFocusedBeforeRunConfig.Pin();
	if (PriorFocus.IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(PriorFocus, EFocusCause::SetDirectly);
	}

	TabBeforeRunConfig.Reset();
	WidgetFocusedBeforeRunConfig.Reset();
}

TSharedPtr<SDockTab> SModularTestRunTabs::FindRunConfigTab() const
{
	return RunAreaTabManager->FindExistingLiveTab(RunConfigTabId);
}

// The dock path grants keyboard focus only on a user click, so an invoked tab must hand focus to its content itself.
void SModularTestRunTabs::FocusRunConfigContent(const TSharedRef<SDockTab>& ConfigTab)
{
	const TSharedRef<SWidget> Content = ConfigTab->GetContent();

	if (Content->SupportsKeyboardFocus())
	{
		FSlateApplication::Get().SetKeyboardFocus(Content, EFocusCause::SetDirectly);
	}
}

void SModularTestRunTabs::AddRunTab(const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	// A predecessor whose run never reported cannot freeze itself, so the arrival of a new run is what retires it.
	FreezeLiveTab();

	if (Manifest.QueueId != INDEX_NONE)
	{
		for (const FRunTabEntryRef& QueuedEntry : RunTabEntries)
		{
			if (QueuedEntry->bQueued && QueuedEntry->Manifest.QueueId == Manifest.QueueId)
			{
				UpgradeQueuedTab(QueuedEntry, Config, Manifest);

				return;
			}
		}
	}

	const FRunTabEntryRef Entry = MakeShared<FRunTabEntry>();
	Entry->Config = Config;
	Entry->Manifest = Manifest;

	// The ordinal always advances so the scopeless fallback stays unique across scoped neighbors.
	const FString ScopeLabel = ModularTestRunnerUICore::ComputeRunScopeLabel(Entry->Manifest);
	const int32 RunOrdinal = NextRunOrdinal++;
	Entry->Label = ScopeLabel.IsEmpty() ? FString::Printf(TEXT("Run %d"), RunOrdinal) : ScopeLabel;

	Entry->HeaderText = ModularTestRunTabs::Private::BuildRunTabHeaderText(Config);
	Entry->LiveStartSeconds = FPlatformTime::Seconds();
	Entry->DispatchedAtSeconds = Entry->LiveStartSeconds;

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			Entry->DispatchedKeys.Add(Row.BroadcastKey);
			Entry->ManifestPlugins.Add(Row.PluginName);
		}
	}

	BuildManifestTreeItems(Entry);
	RefreshManifestTreeFilter(Entry);

	RunTabEntries.Add(Entry);

	InsertRunDockTab(Entry);
}

void SModularTestRunTabs::RenumberQueuedTabHeaders()
{
	int32 QueuedPosition = 1;
	for (const FRunTabEntryRef& Entry : RunTabEntries)
	{
		if (Entry->bQueued)
		{
			Entry->HeaderText = FText::Format(LOCTEXT("QueuedTabHeader", "Queued #{0}"), QueuedPosition++);
		}
	}
}

void SModularTestRunTabs::FreezeQueuedTabNeverStarted(int32 QueueId)
{
	if (QueueId == INDEX_NONE)
	{
		return;
	}

	for (const FRunTabEntryRef& Entry : RunTabEntries)
	{
		if (!Entry->bQueued || Entry->Manifest.QueueId != QueueId)
		{
			continue;
		}

		Entry->bQueued = false;
		Entry->bIsLive = false;
		Entry->HeaderText = LOCTEXT("QueuedTabNeverStarted", "Did not start");

		RenumberQueuedTabHeaders();

		return;
	}
}

void SModularTestRunTabs::UpgradeQueuedTab(const FRunTabEntryRef& Entry, const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	Entry->bQueued = false;
	Entry->bIsLive = true;
	Entry->Config = Config;
	Entry->Manifest = Manifest;

	// The queue identity served its purpose; a later re-run of this manifest must not re-enter the upgrade search.
	Entry->Manifest.QueueId = INDEX_NONE;

	Entry->HeaderText = ModularTestRunTabs::Private::BuildRunTabHeaderText(Config);
	Entry->LiveStartSeconds = FPlatformTime::Seconds();
	Entry->DispatchedAtSeconds = Entry->LiveStartSeconds;

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			Entry->DispatchedKeys.Add(Row.BroadcastKey);
			Entry->ManifestPlugins.Add(Row.PluginName);
		}
	}

	RenumberQueuedTabHeaders();

	SelectRunTab(Entry);
}

void SModularTestRunTabs::AddQueuedTab(const FModularTestRunTabConfig& Config, const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	// The parked run owns no live channel: no dispatched keys, so another run's events cannot mutate it.
	const FRunTabEntryRef Entry = MakeShared<FRunTabEntry>();
	Entry->Config = Config;
	Entry->Manifest = Manifest;
	Entry->bQueued = true;
	Entry->bIsLive = false;

	const FString ScopeLabel = ModularTestRunnerUICore::ComputeRunScopeLabel(Entry->Manifest);
	const int32 RunOrdinal = NextRunOrdinal++;
	Entry->Label = ScopeLabel.IsEmpty() ? FString::Printf(TEXT("Run %d"), RunOrdinal) : ScopeLabel;

	int32 QueuedPosition = 1;
	for (const FRunTabEntryRef& ExistingEntry : RunTabEntries)
	{
		if (ExistingEntry->bQueued)
		{
			++QueuedPosition;
		}
	}

	Entry->HeaderText = FText::Format(LOCTEXT("QueuedTabHeader", "Queued #{0}"), QueuedPosition);

	BuildManifestTreeItems(Entry);
	RefreshManifestTreeFilter(Entry);

	RunTabEntries.Add(Entry);

	InsertRunDockTab(Entry);
}

void SModularTestRunTabs::BuildManifestTreeItems(const FRunTabEntryRef& Entry)
{
	TSet<FString> SeenPlugins;
	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		SeenPlugins.Add(Row.PluginName);
	}

	TMap<FString, TSharedPtr<FManifestTreeItem>> GroupsByKey;
	for (int32 RowIndex = 0; RowIndex < Entry->Manifest.Rows.Num(); ++RowIndex)
	{
		const ModularTestRunnerUICore::FRunManifestRow& Row = Entry->Manifest.Rows[RowIndex];

		const FString GroupKey = Row.PluginName + TEXT("/") + Row.SuiteDisplayName;
		TSharedPtr<FManifestTreeItem>& Group = GroupsByKey.FindOrAdd(GroupKey);
		if (!Group.IsValid())
		{
			Group = MakeShared<FManifestTreeItem>();
			Group->GroupLabel = SeenPlugins.Num() > 1 ? Row.PluginName + TEXT(" - ") + Row.SuiteDisplayName : Row.SuiteDisplayName;
			Group->GroupKey = GroupKey;
			Entry->ManifestTreeRoots.Add(Group);
		}

		const TSharedPtr<FManifestTreeItem> Child = MakeShared<FManifestTreeItem>();
		Child->RowIndex = RowIndex;
		Group->Children.Add(Child);

		// The live status names tests by their raw registered path; lifecycle spotlights key on suite names instead.
		if (Row.Kind == ModularTestRunnerUICore::ERunManifestRowKind::Test && Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			Entry->TreeItemsByRegisteredPath.Add(Row.RegisteredPath, Child);
		}

		if (!Row.BroadcastKey.IsEmpty())
		{
			Entry->TreeItemsByBroadcastKey.Add(Row.BroadcastKey, Child);
		}
	}

	// The manifest carries no order claim, so only the lifecycle edges are pinned: setup first, teardown last.
	for (const TSharedPtr<FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
	{
		const TArray<ModularTestRunnerUICore::FRunManifestRow>& Rows = Entry->Manifest.Rows;

		Group->Children.StableSort([&Rows](const TSharedPtr<FManifestTreeItem>& Left, const TSharedPtr<FManifestTreeItem>& Right)
		{
			return ModularTestRunTabs::Private::ManifestRowKindRank(Rows[Left->RowIndex]) < ModularTestRunTabs::Private::ManifestRowKindRank(Rows[Right->RowIndex]);
		});
	}
}

FString SModularTestRunTabs::ComputeGroupProgressText(const FRunTabEntryRef& Entry, const FManifestTreeItem& Group)
{
	ResolveRunTabTally(Entry);

	const FModularTestRunGroupTally* GroupTally = Entry->CachedGroupTallies.Find(Group.GroupKey);
	if (!GroupTally || GroupTally->Dispatched == 0)
	{
		return FString();
	}

	return FString::Printf(TEXT("%d / %d"), GroupTally->CompletedInPass, GroupTally->Dispatched);
}

FString SModularTestRunTabs::ComputeGroupRollupText(const FRunTabEntryRef& Entry, const FManifestTreeItem& Group)
{
	ResolveRunTabTally(Entry);

	const FModularTestRunGroupTally* GroupTally = Entry->CachedGroupTallies.Find(Group.GroupKey);
	if (!GroupTally)
	{
		return FString();
	}

	if (GroupTally->Failed > 0)
	{
		return FString::Printf(TEXT("%d failed"), GroupTally->Failed);
	}

	if (GroupTally->Warned > 0)
	{
		return FString::Printf(TEXT("%d warn"), GroupTally->Warned);
	}

	return GroupTally->Skipped > 0 ? FString::Printf(TEXT("%d skipped"), GroupTally->Skipped) : FString();
}

// A failing row leads with its first error; a skipped row leads with its reason; otherwise the phase outcome detail reads.
FString SModularTestRunTabs::ComputeRowInlineDetailText(const FRunTabEntryRef& Entry, const FString& BroadcastKey)
{
	const FModularTestRunRowState* RowState = Entry->RowStates.Find(BroadcastKey);

	if (!RowState)
	{
		return FString();
	}

	if (RowState->MergedStatus == EAutomationState::Fail)
	{
		const FString Excerpt = ModularTestRunnerUICore::MakeFirstErrorExcerpt(RowState->Entries, ModularTestRunTabs::Private::RowErrorExcerptMaxChars);

		if (!Excerpt.IsEmpty())
		{
			return Excerpt;
		}
	}

	if (RowState->MergedStatus == EAutomationState::Skipped && !RowState->SkipReason.IsEmpty())
	{
		return ModularTestRunTabs::Private::MakeInlineExcerpt(RowState->SkipReason, ModularTestRunTabs::Private::RowErrorExcerptMaxChars);
	}

	return RowState->DetailText;
}

void SModularTestRunTabs::OnTreeSearchTextChanged(const FText& NewText, FRunTabEntryRef Entry)
{
	Entry->SearchText = NewText.ToString();

	// A changed lens is a fresh view; only completion-driven rebuilds keep the user's collapses.
	Entry->LensCollapsedGroupKeys.Reset();

	RefreshManifestTreeFilter(Entry);
}

void SModularTestRunTabs::OnManifestExpansionChanged(TSharedPtr<FManifestTreeItem> Item, bool bExpanded, FRunTabEntryRef Entry)
{
	if (!Item.IsValid() || Item->GroupKey.IsEmpty() || Item->RowIndex != INDEX_NONE)
	{
		return;
	}

	if (bExpanded)
	{
		Entry->LensCollapsedGroupKeys.Remove(Item->GroupKey);
	}
	else
	{
		Entry->LensCollapsedGroupKeys.Add(Item->GroupKey);
	}
}

void SModularTestRunTabs::OnSortByDurationToggled(ECheckBoxState NewState, FRunTabEntryRef Entry)
{
	Entry->bSortByDuration = NewState == ECheckBoxState::Checked;
	Entry->LensCollapsedGroupKeys.Reset();

	RefreshManifestTreeFilter(Entry);
}

void SModularTestRunTabs::RequestRerunFromTab(const FRunTabEntryRef& Entry, const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	PendingInsertOrigin = Entry->DockTab;

	// The dispatch reaches AddRunTab and returns inside this call, so clearing here covers the refusal paths that mint no tab at all.
	OnRerunRequested.ExecuteIfBound(Manifest, Entry->Config);

	PendingInsertOrigin.Reset();
}

FReply SModularTestRunTabs::OnRerunClicked(FRunTabEntryRef Entry)
{
	RequestRerunFromTab(Entry, Entry->Manifest);

	return FReply::Handled();
}

FReply SModularTestRunTabs::OnRerunFailedClicked(FRunTabEntryRef Entry)
{
	RequestRerunFromTab(Entry, BuildFailedSubsetManifest(Entry));

	return FReply::Handled();
}

EVisibility SModularTestRunTabs::GetRerunVisibility(FRunTabEntryRef Entry) const
{
	// A live run already owns the dispatcher, and a parked run has not earned a re-run yet; frozen tabs only.
	return !Entry->bIsLive && !Entry->bQueued ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SModularTestRunTabs::GetRerunFailedVisibility(FRunTabEntryRef Entry) const
{
	return !Entry->bIsLive && !Entry->bQueued && ResolveRunTabTally(Entry).Failed > 0 ? EVisibility::Visible : EVisibility::Collapsed;
}

TOptional<EModularTestPhaseOutcome> SModularTestRunTabs::ComputeLandedOutcome(const FRunTabEntryRef& Entry)
{
	// Row states arrive synchronously per completion, so this holds even when the polled snapshot is a period stale.
	bool bAnyDispatched = false;
	bool bAnyFailed = false;

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched || Row.BroadcastKey.IsEmpty())
		{
			continue;
		}

		bAnyDispatched = true;

		// A multi-pass cancel landing during a later pass's suite work can therefore still read as landed.
		const int32 RequiredCompletions = ModularTestRunTabs::Private::RequiredCompletionsForRow(Row, Entry->Config.RunCount);

		const FModularTestRunRowState* RowState = Entry->RowStates.Find(Row.BroadcastKey);
		if (!RowState || RowState->CompletionCount < RequiredCompletions)
		{
			return TOptional<EModularTestPhaseOutcome>();
		}

		bAnyFailed |= RowState->MergedStatus == EAutomationState::Fail;
	}

	if (!bAnyDispatched)
	{
		return TOptional<EModularTestPhaseOutcome>();
	}

	return bAnyFailed ? EModularTestPhaseOutcome::Failed : EModularTestPhaseOutcome::Completed;
}

ModularTestRunnerUICore::FRunManifest SModularTestRunTabs::BuildFailedSubsetManifest(const FRunTabEntryRef& Entry)
{
	ModularTestRunnerUICore::FRunManifest Subset;
	Subset.RunCount = Entry->Manifest.RunCount;

	TSet<FString> FailedSuiteKeys;
	TSet<FString> PhaseFailedSuiteKeys;
	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			continue;
		}

		const FModularTestRunRowState* RowState = Entry->RowStates.Find(Row.BroadcastKey);
		if (!RowState || RowState->MergedStatus != EAutomationState::Fail)
		{
			continue;
		}

		const FString SuiteKey = Row.PluginName + TEXT("/") + Row.SuiteDisplayName;
		FailedSuiteKeys.Add(SuiteKey);

		// A phase cannot be dispatched alone, so its suite's tests carry the rerun that re-runs the failed phase.
		if (Row.Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test)
		{
			PhaseFailedSuiteKeys.Add(SuiteKey);
		}
	}

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			continue;
		}

		const FString SuiteKey = Row.PluginName + TEXT("/") + Row.SuiteDisplayName;
		if (Row.Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test)
		{
			// The failed tests' suites run their lifecycle again, so those rows ride along for routing.
			if (FailedSuiteKeys.Contains(SuiteKey))
			{
				Subset.Rows.Add(Row);
			}

			continue;
		}

		const FModularTestRunRowState* RowState = Entry->RowStates.Find(Row.BroadcastKey);
		const bool bFailedTest = RowState && RowState->MergedStatus == EAutomationState::Fail;

		if (bFailedTest || PhaseFailedSuiteKeys.Contains(SuiteKey))
		{
			Subset.Rows.Add(Row);
		}
	}

	return Subset;
}

bool SModularTestRunTabs::IsLensActive(const FRunTabEntry& Entry)
{
	return Entry.bProblemsOnly || Entry.bSortByDuration || !Entry.SearchText.IsEmpty();
}

// The problems filter and the triage banner must agree on what counts as a problem, whatever the row's kind.
bool SModularTestRunTabs::IsProblemRowState(const FModularTestRunRowState* RowState)
{
	return RowState && (RowState->MergedStatus == EAutomationState::Fail || RowState->bHasWarnings);
}

void SModularTestRunTabs::RefreshManifestTreeFilter(const FRunTabEntryRef& Entry)
{
	const bool bLensActive = IsLensActive(*Entry);

	Entry->FilteredTreeRoots.Reset();

	if (!bLensActive)
	{
		Entry->FilteredTreeRoots = Entry->ManifestTreeRoots;
	}
	else
	{
		for (const TSharedPtr<FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
		{
			TSharedPtr<FManifestTreeItem> FilteredGroup;

			for (const TSharedPtr<FManifestTreeItem>& RowItem : Group->Children)
			{
				if (!RowItem.IsValid() || !Entry->Manifest.Rows.IsValidIndex(RowItem->RowIndex))
				{
					continue;
				}

				const ModularTestRunnerUICore::FRunManifestRow& Row = Entry->Manifest.Rows[RowItem->RowIndex];

				if (Entry->bProblemsOnly && !IsProblemRowState(Entry->RowStates.Find(Row.BroadcastKey)))
				{
					continue;
				}

				if (!Entry->SearchText.IsEmpty() && !Row.DisplayName.Contains(Entry->SearchText))
				{
					continue;
				}

				// A shallow group clone keeps the shared row items; the full view's expansion is rebuilt on the way back.
				if (!FilteredGroup.IsValid())
				{
					FilteredGroup = MakeShared<FManifestTreeItem>();
					FilteredGroup->GroupLabel = Group->GroupLabel;
					FilteredGroup->GroupKey = Group->GroupKey;
					Entry->FilteredTreeRoots.Add(FilteredGroup);
				}

				FilteredGroup->Children.Add(RowItem);
			}

			if (FilteredGroup.IsValid() && Entry->bSortByDuration)
			{
				const TArray<ModularTestRunnerUICore::FRunManifestRow>& Rows = Entry->Manifest.Rows;

				FilteredGroup->Children.StableSort([Entry, &Rows](const TSharedPtr<FManifestTreeItem>& Left, const TSharedPtr<FManifestTreeItem>& Right)
				{
					const int32 LeftRank = ModularTestRunTabs::Private::ManifestRowKindRank(Rows[Left->RowIndex]);
					const int32 RightRank = ModularTestRunTabs::Private::ManifestRowKindRank(Rows[Right->RowIndex]);

					if (LeftRank != RightRank)
					{
						return LeftRank < RightRank;
					}

					const FModularTestRunRowState* LeftState = Entry->RowStates.Find(Rows[Left->RowIndex].BroadcastKey);
					const FModularTestRunRowState* RightState = Entry->RowStates.Find(Rows[Right->RowIndex].BroadcastKey);

					return (LeftState ? LeftState->DurationSeconds : 0.0) > (RightState ? RightState->DurationSeconds : 0.0);
				});
			}
		}
	}

	const TSharedPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();
	if (ManifestTree.IsValid())
	{
		if (bLensActive)
		{
			for (const TSharedPtr<FManifestTreeItem>& Group : Entry->FilteredTreeRoots)
			{
				if (!Entry->LensCollapsedGroupKeys.Contains(Group->GroupKey))
				{
					ManifestTree->SetItemExpansion(Group, true);
				}
			}
		}
		else
		{
			// The tree forgets expansion for items absent from its source, so leaving the filter rebuilds what was open.
			const bool bExpandAllGroups = Entry->Manifest.Rows.Num() <= ModularTestRunTabs::Private::RunTreePreExpandRowCap;
			const TSharedPtr<FManifestTreeItem> LiveItem = Entry->TreeItemsByRegisteredPath.FindRef(Entry->LiveSnapshot.CurrentTestPath);

			for (const TSharedPtr<FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
			{
				bool bExpandGroup = bExpandAllGroups || (LiveItem.IsValid() && Group->Children.Contains(LiveItem));

				for (const TSharedPtr<FManifestTreeItem>& RowItem : Group->Children)
				{
					if (!RowItem.IsValid() || !Entry->Manifest.Rows.IsValidIndex(RowItem->RowIndex))
					{
						continue;
					}

					const FModularTestRunRowState* RowState = Entry->RowStates.Find(Entry->Manifest.Rows[RowItem->RowIndex].BroadcastKey);
					if (RowState && RowState->MergedStatus == EAutomationState::Fail)
					{
						ManifestTree->SetItemExpansion(RowItem, true);
						bExpandGroup = true;
					}
				}

				ManifestTree->SetItemExpansion(Group, bExpandGroup);
			}
		}

		ManifestTree->RequestTreeRefresh();
	}
}

void SModularTestRunTabs::OnProblemsOnlyToggled(ECheckBoxState NewState, FRunTabEntryRef Entry)
{
	Entry->bProblemsOnly = NewState == ECheckBoxState::Checked;
	Entry->LensCollapsedGroupKeys.Reset();

	RefreshManifestTreeFilter(Entry);
}

FText SModularTestRunTabs::ComputeTriageBannerText(const FRunTabEntryRef& Entry)
{
	// The banner reports the run's problem share over the whole manifest; a search narrowing the tree must not change it.
	int32 ProblemRowCount = 0;

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry->Manifest.Rows)
	{
		if (IsProblemRowState(Entry->RowStates.Find(Row.BroadcastKey)))
		{
			++ProblemRowCount;
		}
	}

	return FText::FormatOrdered(LOCTEXT("RunTabTriageBanner", "Showing failures and warnings only ({0} of {1} rows)"), ProblemRowCount, Entry->Manifest.Rows.Num());
}

void SModularTestRunTabs::SetRowDetailPage(const FRunTabEntryRef& Entry, const TSharedPtr<FManifestTreeItem>& RowItem, const TArray<TSharedPtr<FModularTestRunLogNode>>& Nodes, int32 TotalEntryCount)
{
	RowItem->Children.Reset();
	RowItem->HiddenDetailCount = 0;

	const int32 ShownCount = FMath::Min(Nodes.Num(), ModularTestRunTabs::Private::RunTreeDetailChildrenCap);
	for (int32 NodeIndex = 0; NodeIndex < ShownCount; ++NodeIndex)
	{
		const TSharedPtr<FManifestTreeItem> DetailItem = MakeShared<FManifestTreeItem>();
		DetailItem->Detail = Nodes[NodeIndex];
		RowItem->Children.Add(DetailItem);
	}

	if (TotalEntryCount > ShownCount)
	{
		RowItem->HiddenDetailCount = TotalEntryCount - ShownCount;

		// Kind-agnostic: late milestones join this count alongside cut entries.
		const TSharedPtr<FModularTestRunLogNode> TailNode = MakeShared<FModularTestRunLogNode>();
		TailNode->Text = FString::Printf(TEXT("%d more"), RowItem->HiddenDetailCount);

		const TSharedPtr<FManifestTreeItem> TailItem = MakeShared<FManifestTreeItem>();
		TailItem->Detail = TailNode;
		RowItem->Children.Add(TailItem);
	}

	const TSharedPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();
	if (ManifestTree.IsValid())
	{
		ManifestTree->RequestTreeRefresh();
	}
}

void SModularTestRunTabs::AppendRowDetailChild(const FRunTabEntryRef& Entry, const TSharedPtr<FManifestTreeItem>& RowItem, const TSharedPtr<FModularTestRunLogNode>& Node)
{
	const int32 ShownCount = RowItem->Children.Num() - (RowItem->HiddenDetailCount > 0 ? 1 : 0);

	if (ShownCount < ModularTestRunTabs::Private::RunTreeDetailChildrenCap)
	{
		const TSharedPtr<FManifestTreeItem> DetailItem = MakeShared<FManifestTreeItem>();
		DetailItem->Detail = Node;
		RowItem->Children.Insert(DetailItem, ShownCount);
	}
	else if (RowItem->HiddenDetailCount > 0)
	{
		++RowItem->HiddenDetailCount;
		RowItem->Children.Last()->Detail->Text = FString::Printf(TEXT("%d more"), RowItem->HiddenDetailCount);
	}
	else
	{
		RowItem->HiddenDetailCount = 1;

		const TSharedPtr<FModularTestRunLogNode> TailNode = MakeShared<FModularTestRunLogNode>();
		TailNode->Text = FString::Printf(TEXT("%d more"), RowItem->HiddenDetailCount);

		const TSharedPtr<FManifestTreeItem> TailItem = MakeShared<FManifestTreeItem>();
		TailItem->Detail = TailNode;
		RowItem->Children.Add(TailItem);
	}

	const TSharedPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = Entry->ManifestTreeView.Pin();
	if (ManifestTree.IsValid())
	{
		ManifestTree->RequestTreeRefresh();
	}
}

TSharedRef<SWidget> SModularTestRunTabs::BuildManifestTree(const FRunTabEntryRef& Entry)
{
	const TSharedRef<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = SNew(STreeView<TSharedPtr<FManifestTreeItem>>)
		.TreeItemsSource(&Entry->FilteredTreeRoots)
		.OnGenerateRow(this, &SModularTestRunTabs::OnGenerateManifestRow, Entry)
		.OnGetChildren(this, &SModularTestRunTabs::OnGetManifestChildren)
		.OnSelectionChanged(this, &SModularTestRunTabs::OnManifestSelectionChanged, Entry)
		.OnExpansionChanged(this, &SModularTestRunTabs::OnManifestExpansionChanged, Entry)
		.SelectionMode(ESelectionMode::Single);

	// A RunAll-scale manifest opens folded so it stays navigable; the spotlight opens the group the run is inside.
	if (Entry->Manifest.Rows.Num() <= ModularTestRunTabs::Private::RunTreePreExpandRowCap)
	{
		for (const TSharedPtr<FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
		{
			ManifestTree->SetItemExpansion(Group, true);
		}
	}

	Entry->ManifestTreeView = ManifestTree;

	return SNew(SBorder)
	.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
	.Padding(4.f)
	[
		ManifestTree
	];
}

TSharedRef<ITableRow> SModularTestRunTabs::OnGenerateManifestRow(TSharedPtr<FManifestTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable, FRunTabEntryRef Entry)
{
	if (Item.IsValid() && Item->Detail.IsValid())
	{
		const EAutomationEventType DetailSeverity = Item->Detail->Severity;
		const FSlateColor DetailColor = DetailSeverity == EAutomationEventType::Error ? FSlateColor(FStyleColors::Error) : (DetailSeverity == EAutomationEventType::Warning ? FSlateColor(FStyleColors::Warning) : FSlateColor::UseSubduedForeground());

		// Bound live: the tail leaf's text keeps counting while its generated row widget is reused.
		return SNew(STableRow<TSharedPtr<FManifestTreeItem>>, OwnerTable)
		[
			SNew(STextBlock)
			.Text_Lambda([Item]()
			{
				const FString& DetailText = Item->Detail->Text;

				// Entry text can carry whole file paths; the row shows the claim and copy keeps the rest.
				if (DetailText.Len() > ModularTestRunTabs::Private::RunTreeDetailTextMaxChars)
				{
					return FText::FromString(DetailText.Left(ModularTestRunTabs::Private::RunTreeDetailTextMaxChars - 3) + TEXT("..."));
				}

				return FText::FromString(DetailText);
			})
			.ColorAndOpacity(DetailColor)
		];
	}

	if (!Item.IsValid() || !Entry->Manifest.Rows.IsValidIndex(Item->RowIndex))
	{
		const TSharedRef<SHorizontalBox> GroupBox = SNew(SHorizontalBox);

		// Detail rows can stretch the content width past the window, so the counts hug the label instead of the far edge.
		GroupBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Item.IsValid() ? Item->GroupLabel : FString()))
			.Font(FModularTestRunnerStyle::Get().GetFontStyle("ModularTestRunner.Section"))
		];

		if (Item.IsValid())
		{
			GroupBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([Entry, Item]()
				{
					return FText::FromString(ComputeGroupProgressText(Entry, *Item));
				})
			];

			// A folded group still says where its problems are.
			GroupBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text_Lambda([Entry, Item]()
				{
					return FText::FromString(ComputeGroupRollupText(Entry, *Item));
				})
				.ColorAndOpacity_Lambda([Entry, Item]() -> FSlateColor
				{
					ResolveRunTabTally(Entry);

					const FModularTestRunGroupTally* GroupTally = Entry->CachedGroupTallies.Find(Item->GroupKey);

					if (GroupTally && GroupTally->Failed > 0)
					{
						return FSlateColor(FStyleColors::Error);
					}

					// A skip is deliberate, so a skip-only rollup reads subdued; yellow belongs to warnings alone.
					return GroupTally && GroupTally->Warned > 0 ? FSlateColor(FStyleColors::Warning) : FSlateColor::UseSubduedForeground();
				})
			];
		}

		return SNew(STableRow<TSharedPtr<FManifestTreeItem>>, OwnerTable)
		[
			GroupBox
		];
	}

	const ModularTestRunnerUICore::FRunManifestRow& Row = Entry->Manifest.Rows[Item->RowIndex];
	const FString BroadcastKey = Row.BroadcastKey;
	const bool bDispatched = Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched;

	const TSharedRef<SHorizontalBox> RowBox = SNew(SHorizontalBox);

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(4.f, 0.f, 4.f, 0.f)
	[
		SNew(SImage)
		.Image_Lambda([Entry, BroadcastKey]()
		{
			const FModularTestRunRowState* RowState = Entry->RowStates.Find(BroadcastKey);

			EAutomationState DisplayStatus = EAutomationState::NotRun;
			if (RowState)
			{
				DisplayStatus = RowState->LatestStatus == EAutomationState::InProcess ? EAutomationState::InProcess : RowState->MergedStatus;
			}

			// A pass that logged warnings must not read as a clean green check.
			if (RowState && RowState->bHasWarnings && DisplayStatus == EAutomationState::Success)
			{
				return FAppStyle::Get().GetBrush("Icons.WarningWithColor");
			}

			return ModularTestRunnerUICore::GetTestStatusBrush(DisplayStatus);
		})
	];

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Text(FText::FromString(Row.DisplayName))
		.ColorAndOpacity(bDispatched ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground())
	];

	if (!bDispatched)
	{
		RowBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(8.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("(%ls)"), *ModularTestRunnerUICore::DescribeManifestRowExclusion(Row.Dispatch))))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("RowWarnBadge", "warn"))
		.ColorAndOpacity(FStyleColors::Warning)
		.Visibility_Lambda([Entry, BroadcastKey]()
		{
			const FModularTestRunRowState* RowState = Entry->RowStates.Find(BroadcastKey);

			return RowState && RowState->bHasWarnings ? EVisibility::Visible : EVisibility::Collapsed;
		})
	];

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.Text_Lambda([Entry, BroadcastKey]()
		{
			const FModularTestRunRowState* RowState = Entry->RowStates.Find(BroadcastKey);

			if (!RowState || RowState->CompletionCount == 0)
			{
				return FText::GetEmpty();
			}

			return FText::FromString(FString::Printf(TEXT("%.2fs"), RowState->DurationSeconds));
		})
	];

	// Spotlight predicates reproduce the executor's suite-phase rules; a hand-rolled path compare would light the wrong row mid-swap.
	const FString RegisteredPath = Row.RegisteredPath;
	const FString SuiteDisplayName = Row.SuiteDisplayName;
	const FString RowDisplayName = Row.DisplayName;
	const bool bLifecycleRow = Row.Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test;

	const TAttribute<EVisibility> SpotlightVisibility = TAttribute<EVisibility>::CreateLambda([Entry, RegisteredPath, SuiteDisplayName, RowDisplayName, bLifecycleRow]()
	{
		if (!Entry->bIsLive)
		{
			return EVisibility::Collapsed;
		}

		bool bLiveRow = false;
		if (bLifecycleRow)
		{
			bLiveRow = ModularTestRunnerUICore::IsLiveSuiteRow(Entry->LiveSnapshot, SuiteDisplayName) && Entry->LiveSnapshot.PhaseDisplayName == RowDisplayName;
		}
		else
		{
			bLiveRow = ModularTestRunnerUICore::IsLiveTestRow(Entry->LiveSnapshot, RegisteredPath);
		}

		return bLiveRow ? EVisibility::Visible : EVisibility::Collapsed;
	});

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(SThrobber)
		.Visibility(SpotlightVisibility)
	];

	RowBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(4.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Visibility(SpotlightVisibility)
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.Text_Lambda([Entry]() { return FText::FromString(ModularTestRunnerUICore::FormatLiveRowElapsed(Entry->LiveSnapshot.PhaseDisplayName, Entry->LiveSnapshot.PhaseStartSeconds, FPlatformTime::Seconds())); })
	];

	RowBox->AddSlot()
	.FillWidth(1.f)
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Text_Lambda([Entry, BroadcastKey]()
		{
			return FText::FromString(ComputeRowInlineDetailText(Entry, BroadcastKey));
		})
		.ColorAndOpacity_Lambda([Entry, BroadcastKey]()
		{
			const FModularTestRunRowState* RowState = Entry->RowStates.Find(BroadcastKey);

			return RowState && RowState->MergedStatus == EAutomationState::Fail ? FSlateColor(FStyleColors::Error) : FSlateColor::UseSubduedForeground();
		})
	];

	return SNew(STableRow<TSharedPtr<FManifestTreeItem>>, OwnerTable)
	[
		RowBox
	];
}

void SModularTestRunTabs::OnGetManifestChildren(TSharedPtr<FManifestTreeItem> Item, TArray<TSharedPtr<FManifestTreeItem>>& OutChildren) const
{
	if (Item.IsValid())
	{
		OutChildren = Item->Children;
	}
}

void SModularTestRunTabs::RoutePhaseEvent(const FModularTestPhaseEvent& Event)
{
	const TSharedPtr<FRunTabEntry> LiveEntry = FindLiveEntry();
	if (!LiveEntry.IsValid())
	{
		return;
	}

	// Run boundaries name no plugin; a named plugin outside the manifest is another run's phase.
	// A foreign run's boundaries name no plugin either, so they pass this gate until the live channels carry a run identity.
	if (!Event.PluginName.IsEmpty() && !LiveEntry->ManifestPlugins.Contains(Event.PluginName))
	{
		return;
	}

	// The spotlight and the header already name the live phase, and phase starts are not guaranteed a completion to pair with.
	if (Event.Type != EModularTestPhaseEventType::PhaseStarted)
	{
		// Outcome defaults to Completed on every event, so only a completion may be read for severity.
		const bool bCompletion = Event.Type == EModularTestPhaseEventType::PhaseCompleted || Event.Type == EModularTestPhaseEventType::RunCompleted;
		const bool bLoudOutcome = bCompletion && (Event.Outcome == EModularTestPhaseOutcome::Failed || Event.Outcome == EModularTestPhaseOutcome::TimedOut);

		const TSharedPtr<FModularTestRunLogNode> Node = MakeShared<FModularTestRunLogNode>();
		Node->TimeStamp = FDateTime::Now().ToString(TEXT("%H:%M:%S"));
		Node->Severity = bLoudOutcome ? EAutomationEventType::Error : EAutomationEventType::Info;
		Node->Kind = Event.Type == EModularTestPhaseEventType::Milestone ? EModularTestRunLogKind::Milestone : EModularTestRunLogKind::Phase;
		Node->Text = ModularTestRunnerUICore::FormatPhaseEventBody(Event);

		// Lifecycle rows scope the log by their key; their phase and milestone rows carry it to survive that filter.
		if (!Event.PluginName.IsEmpty() && !Event.SuiteDisplayName.IsEmpty() && (Event.PhaseDisplayName == TEXT("SuiteSetup") || Event.PhaseDisplayName == TEXT("SuiteTeardown")))
		{
			Node->BroadcastKey = ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.%ls.%ls.%ls"), *Event.PluginName, *Event.SuiteDisplayName, *Event.PhaseDisplayName));

			// A colliding test can own this key, so only a lifecycle-kind row may take the suite's nuance and milestones.
			const TSharedPtr<FManifestTreeItem> KeyItem = LiveEntry->TreeItemsByBroadcastKey.FindRef(Node->BroadcastKey);
			const bool bLifecycleRow = KeyItem.IsValid() && LiveEntry->Manifest.Rows[KeyItem->RowIndex].Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test;

			// The executor's outcome nuance never reaches the automation completion, so the lifecycle row keeps it here.
			if (bLifecycleRow && Event.Type == EModularTestPhaseEventType::PhaseCompleted)
			{
				if (const TCHAR* OutcomeDetail = ModularTestRunTabs::Private::DescribePhaseOutcomeDetail(Event.Outcome))
				{
					LiveEntry->RowStates.FindOrAdd(Node->BroadcastKey).DetailText = OutcomeDetail;
				}
				else if (FModularTestRunRowState* ExistingState = LiveEntry->RowStates.Find(Node->BroadcastKey))
				{
					// A clean pass must not leave an earlier pass's nuance beside its icon.
					ExistingState->DetailText.Reset();
				}
			}

			// Milestones inherit their phase context, so they read as detail under the lifecycle row that produced them.
			if (bLifecycleRow && Event.Type == EModularTestPhaseEventType::Milestone)
			{
				AppendRowDetailChild(LiveEntry.ToSharedRef(), KeyItem, Node);
			}
		}

		AppendLogNode(LiveEntry.ToSharedRef(), Node);
	}

	// The close-all boundary can outrun the status poll, so the freeze and the executor's own numbers stamp here.
	if (Event.Type == EModularTestPhaseEventType::RunCompleted)
	{
		UE_LOGF(LogModularTest, Display, "Run tab '%ls' received its run boundary: %ls after %.1fs.", *LiveEntry->Label, *ModularTestRunnerUICore::DescribeRunOutcome(Event.Outcome), Event.DurationSeconds);

		EModularTestPhaseOutcome StampOutcome = Event.Outcome;

		// The teardown fallback can outrun and swallow the real report; a cancel after the last completion cancelled nothing.
		if (Event.Outcome == EModularTestPhaseOutcome::Cancelled)
		{
			const TOptional<EModularTestPhaseOutcome> LandedOutcome = ComputeLandedOutcome(LiveEntry.ToSharedRef());
			if (LandedOutcome.IsSet())
			{
				StampOutcome = LandedOutcome.GetValue();

				UE_LOGF(LogModularTest, Display, "Run tab '%ls' reclassified its cancelled boundary as %ls: every dispatched check had already completed.", *LiveEntry->Label, *ModularTestRunnerUICore::DescribeRunOutcome(StampOutcome));
			}
		}

		LiveEntry->TerminalOutcome = StampOutcome;
		LiveEntry->TerminalDurationSeconds = Event.DurationSeconds;
		LiveEntry->bHasTerminalOutcome = true;

		FreezeLiveTab();
	}
}

TSharedRef<SWidget> SModularTestRunTabs::BuildRunLog(const FRunTabEntryRef& Entry)
{
	const TSharedRef<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTree = SNew(STreeView<TSharedPtr<FModularTestRunLogNode>>)
		.TreeItemsSource(&Entry->FilteredLogNodes)
		.OnGenerateRow(this, &SModularTestRunTabs::OnGenerateLogRow)
		.OnGetChildren(this, &SModularTestRunTabs::OnGetLogChildren)
		.SelectionMode(ESelectionMode::Multi)
		.OnContextMenuOpening(FOnContextMenuOpening::CreateSP(this, &SModularTestRunTabs::OnLogContextMenuOpening, Entry))
		.OnKeyDownHandler(FOnKeyDown::CreateSP(this, &SModularTestRunTabs::OnLogKeyDown, Entry));

	Entry->LogTreeView = LogTree;

	const auto MakeKindToggle = [this, Entry](EModularTestRunLogKind Kind, const FText& Label) -> TSharedRef<SWidget>
	{
		return SNew(SCheckBox)
			.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
			.IsChecked_Lambda([Entry, Kind]()
			{
				return IsLogKindShown(*Entry, Kind) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged(this, &SModularTestRunTabs::OnLogKindToggled, Entry, Kind)
			[
				SNew(STextBlock)
				.Text_Lambda([Entry, Kind, Label]()
				{
					return FText::FormatOrdered(LOCTEXT("RunLogKindToggle", "{0} ({1})"), Label, GetLogKindCount(*Entry, Kind));
				})
			];
	};

	return SNew(SVerticalBox)

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 0.f, 0.f, 4.f)
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			MakeKindToggle(EModularTestRunLogKind::Fail, LOCTEXT("RunLogFailures", "Failures"))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			MakeKindToggle(EModularTestRunLogKind::Skip, LOCTEXT("RunLogSkips", "Skips"))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			MakeKindToggle(EModularTestRunLogKind::Pass, LOCTEXT("RunLogPasses", "Passes"))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			MakeKindToggle(EModularTestRunLogKind::Phase, LOCTEXT("RunLogPhases", "Phases"))
		]
	]

	+ SVerticalBox::Slot()
	.FillHeight(1.f)
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			LogTree
		]
	];
}

TSharedRef<ITableRow> SModularTestRunTabs::OnGenerateLogRow(TSharedPtr<FModularTestRunLogNode> Node, const TSharedRef<STableViewBase>& OwnerTable)
{
	FSlateColor Color = FSlateColor::UseForeground();
	if (Node->Severity == EAutomationEventType::Error)
	{
		Color = FStyleColors::Error;
	}
	else if (Node->Severity == EAutomationEventType::Warning)
	{
		Color = FStyleColors::Warning;
	}

	return SNew(STableRow<TSharedPtr<FModularTestRunLogNode>>, OwnerTable)
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 8.f, 0.f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Node->TimeStamp))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Node->Text))
			.ColorAndOpacity(Color)
			.AutoWrapText(true)
		]
	];
}

void SModularTestRunTabs::OnGetLogChildren(TSharedPtr<FModularTestRunLogNode> Node, TArray<TSharedPtr<FModularTestRunLogNode>>& OutChildren) const
{
	if (!Node.IsValid())
	{
		return;
	}

	// A group's own kind decides whether it shows; its entries are the reason it was opened, so they are never filtered.
	OutChildren = Node->Children;
}

void SModularTestRunTabs::OnLogKindToggled(ECheckBoxState NewState, FRunTabEntryRef Entry, EModularTestRunLogKind Kind)
{
	const bool bShow = NewState == ECheckBoxState::Checked;

	switch (Kind)
	{
	case EModularTestRunLogKind::Fail:
		Entry->bShowFailures = bShow;
		break;
	case EModularTestRunLogKind::Skip:
		Entry->bShowSkips = bShow;
		break;
	case EModularTestRunLogKind::Pass:
		Entry->bShowPasses = bShow;
		break;
	default:
		Entry->bShowPhases = bShow;
		break;
	}

	RefreshFilteredLogNodes(Entry);
}

void SModularTestRunTabs::AccumulateLogKind(const FRunTabEntryRef& Entry, EModularTestRunLogKind Kind, int32 Delta)
{
	switch (Kind)
	{
	case EModularTestRunLogKind::Fail:
		Entry->LogFailCount += Delta;
		break;
	case EModularTestRunLogKind::Skip:
		Entry->LogSkipCount += Delta;
		break;
	case EModularTestRunLogKind::Pass:
		Entry->LogPassCount += Delta;
		break;
	case EModularTestRunLogKind::Warn:
		Entry->LogWarnCount += Delta;
		break;
	default:
		Entry->LogPhaseCount += Delta;
		break;
	}
}

int32 SModularTestRunTabs::GetLogKindCount(const FRunTabEntry& Entry, EModularTestRunLogKind Kind)
{
	switch (Kind)
	{
	case EModularTestRunLogKind::Fail: return Entry.LogFailCount;
	case EModularTestRunLogKind::Skip: return Entry.LogSkipCount;
	case EModularTestRunLogKind::Pass: return Entry.LogPassCount;
	case EModularTestRunLogKind::Warn: return Entry.LogWarnCount;
	default: return Entry.LogPhaseCount;
	}
}

bool SModularTestRunTabs::IsLogKindShown(const FRunTabEntry& Entry, EModularTestRunLogKind Kind)
{
	switch (Kind)
	{
	case EModularTestRunLogKind::Fail: return Entry.bShowFailures;
	case EModularTestRunLogKind::Skip: return Entry.bShowSkips;
	case EModularTestRunLogKind::Pass: return Entry.bShowPasses;

	// A warning on a passing test is the one result the tree cannot spell out, so it has no toggle to hide behind.
	case EModularTestRunLogKind::Warn: return true;
	default: return Entry.bShowPhases;
	}
}

FReply SModularTestRunTabs::OnLogKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent, FRunTabEntryRef Entry) const
{
	if (KeyEvent.GetKey() == EKeys::C && KeyEvent.IsControlDown())
	{
		CopySelectedLogRows(Entry);

		return FReply::Handled();
	}

	return FReply::Unhandled();
}

TSharedPtr<SWidget> SModularTestRunTabs::OnLogContextMenuOpening(FRunTabEntryRef Entry) const
{
	const TSharedPtr<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTree = Entry->LogTreeView.Pin();

	// An empty widget still opens as a menu; only an invalid pointer tells the view there is no menu to show.
	if (!LogTree.IsValid() || LogTree->GetNumItemsSelected() <= 0)
	{
		return nullptr;
	}

	FMenuBuilder MenuBuilder(/*bShouldCloseAfterMenuSelection*/ true, nullptr);

	MenuBuilder.BeginSection("ModularTestRunTabsLogContextMenu", LOCTEXT("RunLogContextMenuHeading", "Run log"));
	MenuBuilder.AddMenuEntry(
		LOCTEXT("CopyRunLog", "Copy"),
		LOCTEXT("CopyRunLogTooltip", "Copy the selected run log lines to the clipboard."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SModularTestRunTabs::CopySelectedLogRows, Entry)));
	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

void SModularTestRunTabs::CopySelectedLogRows(FRunTabEntryRef Entry) const
{
	const FString SelectedText = BuildSelectedLogText(Entry);

	if (!SelectedText.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardCopy(*SelectedText);
	}
}

FString SModularTestRunTabs::BuildSelectedLogText(const FRunTabEntryRef& Entry) const
{
	const TSharedPtr<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTree = Entry->LogTreeView.Pin();
	if (!LogTree.IsValid())
	{
		return FString();
	}

	FString SelectedText;

	// Walk the filtered stream, not GetSelectedItems, so copied lines keep on-screen order rather than selection order.
	const auto AppendIfSelected = [&SelectedText, &LogTree](const TSharedPtr<FModularTestRunLogNode>& Node)
	{
		if (!LogTree->IsItemSelected(Node))
		{
			return;
		}

		if (!SelectedText.IsEmpty())
		{
			SelectedText += LINE_TERMINATOR;
		}

		SelectedText += FString::Printf(TEXT("%ls  %ls"), *Node->TimeStamp, *Node->Text);
	};

	for (const TSharedPtr<FModularTestRunLogNode>& Node : Entry->FilteredLogNodes)
	{
		AppendIfSelected(Node);

		for (const TSharedPtr<FModularTestRunLogNode>& Child : Node->Children)
		{
			AppendIfSelected(Child);
		}
	}

	return SelectedText;
}

// Every dispatched row counts: a suite phase runs, takes time and can fail, so it belongs in the run's own tally.
FModularTestRunTabTally SModularTestRunTabs::ComputeRunTabTally(const FRunTabEntry& Entry)
{
	FModularTestRunTabTally Tally;

	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Entry.Manifest.Rows)
	{
		if (Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::CollisionExcluded)
		{
			++Tally.CollisionExcluded;
			continue;
		}

		if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			++Tally.Excluded;
			continue;
		}

		const FModularTestRunRowState* RowState = Entry.RowStates.Find(Row.BroadcastKey);
		if (!RowState || RowState->CompletionCount == 0)
		{
			++Tally.NotRun;
			continue;
		}

		if (RowState->MergedStatus == EAutomationState::Fail)
		{
			++Tally.Failed;
		}
		else if (RowState->MergedStatus == EAutomationState::Skipped)
		{
			++Tally.Skipped;
		}
		else if (RowState->bHasWarnings)
		{
			++Tally.Warned;
		}
		else
		{
			++Tally.Passed;
		}
	}

	return Tally;
}

const FModularTestRunTabTally& SModularTestRunTabs::ResolveRunTabTally(const FRunTabEntryRef& Entry)
{
	if (Entry->bTallyDirty)
	{
		Entry->CachedTally = ComputeRunTabTally(*Entry);

		Entry->CachedGroupTallies.Reset();
		for (const TSharedPtr<FManifestTreeItem>& Group : Entry->ManifestTreeRoots)
		{
			FModularTestRunGroupTally& GroupTally = Entry->CachedGroupTallies.Add(Group->GroupKey);

			// The current pass is the deepest completion count; rows behind it have not finished this pass.
			int32 PassCeiling = 0;

			for (const TSharedPtr<FManifestTreeItem>& RowItem : Group->Children)
			{
				if (!RowItem.IsValid() || !Entry->Manifest.Rows.IsValidIndex(RowItem->RowIndex))
				{
					continue;
				}

				const ModularTestRunnerUICore::FRunManifestRow& Row = Entry->Manifest.Rows[RowItem->RowIndex];
				if (Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
				{
					continue;
				}

				++GroupTally.Dispatched;

				const FModularTestRunRowState* RowState = Entry->RowStates.Find(Row.BroadcastKey);
				if (!RowState || RowState->CompletionCount == 0)
				{
					continue;
				}

				if (RowState->CompletionCount > PassCeiling)
				{
					PassCeiling = RowState->CompletionCount;
					GroupTally.CompletedInPass = 0;
				}

				if (RowState->CompletionCount == PassCeiling)
				{
					++GroupTally.CompletedInPass;
				}

				if (RowState->MergedStatus == EAutomationState::Fail)
				{
					++GroupTally.Failed;
				}
				else if (RowState->MergedStatus == EAutomationState::Skipped)
				{
					++GroupTally.Skipped;
				}
				else if (RowState->bHasWarnings)
				{
					++GroupTally.Warned;
				}
			}
		}

		Entry->bTallyDirty = false;
	}

	return Entry->CachedTally;
}

void SModularTestRunTabs::SetLogScope(const FRunTabEntryRef& Entry, const FString& BroadcastKey)
{
	Entry->LogScopeKey = BroadcastKey;

	RefreshFilteredLogNodes(Entry);
}

void SModularTestRunTabs::AppendLogNode(const FRunTabEntryRef& Entry, const TSharedPtr<FModularTestRunLogNode>& Node)
{
	Entry->LogNodes.Add(Node);

	AccumulateLogKind(Entry, Node->Kind, 1);

	if (DoesLogNodePass(*Entry, *Node))
	{
		Entry->FilteredLogNodes.Add(Node);
	}

	const TSharedPtr<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTree = Entry->LogTreeView.Pin();
	if (LogTree.IsValid())
	{
		// Tail the stream while the user is at the end; never yank them off history they scrolled up to read.
		const bool bWasAtEnd = LogTree->GetScrollDistanceRemaining().Y <= UE_KINDA_SMALL_NUMBER;

		LogTree->RequestTreeRefresh();

		if (Node->bDefaultExpanded)
		{
			LogTree->SetItemExpansion(Node, true);
		}

		if (bWasAtEnd)
		{
			LogTree->ScrollToBottom();
		}
	}

	Entry->LogNodeBudgetCount += 1 + Node->Children.Num();

	EvictExcessLogNodes(Entry, ModularTestRunTabs::Private::RunLogNodeCap, ModularTestRunTabs::Private::RunLogEvictionChunk);
}

void SModularTestRunTabs::EvictExcessLogNodes(const FRunTabEntryRef& Entry, int32 MaxNodes, int32 EvictionChunk)
{
	// The chunk is hysteresis so the front shift stays off every append; the budget counts entry children, not just groups.
	if (Entry->LogNodeBudgetCount <= MaxNodes + EvictionChunk)
	{
		return;
	}

	int32 RemoveCount = 0;
	while (RemoveCount < Entry->LogNodes.Num() && Entry->LogNodeBudgetCount > MaxNodes)
	{
		const TSharedPtr<FModularTestRunLogNode>& Evicted = Entry->LogNodes[RemoveCount];

		AccumulateLogKind(Entry, Evicted->Kind, -1);
		Entry->LogNodeBudgetCount -= 1 + Evicted->Children.Num();
		++RemoveCount;
	}

	Entry->LogNodes.RemoveAt(0, RemoveCount);

	RefreshFilteredLogNodes(Entry);
}

void SModularTestRunTabs::RefreshFilteredLogNodes(const FRunTabEntryRef& Entry)
{
	Entry->FilteredLogNodes.Reset();

	for (const TSharedPtr<FModularTestRunLogNode>& Node : Entry->LogNodes)
	{
		if (Node.IsValid() && DoesLogNodePass(*Entry, *Node))
		{
			Entry->FilteredLogNodes.Add(Node);
		}
	}

	const TSharedPtr<STreeView<TSharedPtr<FModularTestRunLogNode>>> LogTree = Entry->LogTreeView.Pin();
	if (LogTree.IsValid())
	{
		LogTree->RequestTreeRefresh();
	}
}

bool SModularTestRunTabs::DoesLogNodePass(const FRunTabEntry& Entry, const FModularTestRunLogNode& Node)
{
	if (!Entry.LogScopeKey.IsEmpty() && Node.BroadcastKey != Entry.LogScopeKey)
	{
		return false;
	}

	return IsLogKindShown(Entry, Node.Kind);
}

void SModularTestRunTabs::OnManifestSelectionChanged(TSharedPtr<FManifestTreeItem> Item, ESelectInfo::Type SelectInfo, FRunTabEntryRef Entry)
{
	if (!Item.IsValid() || !Entry->Manifest.Rows.IsValidIndex(Item->RowIndex))
	{
		SetLogScope(Entry, FString());

		return;
	}

	const ModularTestRunnerUICore::FRunManifestRow& Row = Entry->Manifest.Rows[Item->RowIndex];

	SetLogScope(Entry, Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched ? Row.BroadcastKey : FString());
}

void SModularTestRunTabs::RouteTestState(const ModularTestRunnerUICore::FRunTestState& State)
{
	// Foreign automation runs fire the same hooks; only a tab's own dispatched keys may land.
	TSharedPtr<FRunTabEntry> LiveEntry = FindLiveEntry();

	// A live tab that dispatched this key owns its completions; the frozen fallback exists only for the window where
	// no live tab claims the key, which is where the deferred teardown report of a just-frozen run lands.
	if (!LiveEntry.IsValid() || !LiveEntry->DispatchedKeys.Contains(State.BroadcastKey))
	{
		// A row that already reported stays immutable; only a missing one is filled. Searched newest-first because
		// repeated runs of one test leave several tabs awaiting it, and the report belongs to the most recent.
		const double NowSeconds = FPlatformTime::Seconds();

		int32 OwningIndex = INDEX_NONE;
		for (int32 EntryIndex = RunTabEntries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			const FRunTabEntryRef& Entry = RunTabEntries[EntryIndex];
			if (Entry->bIsLive || !Entry->DispatchedKeys.Contains(State.BroadcastKey))
			{
				continue;
			}

			// Time-bounded: an unrelated later run reuses the same keys, and only this freeze's own deferred reports
			// arrive this close behind it, so a foreign run minutes later cannot rewrite run history. A newer run
			// dispatching inside that window is the ambiguous case, so the search stops at the newest awaiting tab.
			if (Entry->FrozenAtSeconds <= 0.0 || NowSeconds - Entry->FrozenAtSeconds > ModularTestRunTabs::Private::DeferredReportGraceSeconds)
			{
				continue;
			}

			// A row still owed a completion may receive this report; one that has them all stays immutable, which is
			// what keeps a frozen run's history intact.
			const ModularTestRunnerUICore::FRunManifestRow* ManifestRow = Entry->Manifest.Rows.FindByPredicate([&State](const ModularTestRunnerUICore::FRunManifestRow& Row) { return Row.BroadcastKey == State.BroadcastKey; });
			if (!ManifestRow)
			{
				continue;
			}

			const FModularTestRunRowState* RowState = Entry->RowStates.Find(State.BroadcastKey);
			if (!RowState || RowState->CompletionCount < ModularTestRunTabs::Private::RequiredCompletionsForRow(*ManifestRow, Entry->Config.RunCount))
			{
				OwningIndex = EntryIndex;
				break;
			}
		}

		if (OwningIndex != INDEX_NONE)
		{
			LiveEntry = RunTabEntries[OwningIndex];
		}
	}

	if (!LiveEntry.IsValid())
	{
		return;
	}

	if (!LiveEntry->DispatchedKeys.Contains(State.BroadcastKey))
	{
		return;
	}

	FModularTestRunRowState& RowState = LiveEntry->RowStates.FindOrAdd(State.BroadcastKey);
	RowState.LatestStatus = State.Status;

	if (State.Status == EAutomationState::InProcess)
	{
		return;
	}

	RowState.MergedStatus = ModularTestRunnerUICore::MergeTestStatus(RowState.MergedStatus, State.Status);
	RowState.bHasWarnings |= State.bHasWarnings;
	RowState.DurationSeconds = State.DurationSeconds;
	++RowState.CompletionCount;
	LiveEntry->bTallyDirty = true;

	// The first failure flips the tree to failure triage so later greens cannot bury it.
	if (State.Status == EAutomationState::Fail && !LiveEntry->bAutoEngagedProblems)
	{
		LiveEntry->bAutoEngagedProblems = true;
		LiveEntry->bProblemsOnly = true;
		LiveEntry->LensCollapsedGroupKeys.Reset();
	}

	// A problem landing mid-filter must appear without retoggling, and fresh durations re-rank a sorted view.
	const bool bProblemArrived = LiveEntry->bProblemsOnly && (State.Status == EAutomationState::Fail || State.bHasWarnings);
	if (bProblemArrived || LiveEntry->bSortByDuration)
	{
		RefreshManifestTreeFilter(LiveEntry.ToSharedRef());
	}

	// Only a loud pass has entries worth reading, and a later clean pass must not take them away.
	if (State.Status == EAutomationState::Fail || State.bHasWarnings)
	{
		RowState.Entries = State.Entries;
	}

	FString SkipReason;
	if (State.Status == EAutomationState::Skipped)
	{
		SkipReason = ModularTestRunTabs::Private::ExtractSkipReason(State.Entries);
	}

	// The reason holds only while the row still reads Skipped; a bare skip or a resolving pass must not keep a stale one.
	const bool bHadSkipReason = !RowState.SkipReason.IsEmpty();
	RowState.SkipReason = RowState.MergedStatus == EAutomationState::Skipped ? SkipReason : FString();

	// Only dispatched rows carry keys, so the key map lookup is complete.
	const TSharedPtr<FManifestTreeItem> RowItem = LiveEntry->TreeItemsByBroadcastKey.FindRef(State.BroadcastKey);
	const FString RowDisplayName = RowItem.IsValid() ? LiveEntry->Manifest.Rows[RowItem->RowIndex].DisplayName : State.BroadcastKey;

	FString StatusLabel = TEXT("Success");
	if (State.Status == EAutomationState::Fail)
	{
		StatusLabel = TEXT("Fail");
	}
	else if (State.Status == EAutomationState::Skipped)
	{
		StatusLabel = SkipReason.IsEmpty() ? FString(TEXT("Skipped")) : FString::Printf(TEXT("Skipped - %ls"), *SkipReason);
	}

	const TSharedPtr<FModularTestRunLogNode> GroupNode = MakeShared<FModularTestRunLogNode>();
	GroupNode->TimeStamp = FDateTime::Now().ToString(TEXT("%H:%M:%S"));
	GroupNode->Severity = State.Status == EAutomationState::Fail ? EAutomationEventType::Error : (State.bHasWarnings ? EAutomationEventType::Warning : EAutomationEventType::Info);
	GroupNode->Kind = ModularTestRunTabs::Private::ClassifyCompletion(State.Status, State.bHasWarnings);
	GroupNode->Text = FString::Printf(TEXT("%ls: %ls (%.2fs)"), *RowDisplayName, *StatusLabel, State.DurationSeconds);
	GroupNode->BroadcastKey = State.BroadcastKey;

	// Failures open so their entries read at a glance; passes fold to keep the stream scannable.
	GroupNode->bDefaultExpanded = State.Status == EAutomationState::Fail;

	// One chatty completion cannot own the whole ring; the tail row says what was cut.
	const int32 ChildEntryCount = FMath::Min(State.Entries.Num(), ModularTestRunTabs::Private::RunLogEntriesPerGroupCap);
	for (int32 EntryIndex = 0; EntryIndex < ChildEntryCount; ++EntryIndex)
	{
		const FTestLogMessage& EntryMessage = State.Entries[EntryIndex];

		const TSharedPtr<FModularTestRunLogNode> ChildNode = MakeShared<FModularTestRunLogNode>();
		ChildNode->TimeStamp = GroupNode->TimeStamp;
		ChildNode->Severity = EntryMessage.Type;
		ChildNode->Kind = GroupNode->Kind;
		ChildNode->Text = EntryMessage.Text;
		ChildNode->BroadcastKey = State.BroadcastKey;
		GroupNode->Children.Add(ChildNode);
	}

	if (State.Entries.Num() > ChildEntryCount)
	{
		const TSharedPtr<FModularTestRunLogNode> OverflowNode = MakeShared<FModularTestRunLogNode>();
		OverflowNode->TimeStamp = GroupNode->TimeStamp;
		OverflowNode->Kind = GroupNode->Kind;
		OverflowNode->Text = FString::Printf(TEXT("%d more entries"), State.Entries.Num() - ChildEntryCount);
		OverflowNode->BroadcastKey = State.BroadcastKey;
		GroupNode->Children.Add(OverflowNode);
	}

	// The tree owns failure reading, so a loud completion hangs its entry page under the row that produced it.
	const bool bHangSkipPage = !RowState.SkipReason.IsEmpty();
	if (RowItem.IsValid() && (State.Status == EAutomationState::Fail || State.bHasWarnings))
	{
		TArray<TSharedPtr<FModularTestRunLogNode>> ManifestDetailChildren = GroupNode->Children;
		int32 ManifestDetailTotalCount = State.Entries.Num();

		// The row's own label already leads with the first error; the expanded page must not repeat it.
		if (State.Status == EAutomationState::Fail)
		{
			const int32 DuplicateIndex = ManifestDetailChildren.IndexOfByPredicate([](const TSharedPtr<FModularTestRunLogNode>& Child) { return Child->Severity == EAutomationEventType::Error; });
			if (DuplicateIndex != INDEX_NONE)
			{
				ManifestDetailChildren.RemoveAt(DuplicateIndex);
				--ManifestDetailTotalCount;
			}
		}

		SetRowDetailPage(LiveEntry.ToSharedRef(), RowItem, ManifestDetailChildren, ManifestDetailTotalCount);

		if (State.Status == EAutomationState::Fail)
		{
			// The triage lens brings the failure into view; the row just opens its entries for reading.
			const TSharedPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = LiveEntry->ManifestTreeView.Pin();
			if (ManifestTree.IsValid())
			{
				ManifestTree->SetItemExpansion(RowItem, true);
			}
		}
	}
	else if (RowItem.IsValid() && bHangSkipPage)
	{
		// The marker alone: the executor appends it last, and the head-sliced entry page would cut the one line that matters.
		const TSharedPtr<FModularTestRunLogNode> MarkerNode = MakeShared<FModularTestRunLogNode>();
		MarkerNode->TimeStamp = GroupNode->TimeStamp;
		MarkerNode->Kind = GroupNode->Kind;
		MarkerNode->Text = FString::Printf(TEXT("Skipped: %ls"), *RowState.SkipReason);
		MarkerNode->BroadcastKey = State.BroadcastKey;

		SetRowDetailPage(LiveEntry.ToSharedRef(), RowItem, { MarkerNode }, 1);
	}
	else if (RowItem.IsValid() && bHadSkipReason)
	{
		// A resolving pass takes the stale skip page with it; the glyph and the page must not disagree.
		SetRowDetailPage(LiveEntry.ToSharedRef(), RowItem, {}, 0);
	}

	AppendLogNode(LiveEntry.ToSharedRef(), GroupNode);
}

void SModularTestRunTabs::UpdateLiveProgress(const FModularTestLiveStatus& Snapshot)
{
	// A run this window never started has no live entry, so its progress is dropped rather than misrouted.
	const TSharedPtr<FRunTabEntry> LiveEntry = FindLiveEntry();
	if (!LiveEntry.IsValid())
	{
		return;
	}

	// A Session Frontend or command-line run drives this same channel, and its run clock is the only thing that tells it apart.
	if (LiveEntry->bAdoptedRunStart && Snapshot.RunStartSeconds != LiveEntry->LiveStartSeconds)
	{
		return;
	}

	LiveEntry->CompletedTests = Snapshot.CompletedTests;
	LiveEntry->TotalTests = Snapshot.TotalTests;
	LiveEntry->CompletedPasses = Snapshot.CompletedPasses;
	LiveEntry->PhaseDisplayName = Snapshot.PhaseDisplayName;
	LiveEntry->bHasSeenRunningSnapshot = true;

	// The run clock predates the accept when a dispatch lags; adopt it once so elapsed reads the run, not the tab.
	if (!LiveEntry->bAdoptedRunStart && Snapshot.RunStartSeconds > 0.0)
	{
		LiveEntry->LiveStartSeconds = Snapshot.RunStartSeconds;
		LiveEntry->bAdoptedRunStart = true;
	}

	const FString PreviousTestPath = LiveEntry->LiveSnapshot.CurrentTestPath;
	const bool bCurrentTestChanged = PreviousTestPath != Snapshot.CurrentTestPath;
	LiveEntry->LiveSnapshot = Snapshot;

	if (bCurrentTestChanged)
	{
		const TSharedPtr<STreeView<TSharedPtr<FManifestTreeItem>>> ManifestTree = LiveEntry->ManifestTreeView.Pin();
		const TSharedPtr<FManifestTreeItem> LiveItem = LiveEntry->TreeItemsByRegisteredPath.FindRef(Snapshot.CurrentTestPath);

		if (ManifestTree.IsValid() && LiveItem.IsValid())
		{
			// A folded group cannot show its spotlight, so the run opens the group it is inside.
			// Under a lens the user curates the folds, and expanding the hidden original wipes that memory.
			if (!IsLensActive(*LiveEntry))
			{
				for (const TSharedPtr<FManifestTreeItem>& Group : LiveEntry->ManifestTreeRoots)
				{
					if (Group->Children.Contains(LiveItem))
					{
						ManifestTree->SetItemExpansion(Group, true);

						break;
					}
				}
			}

			// Follow the run only while the user is following it; never yank them off a row they scrolled away to read.
			const TSharedPtr<FManifestTreeItem> PreviousItem = LiveEntry->TreeItemsByRegisteredPath.FindRef(PreviousTestPath);
			if (!PreviousItem.IsValid() || ManifestTree->IsItemVisible(PreviousItem))
			{
				ManifestTree->RequestScrollIntoView(LiveItem);
			}
		}
	}
}

bool SModularTestRunTabs::HasLiveTabSeenRun() const
{
	const TSharedPtr<FRunTabEntry> LiveEntry = FindLiveEntry();

	return LiveEntry.IsValid() && LiveEntry->bHasSeenRunningSnapshot;
}

bool SModularTestRunTabs::DoesActiveTabOwnLiveRun(const FModularTestLiveStatus& Snapshot) const
{
	const TSharedPtr<FRunTabEntry> ForegroundEntry = FindForegroundEntry();
	if (!ForegroundEntry.IsValid() || !ForegroundEntry->bIsLive)
	{
		return false;
	}

	// An unadopted live tab claims the next run clock it sees.
	return !ForegroundEntry->bAdoptedRunStart || Snapshot.RunStartSeconds == ForegroundEntry->LiveStartSeconds;
}

TSharedPtr<SModularTestRunTabs::FRunTabEntry> SModularTestRunTabs::FindForegroundEntry() const
{
	for (const FRunTabEntryRef& Entry : RunTabEntries)
	{
		const TSharedPtr<SDockTab> DockTab = Entry->DockTab.Pin();

		if (DockTab.IsValid() && DockTab->IsForeground())
		{
			return Entry;
		}
	}

	return nullptr;
}

TSharedPtr<SDockTab> SModularTestRunTabs::FindForegroundTab() const
{
	const TSharedPtr<FRunTabEntry> ForegroundEntry = FindForegroundEntry();

	return ForegroundEntry.IsValid() ? ForegroundEntry->DockTab.Pin() : RunAreaTabManager->FindExistingLiveTab(TestsTabId);
}

void SModularTestRunTabs::FreezeLiveTab()
{
	const TSharedPtr<FRunTabEntry> LiveEntry = FindLiveEntry();
	if (!LiveEntry.IsValid())
	{
		return;
	}

	LiveEntry->FrozenAtSeconds = FPlatformTime::Seconds();
	LiveEntry->bIsLive = false;
}

TSharedPtr<SModularTestRunTabs::FRunTabEntry> SModularTestRunTabs::FindLiveEntry() const
{
	for (const FRunTabEntryRef& Entry : RunTabEntries)
	{
		if (Entry->bIsLive)
		{
			return Entry;
		}
	}

	return nullptr;
}

void SModularTestRunTabs::SelectTestsTab()
{
	RunAreaTabManager->TryInvokeTab(TestsTabId);
}

void SModularTestRunTabs::SelectRunTab(const FRunTabEntryRef& Entry)
{
	if (const TSharedPtr<SDockTab> DockTab = Entry->DockTab.Pin())
	{
		DockTab->ActivateInParent(ETabActivationCause::SetDirectly);
	}
}

bool SModularTestRunTabs::CanCloseRunTab(FRunTabEntryRef Entry) const
{
	// A dispatch the runner refuses async never reports and never clears the run flag, so a tab that has not reported stays disposable by hand.
	return !Entry->bIsLive || !Entry->bHasSeenRunningSnapshot;
}

void SModularTestRunTabs::HandleRunDockTabClosed(TSharedRef<SDockTab> ClosedTab)
{
	const int32 EntryIndex = RunTabEntries.IndexOfByPredicate([&ClosedTab](const FRunTabEntryRef& Entry)
	{
		return Entry->DockTab.Pin() == ClosedTab;
	});

	if (EntryIndex == INDEX_NONE)
	{
		return;
	}

	const FRunTabEntryRef ClosedEntry = RunTabEntries[EntryIndex];

	if (ClosedEntry->bQueued && ClosedEntry->Manifest.QueueId != INDEX_NONE)
	{
		OnDequeueRequested.ExecuteIfBound(ClosedEntry->Manifest.QueueId);
	}

	RunTabEntries.RemoveAt(EntryIndex);

	RenumberQueuedTabHeaders();
}

TSharedRef<SWidget> SModularTestRunTabs::BuildRunTabPanel(const FRunTabEntryRef& Entry)
{
	// A zero count carries no news, so it reads subdued; the remainder chips have nothing to say at zero and go away.
	const auto MakeChipText = [Entry](const FText& Label, const FSlateColor& LoudColor, const TFunction<int32(const FModularTestRunTabTally&)>& SelectCount) -> TSharedRef<SWidget>
	{
		return SNew(STextBlock)
			.Text_Lambda([Entry, Label, SelectCount]()
			{
				return FText::FormatOrdered(LOCTEXT("RunTabTallyChip", "{0} {1}"), SelectCount(ResolveRunTabTally(Entry)), Label);
			})
			.ColorAndOpacity_Lambda([Entry, LoudColor, SelectCount]() -> FSlateColor
			{
				return SelectCount(ResolveRunTabTally(Entry)) > 0 ? LoudColor : FSlateColor::UseSubduedForeground();
			});
	};

	const auto MakeTallyChip = [Entry, MakeChipText](const FText& Label, const FSlateColor& LoudColor, const TFunction<int32(const FModularTestRunTabTally&)>& SelectCount, bool bHideWhenZero) -> TSharedRef<SWidget>
	{
		const TSharedRef<SWidget> ChipText = MakeChipText(Label, LoudColor, SelectCount);

		ChipText->SetVisibility(TAttribute<EVisibility>::CreateLambda([Entry, SelectCount, bHideWhenZero]()
		{
			return bHideWhenZero && SelectCount(ResolveRunTabTally(Entry)) == 0 ? EVisibility::Collapsed : EVisibility::Visible;
		}));

		return ChipText;
	};

	// Failing and warning rows are what the filter can show, so their chips carry the toggle.
	const auto MakeProblemChip = [this, Entry, MakeChipText](const FText& Label, const FSlateColor& LoudColor, const TFunction<int32(const FModularTestRunTabTally&)>& SelectCount) -> TSharedRef<SWidget>
	{
		return SNew(SCheckBox)
			.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
			.ToolTipText(LOCTEXT("RunTabProblemChipTooltip", "Show only failing and warning rows"))
			.IsChecked_Lambda([Entry]()
			{
				return Entry->bProblemsOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged(this, &SModularTestRunTabs::OnProblemsOnlyToggled, Entry)
			[
				MakeChipText(Label, LoudColor, SelectCount)
			];
	};

	const TSharedRef<SExpandableArea> TimelineDrawer = SNew(SExpandableArea)
		.InitiallyCollapsed(true)
		.HeaderContent()
		[
			SNew(STextBlock)
			.Text_Lambda([Entry]()
			{
				return FText::FormatOrdered(LOCTEXT("RunTabTimelineHeader", "Timeline ({0} events)"), Entry->LogNodes.Num());
			})
		]
		.BodyContent()
		[
			SNew(SBox)
			.MaxDesiredHeight(240.f)
			[
				BuildRunLog(Entry)
			]
		];

	Entry->TimelineDrawer = TimelineDrawer;

	return SNew(SBorder)
	.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
	.Padding(8.f)
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([Entry]() { return Entry->HeaderText; })
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SModularTestRunTabs::GetRunTabOutcomeText, Entry)
				.ColorAndOpacity(this, &SModularTestRunTabs::GetRunTabOutcomeColor, Entry)
				.Visibility(this, &SModularTestRunTabs::GetRunTabOutcomeVisibility, Entry)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SModularTestRunTabs::GetRunTabProgressText, Entry)
				.Visibility(this, &SModularTestRunTabs::GetRunTabProgressVisibility, Entry)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SModularTestRunTabs::GetRunTabElapsedText, Entry)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(16.f, 0.f, 0.f, 0.f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					// Warn rows are passing rows, so the overlay reads inside the passed count rather than beside it.
					SNew(STextBlock)
					.Text_Lambda([Entry]()
					{
						const FModularTestRunTabTally& Tally = ResolveRunTabTally(Entry);

						return FText::FormatOrdered(LOCTEXT("RunTabChipPassedMerged", "{0} passed"), Tally.Passed + Tally.Warned);
					})
					.ColorAndOpacity_Lambda([Entry]() -> FSlateColor
					{
						const FModularTestRunTabTally& Tally = ResolveRunTabTally(Entry);

						return Tally.Passed + Tally.Warned > 0 ? FSlateColor(FStyleColors::AccentGreen) : FSlateColor::UseSubduedForeground();
					})
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					// The warn overlay is the only place warns surface, so it carries the problems filter too.
					SNew(SCheckBox)
					.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
					.ToolTipText(LOCTEXT("RunTabProblemChipTooltip", "Show only failing and warning rows"))
					.Visibility_Lambda([Entry]() { return ResolveRunTabTally(Entry).Warned > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
					.IsChecked_Lambda([Entry]()
					{
						return Entry->bProblemsOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged(this, &SModularTestRunTabs::OnProblemsOnlyToggled, Entry)
					[
						SNew(STextBlock)
						.Text_Lambda([Entry]() { return FText::FormatOrdered(LOCTEXT("RunTabChipWarnOverlay", "({0} warn)"), ResolveRunTabTally(Entry).Warned); })
						.ColorAndOpacity(FStyleColors::Warning)
					]
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					MakeProblemChip(LOCTEXT("RunTabChipFailed", "failed"), FStyleColors::Error, [](const FModularTestRunTabTally& Tally) { return Tally.Failed; })
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					MakeTallyChip(LOCTEXT("RunTabChipSkipped", "skipped"), FSlateColor::UseSubduedForeground(), [](const FModularTestRunTabTally& Tally) { return Tally.Skipped; }, /*bHideWhenZero*/ false)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					MakeTallyChip(LOCTEXT("RunTabChipNotRun", "not run"), FStyleColors::Warning, [](const FModularTestRunTabTally& Tally) { return Tally.NotRun; }, /*bHideWhenZero*/ true)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					MakeTallyChip(LOCTEXT("RunTabChipExcluded", "excluded"), FSlateColor::UseSubduedForeground(), [](const FModularTestRunTabTally& Tally) { return Tally.Excluded; }, /*bHideWhenZero*/ true)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					MakeTallyChip(LOCTEXT("RunTabChipNameCollision", "name collision"), FStyleColors::Warning, [](const FModularTestRunTabTally& Tally) { return Tally.CollisionExcluded; }, /*bHideWhenZero*/ true)
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("StopRunButton", "Stop"))
				.ToolTipText(LOCTEXT("StopRunTooltip", "Stop this run"))
				.Visibility(this, &SModularTestRunTabs::GetStopButtonVisibility, Entry)
				.OnClicked(this, &SModularTestRunTabs::OnStopClicked)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("RerunButton", "Re-run"))
				.ToolTipText(LOCTEXT("RerunTooltip", "Run this tab's exact set again"))
				.Visibility(this, &SModularTestRunTabs::GetRerunVisibility, Entry)
				.IsEnabled_Lambda([this]() { return !IsRerunEnabledAttribute.IsSet() || IsRerunEnabledAttribute.Get(); })
				.OnClicked(this, &SModularTestRunTabs::OnRerunClicked, Entry)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("RerunFailedButton", "Re-run failed"))
				.ToolTipText(LOCTEXT("RerunFailedTooltip", "Run this tab's failures again; a failed suite phase re-runs its whole suite"))
				.Visibility(this, &SModularTestRunTabs::GetRerunFailedVisibility, Entry)
				.IsEnabled_Lambda([this]() { return !IsRerunEnabledAttribute.IsSet() || IsRerunEnabledAttribute.Get(); })
				.OnClicked(this, &SModularTestRunTabs::OnRerunFailedClicked, Entry)
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(SProgressBar)
			.Percent_Lambda([Entry]() -> TOptional<float>
			{
				return ModularTestRunnerUICore::ComputeRunFraction(Entry->CompletedTests, Entry->TotalTests);
			})
			.Visibility(this, &SModularTestRunTabs::GetRunTabProgressVisibility, Entry)
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(STextBlock)
			.Text_Lambda([Entry]() { return FText::FromString(Entry->LiveSnapshot.DetailText); })
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Visibility_Lambda([Entry]() { return Entry->bIsLive && !Entry->LiveSnapshot.DetailText.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(SSearchBox)
				.HintText(LOCTEXT("RunTabSearchHint", "Filter tests"))
				.OnTextChanged(this, &SModularTestRunTabs::OnTreeSearchTextChanged, Entry)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SCheckBox)
				.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
				.ToolTipText(LOCTEXT("RunTabSortTooltip", "Rank tests by duration, slowest first"))
				.IsChecked_Lambda([Entry]() { return Entry->bSortByDuration ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged(this, &SModularTestRunTabs::OnSortByDurationToggled, Entry)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("RunTabSortSlowest", "Slowest first"))
				]
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			// Auto-engaged triage is a mode the user never clicked; the banner says so and offers the way out.
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(FMargin(6.f, 3.f))
			.Visibility_Lambda([Entry]() { return Entry->bProblemsOnly ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.ColorAndOpacity(FStyleColors::Warning)
					.Text_Lambda([Entry]() { return ComputeTriageBannerText(Entry); })
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 0.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("RunTabTriageShowAll", "Show all"))
					.OnClicked_Lambda([this, Entry]()
					{
						OnProblemsOnlyToggled(ECheckBoxState::Unchecked, Entry);

						return FReply::Handled();
					})
				]
			]
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			BuildManifestTree(Entry)
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			TimelineDrawer
		]
	];
}

TSharedRef<SDockTab> SModularTestRunTabs::SpawnRunDockTab(const FRunTabEntryRef& Entry)
{
	const TSharedRef<SDockTab> RunTab = SNew(SDockTab)
		.TabRole(ETabRole::DocumentTab)
		.Label(TAttribute<FText>::CreateSP(this, &SModularTestRunTabs::GetRunTabLabelText, Entry))
		.ToolTipText(TAttribute<FText>::CreateSP(this, &SModularTestRunTabs::GetRunTabTooltipText, Entry))
		.OnCanCloseTab(SDockTab::FCanCloseTab::CreateSP(this, &SModularTestRunTabs::CanCloseRunTab, Entry))
		[
			BuildRunTabPanel(Entry)
		];

	RunTab->SetTabLabelSuffix(TAttribute<FText>::CreateSP(this, &SModularTestRunTabs::GetRunTabCountsText, Entry));
	RunTab->SetTabIcon(TAttribute<const FSlateBrush*>::CreateSP(this, &SModularTestRunTabs::GetRunTabOutcomeBrush, Entry));
	RunTab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(this, &SModularTestRunTabs::HandleRunDockTabClosed));

	Entry->DockTab = RunTab;

	return RunTab;
}

void SModularTestRunTabs::InsertRunDockTab(const FRunTabEntryRef& Entry)
{
	// The insert foregrounds whatever it opens, and a parked run must not take the screen from the run that is reporting.
	const TSharedPtr<SDockTab> ForegroundBeforeInsert = Entry->bQueued ? FindForegroundTab() : nullptr;

	// A queued arrival never carries an origin: AddQueuedTab is unreachable from a rerun click.
	const ModularTestRunTabs::Private::FOriginStackSearch OriginSearch(PendingInsertOrigin.Pin());

	RunAreaTabManager->InsertNewDocumentTab(RunTabPlaceholderId, OriginSearch, SpawnRunDockTab(Entry));

	if (ForegroundBeforeInsert.IsValid())
	{
		ForegroundBeforeInsert->ActivateInParent(ETabActivationCause::SetDirectly);
	}
}

FText SModularTestRunTabs::GetRunTabLabelText(FRunTabEntryRef Entry) const
{
	if (!Entry->bQueued)
	{
		return FText::FromString(Entry->Label);
	}

	int32 QueuedPosition = 0;
	for (const FRunTabEntryRef& Candidate : RunTabEntries)
	{
		if (Candidate->bQueued)
		{
			++QueuedPosition;
		}

		if (Candidate == Entry)
		{
			break;
		}
	}

	return FText::FormatOrdered(LOCTEXT("QueuedRunTabLabel", "({0}) {1}"), QueuedPosition, FText::FromString(Entry->Label));
}

FText SModularTestRunTabs::GetRunTabCountsText(FRunTabEntryRef Entry) const
{
	// The dock's suffix slot is AutoWidth with no overflow policy, so only the counts belong here; the verbose line reads from the panel and the tooltip.
	if (!Entry->bIsLive || Entry->TotalTests <= 0)
	{
		return FText::GetEmpty();
	}

	// Printf, not FText::AsNumber: digit grouping would widen this slot.
	return FText::FromString(FString::Printf(TEXT(" %d/%d"), Entry->CompletedTests, Entry->TotalTests));
}

FText SModularTestRunTabs::GetRunTabTooltipText(FRunTabEntryRef Entry) const
{
	// The label elides in the tab well, so the tooltip is the only surface carrying the whole name beside the run's own line.
	const FText DetailText = Entry->bIsLive ? GetRunTabProgressText(Entry) : GetRunTabElapsedText(Entry);

	if (DetailText.IsEmpty())
	{
		return GetRunTabLabelText(Entry);
	}

	return FText::FormatOrdered(LOCTEXT("RunTabTooltip", "{0} - {1}"), GetRunTabLabelText(Entry), DetailText);
}

FText SModularTestRunTabs::GetRunTabProgressText(FRunTabEntryRef Entry) const
{
	// The line tracks a run in flight; a finished run reads from the outcome badge, the chips and the tree.
	if (!Entry->bIsLive)
	{
		return FText::GetEmpty();
	}

	if (Entry->TotalTests <= 0)
	{
		return LOCTEXT("RunTabWaiting", "Waiting for the run to start...");
	}

	const FText CountsText = FText::FromString(ModularTestRunnerUICore::FormatRunTabProgress(Entry->CompletedTests, Entry->TotalTests, Entry->Config.RunCount, Entry->CompletedPasses));

	if (Entry->PhaseDisplayName.IsEmpty())
	{
		return CountsText;
	}

	return FText::FormatOrdered(LOCTEXT("RunTabCountsWithPhase", "{0} - {1}"), CountsText, FText::FromString(Entry->PhaseDisplayName));
}

EVisibility SModularTestRunTabs::GetRunTabProgressVisibility(FRunTabEntryRef Entry) const
{
	return Entry->bIsLive ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SModularTestRunTabs::GetRunTabElapsedText(FRunTabEntryRef Entry) const
{
	// A run that has not started owns no clock; its stamp lands at dispatch.
	if (Entry->bQueued)
	{
		return FText::GetEmpty();
	}

	if (!Entry->bIsLive)
	{
		// The reported span is this tab's own dispatch to its freeze; the executor's clock starts later and the live clock can adopt an earlier run's start.
		const bool bOwnsDispatchStamp = Entry->DispatchedAtSeconds > 0.0;
		const double FinalSeconds = bOwnsDispatchStamp ? Entry->FrozenAtSeconds - Entry->DispatchedAtSeconds : Entry->TerminalDurationSeconds;

		return FText::FormatOrdered(LOCTEXT("RunTabTook", "Took {0}s"), FMath::RoundToInt32(FinalSeconds));
	}

	return FText::FormatOrdered(LOCTEXT("RunTabElapsed", "Elapsed: {0}s"), FMath::RoundToInt32(FPlatformTime::Seconds() - Entry->LiveStartSeconds));
}

FText SModularTestRunTabs::GetRunTabOutcomeText(FRunTabEntryRef Entry) const
{
	if (!Entry->bHasTerminalOutcome)
	{
		return FText::GetEmpty();
	}

	return FText::FromString(ModularTestRunnerUICore::DescribeRunOutcome(Entry->TerminalOutcome));
}

FSlateColor SModularTestRunTabs::GetRunTabOutcomeColor(FRunTabEntryRef Entry) const
{
	return ModularTestRunTabs::Private::MapOutcomeToColor(Entry->TerminalOutcome);
}

EVisibility SModularTestRunTabs::GetRunTabOutcomeVisibility(FRunTabEntryRef Entry) const
{
	return Entry->bHasTerminalOutcome ? EVisibility::Visible : EVisibility::Collapsed;
}

const FSlateBrush* SModularTestRunTabs::GetRunTabOutcomeBrush(FRunTabEntryRef Entry) const
{
	// A run that never reported its outcome still froze, so the rows it did collect stand in for one.
	if (Entry->bHasTerminalOutcome)
	{
		return ModularTestRunnerUICore::GetTestStatusBrush(ModularTestRunTabs::Private::MapOutcomeToStatus(Entry->TerminalOutcome));
	}

	const FModularTestRunTabTally& Tally = ResolveRunTabTally(Entry);

	EAutomationState Outcome = EAutomationState::NotRun;
	if (Tally.Failed > 0)
	{
		Outcome = EAutomationState::Fail;
	}
	else if (Entry->bIsLive)
	{
		// Passes accumulate from the first result, so a live tab would claim success with tests still queued.
		Outcome = EAutomationState::InProcess;
	}
	else if (Tally.Passed + Tally.Warned + Tally.Skipped > 0)
	{
		Outcome = EAutomationState::Success;
	}

	return ModularTestRunnerUICore::GetTestStatusBrush(Outcome);
}

EVisibility SModularTestRunTabs::GetStopButtonVisibility(FRunTabEntryRef Entry) const
{
	return Entry->bIsLive ? EVisibility::Visible : EVisibility::Collapsed;
}

FReply SModularTestRunTabs::OnStopClicked()
{
	OnStopRunRequested.ExecuteIfBound();

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
