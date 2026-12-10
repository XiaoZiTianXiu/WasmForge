// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestViewModel.h"

#include "Containers/Ticker.h"

#if WITH_MODULAR_TEST_RUNNER
#include "ModularTestRunner.h"
#include "ModularTestScheduler.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestLog.h"
#include "ModularTestRunnerUICore.h"
#include "ModularTestSuite.h"
#include "TestItemDetails.h"
#include "TestItems.h"

#include "Containers/VersePath.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopedSlowTask.h"
#include "ModularTestConfigRegistry.h"
#include "MTFPluginMount.h"
#include "MTFTimeoutTypes.h"

namespace ModularTestViewModel::Private
{
	struct FCheckedTestsCollector : ITestItemVisitor
	{
		TSet<FString> CheckedPluginNames = {};
		TArray<TSharedPtr<FTestItemBase>> CheckedTests = {};

		virtual void Visit(TSharedRef<FTestCaseItem> Item) override
		{
			if (Item->IsChecked())
			{
				CheckedTests.Add(Item);
				if (!Item->GetPluginName().IsEmpty())
				{
					CheckedPluginNames.Add(Item->GetPluginName());
				}
			}
		}
	};

	FString ReadGlobalTagFilter()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Automation.TestTagGlobalFilter")))
		{
			return CVar->GetString();
		}

		return FString();
	}

	bool HasAnyMountedCompanion(const FModularTestConfig& Config, const TMap<UE::Core::FVersePath, FString>& VersePathToName)
	{
		for (const FModularTestConfigEntry& Entry : Config.Entries)
		{
			const FString ResolvedName = ModularTestRunnerUICore::ResolveRefToLocalPluginName(Entry.TestPlugin, VersePathToName);
			if (ResolvedName.IsEmpty())
			{
				continue;
			}

			TSharedPtr<IPlugin> CompanionPlugin = IPluginManager::Get().FindPlugin(ResolvedName);
			if (CompanionPlugin.IsValid() && CompanionPlugin->IsEnabled() && CompanionPlugin->IsMounted())
			{
				return true;
			}
		}
		return false;
	}

	TArray<FString> MakeCompanionEntryStrings(const FModularTestConfig& Config)
	{
		TArray<FString> Entries;
		Entries.Reserve(Config.Entries.Num());
		for (const FModularTestConfigEntry& Entry : Config.Entries)
		{
			Entries.Add(Entry.TestPlugin.ToString());
		}
		return Entries;
	}

	constexpr FStringView WindowConfigSection = TEXTVIEW("ModularTestRunnerWindow");
	constexpr FStringView SelectedBackendConfigKey = TEXTVIEW("SelectedBackend");
	constexpr FStringView RunCountConfigKey = TEXTVIEW("RunConfigRunCount");

	bool LoadBackendFromConfig(EMTFBackend& OutBackend)
	{
		FString StoredValue;
		if (!GConfig->GetString(WindowConfigSection.GetData(), SelectedBackendConfigKey.GetData(), StoredValue, GEditorPerProjectIni))
		{
			return false;
		}

		if (StoredValue.Equals(LexToString(EMTFBackend::MultiProcess), ESearchCase::IgnoreCase))
		{
			OutBackend = EMTFBackend::MultiProcess;
			return true;
		}

		if (StoredValue.Equals(LexToString(EMTFBackend::InProcess), ESearchCase::IgnoreCase))
		{
			OutBackend = EMTFBackend::InProcess;
			return true;
		}

		return false;
	}

	void SaveBackendToConfig(EMTFBackend Backend)
	{
		GConfig->SetString(WindowConfigSection.GetData(), SelectedBackendConfigKey.GetData(), LexToString(Backend), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	constexpr FStringView ResolutionPreferenceConfigKey = TEXTVIEW("ResolutionPreference");

	bool LoadResolutionPreferenceFromConfig(EModularTestResolutionPreference& OutPreference)
	{
		FString StoredValue;
		return GConfig->GetString(WindowConfigSection.GetData(), ResolutionPreferenceConfigKey.GetData(), StoredValue, GEditorPerProjectIni)
			&& UE::MTF::TryParseResolutionPreference(StoredValue, OutPreference);
	}

	void SaveResolutionPreferenceToConfig(EModularTestResolutionPreference Preference)
	{
		GConfig->SetString(WindowConfigSection.GetData(), ResolutionPreferenceConfigKey.GetData(), LexToString(Preference), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	bool LoadRunCountFromConfig(int32& OutRunCount)
	{
		return GConfig->GetInt(WindowConfigSection.GetData(), RunCountConfigKey.GetData(), OutRunCount, GEditorPerProjectIni);
	}

	void SaveRunCountToConfig(int32 RunCount)
	{
		GConfig->SetInt(WindowConfigSection.GetData(), RunCountConfigKey.GetData(), RunCount, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	constexpr FStringView TestDependenciesConfigKey = TEXTVIEW("RunConfigTestDependencies");
	constexpr FStringView SuspendTimeoutsConfigKey = TEXTVIEW("RunConfigSuspendTimeouts");
	constexpr FStringView TimeoutScaleConfigKey = TEXTVIEW("RunConfigTimeoutScale");
	constexpr FStringView RecycleEnvConfigKey = TEXTVIEW("RunConfigRecycleEnv");

	// An absent key is an unset knob, so the optional loads never write a default into the out-param.
	void LoadAdvancedRunOptionsFromConfig(bool& OutTestDependencies, bool& OutSuspendTimeouts, TOptional<double>& OutTimeoutScale, TOptional<bool>& OutRecycleEnv)
	{
		GConfig->GetBool(WindowConfigSection.GetData(), TestDependenciesConfigKey.GetData(), OutTestDependencies, GEditorPerProjectIni);
		GConfig->GetBool(WindowConfigSection.GetData(), SuspendTimeoutsConfigKey.GetData(), OutSuspendTimeouts, GEditorPerProjectIni);

		// A hand-edited ini bypasses the spinbox bounds, and an unclamped huge or inf scale silently disables every timeout.
		double StoredScale = 0.0;
		if (GConfig->GetDouble(WindowConfigSection.GetData(), TimeoutScaleConfigKey.GetData(), StoredScale, GEditorPerProjectIni) && StoredScale > 0.0)
		{
			OutTimeoutScale = FMath::Clamp(StoredScale, ModularTestRunnerUICore::MinTimeoutScale, ModularTestRunnerUICore::MaxTimeoutScale);
		}

		bool bStoredRecycle = false;
		if (GConfig->GetBool(WindowConfigSection.GetData(), RecycleEnvConfigKey.GetData(), bStoredRecycle, GEditorPerProjectIni))
		{
			OutRecycleEnv = bStoredRecycle;
		}
	}

	void SaveAdvancedRunOptionsToConfig(bool bTestDependencies, bool bSuspendTimeouts, const TOptional<double>& TimeoutScale, const TOptional<bool>& RecycleEnv)
	{
		GConfig->SetBool(WindowConfigSection.GetData(), TestDependenciesConfigKey.GetData(), bTestDependencies, GEditorPerProjectIni);
		GConfig->SetBool(WindowConfigSection.GetData(), SuspendTimeoutsConfigKey.GetData(), bSuspendTimeouts, GEditorPerProjectIni);

		// Unset knobs delete their key so the next hydration reads them as unset rather than as a stored default.
		if (TimeoutScale.IsSet())
		{
			GConfig->SetDouble(WindowConfigSection.GetData(), TimeoutScaleConfigKey.GetData(), TimeoutScale.GetValue(), GEditorPerProjectIni);
		}
		else
		{
			GConfig->RemoveKey(WindowConfigSection.GetData(), TimeoutScaleConfigKey.GetData(), GEditorPerProjectIni);
		}

		if (RecycleEnv.IsSet())
		{
			GConfig->SetBool(WindowConfigSection.GetData(), RecycleEnvConfigKey.GetData(), RecycleEnv.GetValue(), GEditorPerProjectIni);
		}
		else
		{
			GConfig->RemoveKey(WindowConfigSection.GetData(), RecycleEnvConfigKey.GetData(), GEditorPerProjectIni);
		}

		GConfig->Flush(false, GEditorPerProjectIni);
	}
}

struct FItemDetailsVisitor : ITestItemVisitor
{
	TWeakObjectPtr<> DetailsObject;

	FItemDetailsVisitor()
		: DetailsObject(nullptr)
		, PluginObject(NewObject<UPluginDetailsObject>())
		, SuiteObject(NewObject<USuiteDetailsObject>())
		, TestCaseObject(NewObject<UTestCaseDetailsObject>()) {}

	virtual void Visit(TSharedRef<FPluginItem> Item) override
	{
		PluginObject->Details = Item->GetDetails();
		DetailsObject = PluginObject.Get();
	}

	virtual void Visit(TSharedRef<FSuiteItem> Item) override
	{
		SuiteObject->Details = Item->GetDetails();
		DetailsObject = SuiteObject.Get();
	}

	virtual void Visit(TSharedRef<FTestCaseItem> Item) override
	{
		TestCaseObject->Details = Item->GetDetails();
		DetailsObject = TestCaseObject.Get();
	}

private:
	TStrongObjectPtr<UPluginDetailsObject> PluginObject;
	TStrongObjectPtr<USuiteDetailsObject> SuiteObject;
	TStrongObjectPtr<UTestCaseDetailsObject> TestCaseObject;
};

FModularTestViewModel::FModularTestViewModel() 
	: ItemDetailsVisitor(MakeShared<FItemDetailsVisitor>())
{}

FModularTestViewModel::~FModularTestViewModel()
{
	FAutomationTestFramework::Get().OnBeforeAllTestsEvent.RemoveAll(this);
	FAutomationTestFramework::Get().OnAfterAllTestsEvent.RemoveAll(this);
	FAutomationTestFramework::Get().OnTestStartEvent.RemoveAll(this);
	FAutomationTestFramework::Get().OnTestEndEvent.RemoveAll(this);

	// The hub lazily resurrects after its module shuts down, so the instance is fetched fresh here rather than cached at bind.
	FModularTestLiveEvents::Get().OnPhaseEvent.RemoveAll(this);

	FModularTestConfigRegistry::Get().OnConfigsInvalidated().RemoveAll(this);
	FModularTestRunner::OnTestsCanceled().RemoveAll(this);

	// A window closed mid-run takes its timeout intent with it; nothing else ever releases once the owner is gone, and that leak is the worse failure.
	ReleaseAdvancedRunOptionOverrides();
}

void FModularTestViewModel::Initialize()
{
	FAutomationTestFramework::Get().OnBeforeAllTestsEvent.AddSP(this, &FModularTestViewModel::OnBeforeAllTests);
	FAutomationTestFramework::Get().OnAfterAllTestsEvent.AddSP(this, &FModularTestViewModel::OnAfterAllTests);
	FAutomationTestFramework::Get().OnTestStartEvent.AddSP(this, &FModularTestViewModel::OnTestStart);
	FAutomationTestFramework::Get().OnTestEndEvent.AddSP(this, &FModularTestViewModel::OnTestEnd);
	FModularTestLiveEvents::Get().OnPhaseEvent.AddSP(this, &FModularTestViewModel::HandlePhaseEvent);
	FModularTestConfigRegistry::Get().OnConfigsInvalidated().AddSP(this, &FModularTestViewModel::HandleConfigsInvalidated);
	FModularTestRunner::OnTestsCanceled().AddSP(this, &FModularTestViewModel::HandleTestsCanceled);

	// A persisted choice must apply before the first discovery; with none, mirror what the runtime already resolves and leave the override unset so the cmdline keeps deciding it.
	EMTFBackend PersistedBackend = EMTFBackend::InProcess;
	if (ModularTestViewModel::Private::LoadBackendFromConfig(PersistedBackend))
	{
		SelectedBackend = PersistedBackend;
		UMTFEnv::SetRequestedBackendOverride(SelectedBackend);
	}
	else
	{
		SelectedBackend = UMTFEnv::GetRequestedBackend();
	}

	// As with the backend, a persisted choice applies before the first discovery; with none, mirror whatever the runtime already resolves (override or cmdline).
	EModularTestResolutionPreference PersistedResolutionPreference = EModularTestResolutionPreference::Local;
	if (ModularTestViewModel::Private::LoadResolutionPreferenceFromConfig(PersistedResolutionPreference))
	{
		ResolutionPreference = PersistedResolutionPreference;
		UE::MTF::SetRequestedResolutionPreferenceOverride(ResolutionPreference);
	}
	else
	{
		ResolutionPreference = UE::MTF::GetRequestedResolutionPreference().Get(EModularTestResolutionPreference::Local);
	}

	int32 PersistedRunCount = RunCount;
	if (ModularTestViewModel::Private::LoadRunCountFromConfig(PersistedRunCount))
	{
		SetRunCount(PersistedRunCount);
	}

	ModularTestViewModel::Private::LoadAdvancedRunOptionsFromConfig(bTestDependencies, bSuspendTimeouts, TimeoutScaleOverride, RecycleEnvOverride);

	// A freshly constructed instance (eg the panel reopened) has no mount history of its own; without this, Refresh's empty-MountedRefs fast path would list every already-mounted companion as Unmounted.
	for (const FModularTestRegisteredParentRecord& Record : FModularTestRunner::GetRegisteredParentRecords())
	{
		MountedRefs.AddUnique(Record.Ref);
	}
}

void FModularTestViewModel::OnBeforeAllTests()
{
	IsBeforeAllTestsCalled = true;
}

void FModularTestViewModel::OnAfterAllTests()
{
	Running = !IsBeforeAllTestsCalled;

	// The overrides are scoped to the run that pushed them; a queued run re-pushes at its own dispatch. A boundary for a run still in flight must leave them armed,
	// and the finishing run's deferred teardown still runs under them, so the release waits for the completion boundary the queue advance already waits for.
	if (!Running)
	{
		if (bRunBoundarySeen)
		{
			ReleaseAdvancedRunOptionOverrides();
		}
		else
		{
			bOverrideReleaseArmed = true;
		}
	}

	if (ModularTestRunnerUICore::EmitAndResetSummary(RunTally, RootItems))
	{
		OnDataChanged.Broadcast();
	}

	// Dispatching or registering here would destroy the finishing run's executor before its deferred teardown report lands.
	if (PendingRuns.Num() > 0 || bMountRegistrationDeferred)
	{
		if (bRunBoundarySeen)
		{
			ScheduleQueueAdvance();
		}
		else
		{
			bQueueAdvanceArmed = true;
		}
	}
}

void FModularTestViewModel::TryDispatchQueuedRun()
{
	// A refused dispatch releases the gate synchronously, so the loop walks on to the next parked run.
	while (PendingRuns.Num() > 0 && !IsRunning() && !FModularTestRunner::IsDiscovering())
	{
		FQueuedRun NextRun = MoveTemp(PendingRuns[0]);
		PendingRuns.RemoveAt(0);

		RerunManifest(NextRun.Manifest, NextRun.Manifest.RunCount);

		if (IsRunning())
		{
			return;
		}

		OnQueuedRunRefused.Broadcast(NextRun.Manifest.QueueId);
	}
}

void FModularTestViewModel::OnTestStart(FAutomationTestBase* StartedTest) const
{
	// Broadcast for every automation start, not just tree rows: run-tab consumers filter by their own manifest.
	ModularTestRunnerUICore::FRunTestState RunState;
	RunState.BroadcastKey = StartedTest->GetTestFullName();
	RunState.Status = EAutomationState::InProcess;
	OnRunTestStateChanged.Broadcast(RunState);

	if (const TSharedPtr<FTestItemBase> Test = GetTestByFullName(StartedTest->GetTestFullName()))
	{
		Test->SetStatus(EAutomationState::InProcess);
		OnDataChanged.Broadcast();
	}
}

void FModularTestViewModel::OnTestEnd(FAutomationTestBase* CompletedTest) const
{
	FAutomationTestExecutionInfo OutInfo;
	CompletedTest->GetExecutionInfo(OutInfo);

	EAutomationState NewStatus = OutInfo.bSuccessful ? EAutomationState::Success : EAutomationState::Fail;
	if (OutInfo.bSuccessful && ModularTestRunnerUICore::HasSkipEntry(OutInfo))
	{
		NewStatus = EAutomationState::Skipped;
	}

	// Broadcast for every automation end, not just tree rows: run-tab consumers filter by their own manifest.
	ModularTestRunnerUICore::FRunTestState RunState;
	RunState.BroadcastKey = CompletedTest->GetTestFullName();
	RunState.Status = NewStatus;
	RunState.DurationSeconds = OutInfo.Duration;
	// A skip's own marker is a warning entry, so a skipped test would otherwise badge as a warned pass.
	RunState.bHasWarnings = OutInfo.bSuccessful && NewStatus != EAutomationState::Skipped && ModularTestRunnerUICore::HasWarningEntry(OutInfo);
	RunState.Entries = ModularTestRunnerUICore::TranslateExecutionEntries(OutInfo);
	OnRunTestStateChanged.Broadcast(RunState);

	// Run-scoped lines live on the run tabs; the tree keeps only the status a row paints with.
	if (const TSharedPtr<FTestItemBase> Test = GetTestByFullName(CompletedTest->GetTestFullName()))
	{
		const EAutomationState CurrentStatus = Test->GetStatus();
		const EAutomationState MergedStatus = ModularTestRunnerUICore::MergeTestStatus(CurrentStatus, NewStatus);
		if (MergedStatus != CurrentStatus)
		{
			Test->SetStatus(MergedStatus);
		}

		const bool bIsExpectedFailure = OutInfo.bSuccessful && ModularTestRunnerUICore::HasXFailEntry(OutInfo);

		// Lifecycle ends carry their outcome on the suite row; the run tally promises tests, like the count label.
		if (Test->GetType() == FTestItemBase::Test)
		{
			ModularTestRunnerUICore::AccumulateTestEnd(RunTally, NewStatus, Test->GetPluginName(), bIsExpectedFailure);
		}

		OnDataChanged.Broadcast();
	}
}

void FModularTestViewModel::HandlePhaseEvent(const FModularTestPhaseEvent& Event)
{
	// A boundary raised inside DispatchRun's RunTests is either the prior run's, settled as its registration is torn down, or
	// the dispatched run's own synchronous refusal, which DispatchRun already handles from the cleared parent records.
	if (Event.Type == EModularTestPhaseEventType::RunCompleted && !bDispatchingRunTests)
	{
		bRunBoundarySeen = true;

		// A run canceled before the automation session began never gets OnAfterAllTests, so this boundary has to release its gate.
		if (Running && !IsBeforeAllTestsCalled)
		{
			Running = false;
			bOverrideReleaseArmed = true;

			if (PendingRuns.Num() > 0 || bMountRegistrationDeferred)
			{
				bQueueAdvanceArmed = true;
			}
		}

		if (bOverrideReleaseArmed)
		{
			bOverrideReleaseArmed = false;
			ReleaseAdvancedRunOptionOverrides();
		}

		if (bQueueAdvanceArmed)
		{
			bQueueAdvanceArmed = false;
			ScheduleQueueAdvance();
		}
	}

	OnRunPhaseEvent.Broadcast(Event);
}

void FModularTestViewModel::ScheduleQueueAdvance()
{
	if (bQueueAdvanceScheduled)
	{
		return;
	}

	bQueueAdvanceScheduled = true;

	// The boundary is broadcast from inside the finishing executor; the dispatch must wait for it to leave the stack.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FModularTestViewModel::AdvanceQueueTick));
}

void FModularTestViewModel::HandleConfigsInvalidated()
{
	// Broadcasts raised by the union's own discovery are subsumed by the rebuild it ends with; parking them instead makes every refresh pass schedule the next one. Requiring live discovery keeps a superseded union, whose completion never fires to clear the flag, from muting real mounts afterwards.
	if (bMountedUnionInFlight && FModularTestRunner::IsDiscovering())
	{
		return;
	}

	// A broadcast during Refresh's own scope is parked, not dropped; Refresh re-dispatches it after its guard releases.
	if (bRefreshingFromRegistry)
	{
		bRegistryInvalidatedDuringRefresh = true;
		return;
	}

	if (bRegistryRefreshScheduled)
	{
		return;
	}

	bRegistryRefreshScheduled = true;

	// Editor boot and project open both invalidate once per mounted plugin; deferring collapses the burst into a single rebuild.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FModularTestViewModel::RefreshFromRegistryTick));
}

bool FModularTestViewModel::RefreshFromRegistryTick(float DeltaSeconds)
{
	// A rebuild would swap the tree out from under a run or an in-flight mount, so the tick keeps waiting rather than dropping the pending refresh.
	if (Running || ModularTestRunnerUICore::IsAutomationDispatchBusyForUI() || FModularTestRunner::IsDiscovering() || IsMountInFlight())
	{
		return true;
	}

	// Cleared before Refresh so an invalidation parked during it can schedule a fresh pass; cleared after, the re-dispatch would early-return against this latch and the parked mount would be dropped.
	bRegistryRefreshScheduled = false;

	Refresh();

	return false;
}

bool FModularTestViewModel::AdvanceQueueTick(float DeltaSeconds)
{
	bQueueAdvanceScheduled = false;

	// The flush runs before the dispatch so a queued run of a freshly mounted plugin finds its suites registered.
	if (bMountRegistrationDeferred && !IsRunning())
	{
		bMountRegistrationDeferred = false;

		ModularTestRunnerUICore::PromoteQueuedMountsToMounting(RootItems);
		OnDataChanged.Broadcast();

		RegisterMountedUnion(DeferredMountLabel);
	}

	TryDispatchQueuedRun();

	return false;
}

void FModularTestViewModel::Refresh()
{
	Refresh(false);
}

void FModularTestViewModel::Refresh(bool bResetCheckDefaults)
{
	// A member, not a local, because the rebuild can complete async via RegisterMountedUnion.
	bResetCheckDefaultsOnRebuild = bResetCheckDefaults;

	{
		// This function invalidates the registry itself, so its own broadcast must not be mistaken for an external mount and schedule another pass.
		TGuardValue<bool> RefreshScope(bRefreshingFromRegistry, true);

		// Refresh is the user asking for a re-scan, so it re-reads descriptors instead of serving whatever the registry cached.
		FModularTestConfigRegistry::Get().Invalidate();

		// The line above is our own broadcast; anything parked after this point is a real mount.
		bRegistryInvalidatedDuringRefresh = false;

		ConfigsByParent = FModularTestConfigRegistry::Get().AllByParent();

		ResetMountingItems();

		if (MountedRefs.IsEmpty())
		{
			RebuildTree({}, UE::MTF::GetCompanionSkipReasons(), UE::MTF::GetCompanionFailureReasons());
		}
		else
		{
			RegisterMountedUnion(NSLOCTEXT("ModularTestRunnerWindow", "RemountingTestPlugins", "Refreshing mounted test plugins..."));
		}
	}

	if (bRegistryInvalidatedDuringRefresh)
	{
		bRegistryInvalidatedDuringRefresh = false;
		HandleConfigsInvalidated();
	}
}

void FModularTestViewModel::ApplyCachedLoadability(FPluginItem& ParentItem, const FModularTestConfig& Config, const TMap<UE::Core::FVersePath, FString>& VersePathToName)
{
	// The parent's verdict is its worst companion: one unloadable companion means the mount cannot deliver the full tree.
	FLoadabilityVerdict Verdict;

	for (const FModularTestConfigEntry& Entry : Config.Entries)
	{
		// A ref that does not resolve locally may still resolve remotely; the tier probe only speaks for this process.
		const FString ResolvedName = ModularTestRunnerUICore::ResolveRefToLocalPluginName(Entry.TestPlugin, VersePathToName);
		if (ResolvedName.IsEmpty())
		{
			continue;
		}

		const FLoadabilityVerdict* CompanionVerdict = LoadabilityCache.Find(ResolvedName);
		if (!CompanionVerdict)
		{
			const UE::MTF::FMTFLoadabilityInfo Info = UE::MTF::ComputeLoadabilityTier(ResolvedName);

			FLoadabilityVerdict NewVerdict;
			switch (Info.Tier)
			{
			case UE::MTF::EMTFLoadabilityTier::MountNow: NewVerdict.Loadability = EPluginLoadability::MountNow; break;
			case UE::MTF::EMTFLoadabilityTier::RelaunchWithChunk: NewVerdict.Loadability = EPluginLoadability::RelaunchWithChunk; break;
			case UE::MTF::EMTFLoadabilityTier::NeedsProjectBoot: NewVerdict.Loadability = EPluginLoadability::NeedsProjectBoot; break;
			case UE::MTF::EMTFLoadabilityTier::Unavailable: NewVerdict.Loadability = EPluginLoadability::Unavailable; break;
			}

			NewVerdict.Reason = Info.ReasonText.IsEmpty() ? FString() : FString::Printf(TEXT("Companion '%s' %s"), *Info.RootPluginName, *Info.ReasonText);

			CompanionVerdict = &LoadabilityCache.Add(ResolvedName, NewVerdict);
		}

		if (CompanionVerdict->Loadability > Verdict.Loadability)
		{
			Verdict = *CompanionVerdict;
		}
	}

	ParentItem.SetLoadability(Verdict.Loadability, Verdict.Reason);
}

void FModularTestViewModel::MountPlugin(const TSharedPtr<FTestItemBase>& PluginItem)
{
	MountPlugins({ PluginItem });
}

void FModularTestViewModel::MountPlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems)
{
	if (!Running && ModularTestRunnerUICore::IsAutomationDispatchBusyForUI())
	{
		return;
	}

	TArray<FPluginItem*> MountablePlugins = ModularTestRunnerUICore::SelectMountablePlugins(PluginItems);

	if (MountablePlugins.IsEmpty())
	{
		return;
	}

	// Cancelled discoveries never fire OnComplete, so clear any Mounting row a superseding registration wedged.
	// While a run is live no discovery is in flight, and earlier deferred rows must keep their Mounting state.
	if (!Running)
	{
		ResetMountingItems();
	}

	const EPluginMountState PendingState = Running ? EPluginMountState::MountQueued : EPluginMountState::Mounting;
	const bool bAllEntryRefsLocal = ModularTestRunnerUICore::MarkMountingAndAccumulate(MountablePlugins, MountedRefs, PendingState);

	OnDataChanged.Broadcast();

	FText MountLabel;
	if (MountablePlugins.Num() == 1)
	{
		const FText PluginLabel = FText::FromString(MountablePlugins[0]->GetDisplayName());
		MountLabel = bAllEntryRefsLocal
			? FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "MountingPluginTask", "Mounting test plugins for {0}..."), PluginLabel)
			: FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "ResolvingPluginTask", "Resolving test plugins for {0} (may download)..."), PluginLabel);
	}
	else
	{
		const FText CountLabel = FText::AsNumber(MountablePlugins.Num());
		MountLabel = bAllEntryRefsLocal
			? FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "MountingPluginsTask", "Mounting test plugins for {0} plugins..."), CountLabel)
			: FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "ResolvingPluginsTask", "Resolving test plugins for {0} plugins (may download)..."), CountLabel);
	}

	if (Running)
	{
		bMountRegistrationDeferred = true;
		DeferredMountLabel = MountLabel;
		return;
	}

	RegisterMountedUnion(MountLabel);
}

bool FModularTestViewModel::DiscoverExternal(const FString& UnresolvedRef)
{
	const FString TrimmedRef = UnresolvedRef.TrimStartAndEnd();
	if (TrimmedRef.IsEmpty() || IsDispatchBusy() || IsMountInFlight())
	{
		return false;
	}

	// Cancelled discoveries never fire OnComplete, so clear any Mounting row a superseding registration wedged.
	ResetMountingItems();

	// The ref joins the mounted union so later refreshes and mounts keep re-registering it with everything else.
	// A ref that already had a row's entry stays that row's to manage; a new one is tracked so it can be dropped again if it registers nothing.
	const FModularTestUnresolvedPluginRef ExternalRef(TrimmedRef);
	if (!MountedRefs.Contains(ExternalRef))
	{
		MountedRefs.Add(ExternalRef);
		ExternalRefs.Add(ExternalRef);
	}

	OnDataChanged.Broadcast();

	// An external ref has no local row to say whether it resolves locally, so the label allows for a download.
	RegisterMountedUnion(FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "DiscoveringExternalTask", "Discovering tests for {0} (may download)..."), FText::FromString(TrimmedRef)));

	return true;
}

void FModularTestViewModel::DropPendingExternalRefs()
{
	// A canceled or superseded union never reaches its completion, so its external refs would otherwise linger and be pruned by an unrelated later union.
	for (const FModularTestUnresolvedPluginRef& ExternalRef : ExternalRefs)
	{
		MountedRefs.Remove(ExternalRef);
	}

	ExternalRefs.Reset();
}

void FModularTestViewModel::PruneUnregisteredExternalRefs()
{
	// A ref that registered no parent has no row to unmount it from, so keeping it would re-resolve it on every later refresh and mount.
	TArray<FModularTestUnresolvedPluginRef> RegisteredRefs;
	for (const FModularTestRegisteredParentRecord& Record : FModularTestRunner::GetRegisteredParentRecords())
	{
		RegisteredRefs.Add(Record.Ref);
	}

	for (const FModularTestUnresolvedPluginRef& ExternalRef : ExternalRefs)
	{
		if (!RegisteredRefs.Contains(ExternalRef))
		{
			MountedRefs.Remove(ExternalRef);
		}
	}

	ExternalRefs.Reset();
}

void FModularTestViewModel::MountAll()
{
	MountPlugins(RootItems);
}

void FModularTestViewModel::UnmountPlugin(const TSharedPtr<FTestItemBase>& PluginItem)
{
	UnmountPlugins({ PluginItem });
}

void FModularTestViewModel::UnmountPlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems)
{
	if (IsDispatchBusy())
	{
		return;
	}

	TArray<FPluginItem*> UnmountablePlugins = ModularTestRunnerUICore::SelectUnmountablePlugins(PluginItems);
	if (UnmountablePlugins.IsEmpty())
	{
		return;
	}

	ResetMountingItems();

	TArray<FModularTestUnresolvedPluginRef> TargetRefs;
	for (FPluginItem* UnmountablePlugin : UnmountablePlugins)
	{
		UnmountablePlugin->SetMountState(EPluginMountState::Unmounting);
		TargetRefs.Add(UnmountablePlugin->GetRef());
	}

	OnDataChanged.Broadcast();

	const FText UnmountLabel = UnmountablePlugins.Num() == 1
		? FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "UnmountingPluginTask", "Unmounting test plugins for {0}..."), FText::FromString(UnmountablePlugins[0]->GetDisplayName()))
		: FText::Format(NSLOCTEXT("ModularTestRunnerWindow", "UnmountingPluginsTask", "Unmounting test plugins for {0} plugins..."), FText::AsNumber(UnmountablePlugins.Num()));

	TSharedPtr<FScopedSlowTask> SlowTask = MakeShared<FScopedSlowTask>(1.0f, UnmountLabel);
	SlowTask->MakeDialog();
	SlowTask->EnterProgressFrame(1.0f);

	FModularTestRunner::UnmountPlugins(MoveTemp(TargetRefs),
		[WeakThis = AsWeak(), SlowTask = MoveTemp(SlowTask)](FModularTestUnmountResult Result) mutable
		{
			TSharedPtr<FModularTestViewModel> Self = WeakThis.Pin();
			if (!Self)
			{
				SlowTask.Reset();
				return;
			}

			TMap<FString, FModularTestUnmountParentResult> FailuresByRefString;
			for (const FModularTestUnmountParentResult& ParentResult : Result.ParentResults)
			{
				// Refused parents stayed registered and keep their ref; everything else left the registration,
				// including UnmountFailed (tests unregistered, content still mounted - remount restores).
				if (ParentResult.Outcome != EModularTestUnmountOutcome::Refused)
				{
					Self->MountedRefs.Remove(ParentResult.ParentRef);
				}

				if (ParentResult.Outcome == EModularTestUnmountOutcome::Refused || ParentResult.Outcome == EModularTestUnmountOutcome::UnmountFailed)
				{
					FailuresByRefString.Add(ParentResult.ParentRef.ToString(), ParentResult);
				}
			}

			const TMap<FString, FString> CompanionSkipReasons = UE::MTF::GetCompanionSkipReasons();
			const TMap<FString, FString> CompanionFailureReasons = UE::MTF::GetCompanionFailureReasons();
			Self->RebuildTree(Result.RegisteredParents, CompanionSkipReasons, CompanionFailureReasons);
			Self->ApplyUnmountFailures(FailuresByRefString);

			SlowTask.Reset();
		});
}

void FModularTestViewModel::ApplyUnmountFailures(const TMap<FString, FModularTestUnmountParentResult>& FailuresByRefString)
{
	if (FailuresByRefString.IsEmpty())
	{
		return;
	}

	for (const TSharedPtr<FTestItemBase>& Root : ModularTestRunnerUICore::ExpandGroupRoots(RootItems))
	{
		if (!Root.IsValid() || Root->GetType() != FTestItemBase::Plugin)
		{
			continue;
		}

		FPluginItem& PluginItem = static_cast<FPluginItem&>(*Root);
		const FModularTestUnmountParentResult* Failure = FailuresByRefString.Find(PluginItem.GetRef().ToString());
		if (!Failure)
		{
			continue;
		}

		if (Failure->Outcome == EModularTestUnmountOutcome::UnmountFailed)
		{
			PluginItem.SetMountState(EPluginMountState::UnmountFailed);
		}

		PluginItem.AddMessageLog(FTestLogMessage{ FString::Printf(TEXT("Unmount: %ls"), *Failure->Reason), EAutomationEventType::Error });
	}

	OnDataChanged.Broadcast();
}

bool FModularTestViewModel::IsMountInFlight() const
{
	return FModularTestRunner::IsDiscovering();
}

bool FModularTestViewModel::IsDispatchBusy() const
{
	return Running || ModularTestRunnerUICore::IsAutomationDispatchBusyForUI();
}

void FModularTestViewModel::RegisterMountedUnion(const FText& SlowTaskLabel)
{
	// The local resolver completes synchronously, blocking the game thread before the row's Mounting state can paint;
	// the undelayed dialog is created and painted up front because no progress ticks happen during the block.
	TSharedPtr<FScopedSlowTask> SlowTask = MakeShared<FScopedSlowTask>(1.0f, SlowTaskLabel);
	SlowTask->MakeDialog(/*bShowCancelButton*/true);
	SlowTask->EnterProgressFrame(1.0f);
	TWeakPtr<FScopedSlowTask> WeakSlowTask = SlowTask;
	MountedUnionSlowTask = SlowTask;

	FModularTestRunParams Params;
	Params.PluginNames = MountedRefs;

	// The completion can land async, so the window is closed by the callback rather than a scope guard.
	bMountedUnionInFlight = true;
	bMountedUnionCanceled = false;
	const int32 UnionGeneration = ++MountedUnionGeneration;

	FModularTestRunner::RegisterWithAutomation(MoveTemp(Params),
		[WeakThis = AsWeak(), SlowTask = MoveTemp(SlowTask)](TArray<FString> RegisteredParents) mutable
		{
			TSharedPtr<FModularTestViewModel> Self = WeakThis.Pin();
			if (!Self)
			{
				SlowTask.Reset();
				return;
			}

			Self->bMountedUnionInFlight = false;

			// The union may have mounted parents the pre-union snapshot lacks; re-reading lets the rebuild subsume the broadcasts the window dropped.
			Self->ConfigsByParent = FModularTestConfigRegistry::Get().AllByParent();
			Self->PruneUnregisteredExternalRefs();

			const TMap<FString, FString> CompanionSkipReasons = UE::MTF::GetCompanionSkipReasons();
			const TMap<FString, FString> CompanionFailureReasons = UE::MTF::GetCompanionFailureReasons();
			Self->RebuildTree(RegisteredParents, CompanionSkipReasons, CompanionFailureReasons);

			// The advance loop refuses to dispatch past an in-flight discovery, so parked runs re-arm here.
			if (Self->PendingRuns.Num() > 0)
			{
				Self->ScheduleQueueAdvance();
			}

			SlowTask.Reset();
		});

	// A synchronous completion may have already closed the dialog.
	if (WeakSlowTask.IsValid())
	{
		WatchMountedUnion(MoveTemp(WeakSlowTask), UnionGeneration);
	}
}

void FModularTestViewModel::WatchMountedUnion(TWeakPtr<FScopedSlowTask> WeakSlowTask, int32 UnionGeneration)
{
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSPLambda(this, [this, WeakSlowTask = MoveTemp(WeakSlowTask), UnionGeneration](float DeltaSeconds) -> bool
	{
		if (UnionGeneration != MountedUnionGeneration)
		{
			return false;
		}

		TSharedPtr<FScopedSlowTask> SlowTask = WeakSlowTask.Pin();
		if (!SlowTask.IsValid())
		{
			// The dialog closed without the completion clearing the flag, so the union was canceled or superseded from outside this window.
			if (bMountedUnionInFlight)
			{
				if (bMountedUnionCanceled)
				{
					HandleMountedUnionCanceled();
					return false;
				}

				// This window's mounts still stand, so re-registering them is left to the deferred refresh, which waits for
				// the runner to go idle rather than rebuilding under whatever the superseding host started.
				bMountedUnionInFlight = false;
				DropPendingExternalRefs();
				ResetMountingItems();
				OnDataChanged.Broadcast();
				HandleConfigsInvalidated();
			}
			return false;
		}

		if (SlowTask->ShouldCancel())
		{
			// The dialog is owned by the completion that the cancel discards, so dropping this pin closes it.
			SlowTask.Reset();
			FModularTestRunner::CancelTests();
			HandleMountedUnionCanceled();
			return false;
		}

		return true;
	}), 0.1f);
}

void FModularTestViewModel::HandleTestsCanceled()
{
	// CancelTests broadcasts before tearing anything down, so a union superseded earlier has already lost its dialog.
	if (bMountedUnionInFlight && MountedUnionSlowTask.IsValid())
	{
		bMountedUnionCanceled = true;
	}
}

void FModularTestViewModel::HandleMountedUnionCanceled()
{
	bMountedUnionInFlight = false;
	ExternalRefs.Reset();

	// A canceled union takes the parents registered before it down too, so rebuild from what the runner still holds.
	MountedRefs.Reset();
	TArray<FString> RegisteredParents;
	for (const FModularTestRegisteredParentRecord& Record : FModularTestRunner::GetRegisteredParentRecords())
	{
		MountedRefs.AddUnique(Record.Ref);
		RegisteredParents.Add(Record.ParentName);
	}

	ResetMountingItems();

	// An outside cancel is only noticed on the watcher's next tick, and a run may have been dispatched in between; a rebuild
	// would swap the tree out from under it, so it is left to the deferred refresh, which waits for the run to finish.
	if (Running)
	{
		OnDataChanged.Broadcast();
		HandleConfigsInvalidated();
		return;
	}

	// The union's invalidation broadcasts were dropped while it was in flight, so re-read as its completion would.
	ConfigsByParent = FModularTestConfigRegistry::Get().AllByParent();

	RebuildTree(RegisteredParents, UE::MTF::GetCompanionSkipReasons(), UE::MTF::GetCompanionFailureReasons());

	// The advance loop refuses to dispatch past an in-flight discovery, so parked runs re-arm here as on completion.
	if (PendingRuns.Num() > 0)
	{
		ScheduleQueueAdvance();
	}
}

void FModularTestViewModel::ResetMountingItems()
{
	for (const TSharedPtr<FTestItemBase>& Root : ModularTestRunnerUICore::ExpandGroupRoots(RootItems))
	{
		if (!Root.IsValid() || Root->GetType() != FTestItemBase::Plugin)
		{
			continue;
		}

		FPluginItem& Plugin = static_cast<FPluginItem&>(*Root);
		if (Plugin.GetMountState() == EPluginMountState::MountQueued || Plugin.GetMountState() == EPluginMountState::Mounting || Plugin.GetMountState() == EPluginMountState::Unmounting)
		{
			Plugin.ResetMountStateToPrior();
		}
	}
}

void FModularTestViewModel::RebuildTree(const TArray<FString>& RegisteredParents, const TMap<FString, FString>& CompanionSkipReasons, const TMap<FString, FString>& CompanionFailureReasons)
{
	const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState(RootItems);

	TestItems.Reset();
	RootItems.Reset();

	// Verdicts fold live mount state, so every rebuild (mount, unmount, refresh) re-probes rather than serving a stale snapshot.
	LoadabilityCache.Reset();

	TSet<FModularTestUnresolvedPluginRef> MountedRefSet;
	for (const FModularTestUnresolvedPluginRef& MountedRef : MountedRefs)
	{
		MountedRefSet.Add(MountedRef);
	}

	TSet<FString> RegisteredParentSet;
	for (const FString& RegisteredParent : RegisteredParents)
	{
		RegisteredParentSet.Add(RegisteredParent);
	}

	auto ResolveParentRef =
		[](const FString& ParentName)
		{
			// TODO: This assumes the unresolved form of a plugin is always its Verse path
			if (TSharedPtr<IPlugin> ParentPlugin = IPluginManager::Get().FindPlugin(ParentName);
				ParentPlugin && !ParentPlugin->GetVersePath().IsEmpty())
			{
				return FModularTestUnresolvedPluginRef(ParentPlugin->GetVersePath());
			}
			return FModularTestUnresolvedPluginRef(ParentName);
		};

	// BuildBuckets treats an empty filter as include-all, which is wrong for the nothing-mounted path.
	TArray<FModularTestBucket> Buckets;
	if (!RegisteredParents.IsEmpty())
	{
		Buckets = FModularTestScheduler::BuildBuckets(RegisteredParents);
	}

	const TMap<UE::Core::FVersePath, FString> VersePathToName = ModularTestRunnerUICore::BuildVersePathToPluginNameMap();
	const FString GlobalTagFilter = ModularTestViewModel::Private::ReadGlobalTagFilter();
	TMap<FString, TSet<FString>> TagPatternCache;
	TMap<FString, TSharedPtr<FTestItemBase>> PluginItems;

	for (const FModularTestBucket& Bucket : Buckets)
	{
		const FString PluginName = Bucket.PluginName;

		// Mirror the registration gates: a bucket the runner would skip must not appear as runnable rows.
		// Forward ref resolution equals the runner's reverse name-cache lookup only for locally resolvable refs.
		const FModularTestConfig* OwnerConfig = ConfigsByParent.Find(PluginName);
		const FModularTestConfigEntry* MatchingEntry = nullptr;
		if (OwnerConfig)
		{
			for (const FModularTestConfigEntry& Entry : OwnerConfig->Entries)
			{
				if (ModularTestRunnerUICore::ResolveRefToLocalPluginName(Entry.TestPlugin, VersePathToName) == Bucket.TestCompanion)
				{
					MatchingEntry = &Entry;
					break;
				}
			}

			if (!MatchingEntry)
			{
				continue;
			}
		}

		const TStrongObjectPtr<UModularTestSuite> Suite = Bucket.Suite;
		if (!Suite)
		{
			continue;
		}

		if (MatchingEntry && !FModularTestRunner::DoesEntryAllowSuite(*MatchingEntry, Suite->GetClass()->GetName()))
		{
			continue;
		}

		const FString EffectiveTagFilter = FModularTestRunner::ComposeTagFilterForTest(GlobalTagFilter, MatchingEntry ? MatchingEntry->TagFilter : FString());
		const TSet<FString>* TagAllowedPaths = nullptr;
		if (!EffectiveTagFilter.IsEmpty())
		{
			TSet<FString>* CachedPaths = TagPatternCache.Find(EffectiveTagFilter);
			if (!CachedPaths)
			{
				TArray<FString> Matched;
				FAutomationTestFramework::Get().GetTestFullNamesMatchingTagPattern(Matched, EffectiveTagFilter);
				CachedPaths = &TagPatternCache.Add(EffectiveTagFilter, TSet<FString>(Matched));
			}

			TagAllowedPaths = CachedPaths;
		}

		const FString SuiteDisplayName = Suite->GetDisplayName().ToString();

		TArray<TPair<TSharedPtr<FTestCaseItem>, FString>> PassingTests;
		for (const TStrongObjectPtr<UModularTest>& Test : Bucket.Tests)
		{
			if (!Test)
			{
				continue;
			}

			if (UModularSpec* Spec = Cast<UModularSpec>(Test.Get()))
			{
				TArray<FString> SpecInnerPaths;
				Spec->EnumerateTestPaths(SpecInnerPaths);

				for (const FString& InnerPath : SpecInnerPaths)
				{
					FString FullPath = FString::Printf(TEXT("ModularTest.%ls.%ls.%ls.%ls"), *PluginName, *SuiteDisplayName, *Spec->GetClass()->GetName(), *InnerPath);
					if (!TagAllowedPaths || TagAllowedPaths->Contains(FullPath))
					{
						PassingTests.Emplace(MakeShared<FTestCaseItem>(PluginName, Suite.Get(), Test.Get(), InnerPath), MoveTemp(FullPath));
					}
				}
			}
			else
			{
				FString FullPath = FString::Printf(TEXT("ModularTest.%ls.%ls.%ls"), *PluginName, *SuiteDisplayName, *Test->GetDisplayName().ToString());
				if (!TagAllowedPaths || TagAllowedPaths->Contains(FullPath))
				{
					PassingTests.Emplace(MakeShared<FTestCaseItem>(PluginName, Suite.Get(), Test.Get()), MoveTemp(FullPath));
				}
			}
		}

		if (PassingTests.IsEmpty())
		{
			continue;
		}

		TSharedPtr<FTestItemBase> PluginItem = PluginItems.FindRef(PluginName);
		if (!PluginItem.IsValid())
		{
			PluginItem = MakeShared<FPluginItem>(PluginName, EPluginMountState::Mounted, ResolveParentRef(PluginName), true, OwnerConfig);
			PluginItems.Add(PluginName, PluginItem.ToSharedRef());
		}

		TSharedPtr<FSuiteItem> SuiteItem = MakeShared<FSuiteItem>(PluginName, Suite.Get());
		PluginItem->AddChild(SuiteItem);

		// Suite setup/teardown results arrive on executor-synthesized paths with no test item of their own; the
		// executor registers lifecycle first-wins when suite display names collide, so routing must too.
		const FString SetupKey = ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteSetup"), *PluginName, *SuiteDisplayName));
		if (!TestItems.Contains(SetupKey))
		{
			TestItems.Add(SetupKey, SuiteItem);
			TestItems.Add(ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteTeardown"), *PluginName, *SuiteDisplayName)), SuiteItem);
		}

		for (TPair<TSharedPtr<FTestCaseItem>, FString>& PassingTest : PassingTests)
		{
			const TSharedPtr<FTestCaseItem>& TestItem = PassingTest.Key;
			SuiteItem->AddChild(TestItem);

			if (!ModularTestRunnerUICore::TryAddBroadcastKey(TestItems, PassingTest.Value, TestItem))
			{
				UE_LOGF(LogModularTest, Warning, "Broadcast key collision: '%ls' normalizes onto an already-registered path; its row will not receive results.", *PassingTest.Value);
			}
		}
	}

	for (const FString& RegisteredParent : RegisteredParents)
	{
		if (const TSharedPtr<FTestItemBase>* Found = PluginItems.Find(RegisteredParent))
		{
			RootItems.Add(*Found);
		}
		else
		{
			RootItems.Add(MakeShared<FPluginItem>(RegisteredParent, EPluginMountState::Mounted, ResolveParentRef(RegisteredParent), true, ConfigsByParent.Find(RegisteredParent)));
		}
	}

	const TFunction<bool(const FString&)> IsPluginValid = [](const FString& CandidateName)
	{
		return IPluginManager::Get().FindPlugin(CandidateName).IsValid();
	};

	const TFunction<bool(const FModularTestConfig&)> HasMountedCompanion = [&VersePathToName](const FModularTestConfig& Config)
	{
		return ModularTestViewModel::Private::HasAnyMountedCompanion(Config, VersePathToName);
	};

	const TFunction<bool(const FModularTestConfig&)> HasFailedCompanion = [&CompanionFailureReasons](const FModularTestConfig& Config)
	{
		for (const FModularTestConfigEntry& Entry : Config.Entries)
		{
			if (CompanionFailureReasons.Contains(Entry.TestPlugin.ToString()))
			{
				return true;
			}
		}

		return false;
	};

	const TMap<FString, EPluginMountState> ParentMountStates = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, MountedRefSet, HasMountedCompanion, HasFailedCompanion, ResolveParentRef);

	for (const TPair<FString, FModularTestConfig>& Pair : ConfigsByParent)
	{
		if (RegisteredParentSet.Contains(Pair.Key))
		{
			continue;
		}

		const bool bAllEntryRefsLocal = ModularTestRunnerUICore::AreAllEntryRefsLocal(Pair.Value, VersePathToName, IsPluginValid);

		const EPluginMountState State = ParentMountStates.FindChecked(Pair.Key);

		TSharedPtr<FPluginItem> ParentItem = MakeShared<FPluginItem>(Pair.Key, State, ResolveParentRef(Pair.Key), bAllEntryRefsLocal, &Pair.Value);
		ParentItem->SetCompanionEntries(ModularTestViewModel::Private::MakeCompanionEntryStrings(Pair.Value));
		ApplyCachedLoadability(*ParentItem, Pair.Value, VersePathToName);
		RootItems.Add(ParentItem);
	}

	ModularTestRunnerUICore::ApplyPreservedState(RootItems, Preserved, MountedRefSet, bResetCheckDefaultsOnRebuild);

	// A reset re-checks the run-by-default set; a selection handed over before the flip outranks it, and this rebuild can land async.
	if (bResetCheckDefaultsOnRebuild && PendingCheckedTestKeys.IsSet())
	{
		ModularTestRunnerUICore::ApplyCheckedTestKeys(RootItems, PendingCheckedTestKeys.GetValue());
	}

	PendingCheckedTestKeys.Reset();

	// One-shot: a later ordinary rebuild must preserve checks again.
	bResetCheckDefaultsOnRebuild = false;

	ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, CompanionFailureReasons);

	RootItems.Sort([](const TSharedPtr<FTestItemBase>& Left, const TSharedPtr<FTestItemBase>& Right)
	{
		return Left->GetDisplayName().Compare(Right->GetDisplayName(), ESearchCase::IgnoreCase) < 0;
	});

	// Nest the sorted plugins under origin groups last, so every walker above still ran against the flat plugin roots.
	RootItems = ModularTestRunnerUICore::BuildOriginGroups(RootItems);

	InvalidateRunConfigCounts();
	OnDataChanged.Broadcast();
}

int FModularTestViewModel::GetCheckedTestItemsCount() const
{
	return ComputeRunConfigCounts().Checked;
}

ModularTestRunnerUICore::FRunConfigCounts FModularTestViewModel::ComputeRunConfigCounts(TArray<ModularTestRunnerUICore::FRunConfigSuiteRow>* OutSuiteRows) const
{
	const bool bCacheCurrent = CountsCacheFrame == GFrameCounter && CountsCacheCheckRevision == FTestItemBase::GetCheckStateRevision();

	if (!bCacheCurrent)
	{
		const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf)
		{
			return Leaf.IsValid();
		};

		CachedRunConfigCounts = ModularTestRunnerUICore::ComputeRunConfigCounts(RootItems, SelectedBackend, IsApplicable, VisibilityFilter, &CachedSuiteRows);
		CountsCacheFrame = GFrameCounter;
		CountsCacheCheckRevision = FTestItemBase::GetCheckStateRevision();
	}

	if (OutSuiteRows != nullptr)
	{
		*OutSuiteRows = CachedSuiteRows;
	}

	return CachedRunConfigCounts;
}

void FModularTestViewModel::InvalidateRunConfigCounts()
{
	CountsCacheFrame = MAX_uint64;

	// The serial and the check revision together are the complete fold-input dirty key; per-tick consumers skip their rebuild when neither has moved.
	++CountsInvalidationSerial;
}

uint64 FModularTestViewModel::GetRunConfigCountsDirtySerial() const
{
	return CountsInvalidationSerial + FTestItemBase::GetCheckStateRevision();
}

void FModularTestViewModel::SetVisibilityFilter(TFunction<bool(const TSharedPtr<FTestItemBase>&)> InVisibilityFilter)
{
	VisibilityFilter = MoveTemp(InVisibilityFilter);

	InvalidateRunConfigCounts();
}

TSharedPtr<FTestItemBase> FModularTestViewModel::GetTestByFullName(const FString& TestFullName) const
{
	return ModularTestRunnerUICore::LookupByBroadcastKey(TestItems, TestFullName);
}

bool FModularTestViewModel::IsRunning() const
{
	return Running;
}

void FModularTestViewModel::CancelTests()
{
	FModularTestRunner::CancelTests();
}

bool FModularTestViewModel::CanRun() const
{
	if (IsRunning() || FModularTestRunner::IsDiscovering())
	{
		return false;
	}

	// Mirror the count label: a checked but filter-hidden test dispatches nothing, so it must not enable Run.
	return GetCheckedTestItemsCount() > 0;
}

bool FModularTestViewModel::CanQueueRun() const
{
	return IsRunning() && !FModularTestRunner::IsDiscovering() && GetCheckedTestItemsCount() > 0;
}

int32 FModularTestViewModel::GetQueuedRunCount() const
{
	return PendingRuns.Num();
}

void FModularTestViewModel::DequeueRun(int32 QueueId)
{
	PendingRuns.RemoveAll([QueueId](const FQueuedRun& QueuedRun) { return QueuedRun.Manifest.QueueId == QueueId; });
}

void FModularTestViewModel::ClearResults()
{
	for (const TSharedPtr<FTestItemBase>& Item : RootItems)
	{
		Item->ClearResults();
	}
	OnDataChanged.Broadcast();
}

void FModularTestViewModel::SetBackend(EMTFBackend NewBackend)
{
	if (NewBackend == SelectedBackend)
	{
		return;
	}

	// Belt-and-suspenders against a mid-run flip; the run config popup also disables the control while busy.
	if (IsRunning() || IsDispatchBusy() || IsMountInFlight())
	{
		return;
	}

	SelectedBackend = NewBackend;
	InvalidateRunConfigCounts();

	UMTFEnv::SetRequestedBackendOverride(NewBackend);
	ModularTestViewModel::Private::SaveBackendToConfig(NewBackend);

	Refresh(/*bResetCheckDefaults=*/true);
}

void FModularTestViewModel::SetResolutionPreference(EModularTestResolutionPreference NewPreference)
{
	if (NewPreference == ResolutionPreference)
	{
		return;
	}

	// Belt-and-suspenders against a mid-run flip; the combo box also disables the control while busy.
	if (IsRunning() || IsDispatchBusy() || IsMountInFlight())
	{
		return;
	}

	ResolutionPreference = NewPreference;
	UE::MTF::SetRequestedResolutionPreferenceOverride(NewPreference);
	ModularTestViewModel::Private::SaveResolutionPreferenceToConfig(NewPreference);
}

void FModularTestViewModel::SetRunCount(int32 NewRunCount)
{
	RunCount = FMath::Clamp(NewRunCount, ModularTestRunnerUICore::MinRunCount, ModularTestRunnerUICore::MaxRunCount);
}

void FModularTestViewModel::PersistRunCount() const
{
	ModularTestViewModel::Private::SaveRunCountToConfig(RunCount);
}

void FModularTestViewModel::SetTestDependencies(bool bNewTestDependencies)
{
	bTestDependencies = bNewTestDependencies;
}

void FModularTestViewModel::SetTimeoutScaleOverride(TOptional<double> NewOverride)
{
	// The exported framework setter is the guard; a non-positive value must never survive to dispatch.
	if (NewOverride.IsSet() && NewOverride.GetValue() <= 0.0)
	{
		return;
	}

	TimeoutScaleOverride = NewOverride;
}

void FModularTestViewModel::SetSuspendTimeouts(bool bNewSuspendTimeouts)
{
	bSuspendTimeouts = bNewSuspendTimeouts;
}

void FModularTestViewModel::SetRecycleEnvOverride(TOptional<bool> NewOverride)
{
	RecycleEnvOverride = NewOverride;
}

bool FModularTestViewModel::AreAdvancedRunOptionsDefault() const
{
	return !bTestDependencies && !bSuspendTimeouts && !TimeoutScaleOverride.IsSet() && !RecycleEnvOverride.IsSet();
}

void FModularTestViewModel::ResetAdvancedRunOptions()
{
	bTestDependencies = false;
	bSuspendTimeouts = false;
	TimeoutScaleOverride.Reset();
	RecycleEnvOverride.Reset();
}

void FModularTestViewModel::PersistAdvancedRunOptions() const
{
	ModularTestViewModel::Private::SaveAdvancedRunOptionsToConfig(bTestDependencies, bSuspendTimeouts, TimeoutScaleOverride, RecycleEnvOverride);
}

void FModularTestViewModel::PushAdvancedRunOptionOverrides()
{
	// Suppression makes the scale irrelevant, so it is pushed unset rather than as a stale value.
	UE::MTF::SetTimeoutsSuppressedOverride(bSuspendTimeouts ? TOptional<bool>(true) : TOptional<bool>());
	UE::MTF::SetTimeoutScaleOverride(bSuspendTimeouts ? TOptional<double>() : TimeoutScaleOverride);
	UE::MTF::SetEnvRecycleOverride(RecycleEnvOverride);

	bAdvancedOverridesPushed = true;
}

// A knob left armed past the run boundary would govern runs this window never dispatched, like Session Frontend or console-command runs.
// The gate keeps a viewmodel that never pushed from tearing the overrides down; the dispatch gate prevents concurrent pushers except through the deferred-discovery wedge, whose stale release shares the wedge's own lifetime.
void FModularTestViewModel::ReleaseAdvancedRunOptionOverrides()
{
	if (!bAdvancedOverridesPushed)
	{
		return;
	}

	bAdvancedOverridesPushed = false;

	UE::MTF::SetTimeoutsSuppressedOverride(TOptional<bool>());
	UE::MTF::SetTimeoutScaleOverride(TOptional<double>());
	UE::MTF::SetEnvRecycleOverride(TOptional<bool>());
}

void FModularTestViewModel::SetPendingCheckedTestKeys(TSet<FName> CheckedKeys)
{
	PendingCheckedTestKeys = MoveTemp(CheckedKeys);
}

UObject* FModularTestViewModel::GetDetailsObject(const TSharedPtr<FTestItemBase>& Item) const
{
	// Group rows are presentational containers with no details object of their own.
	if (Item && Item->GetType() != FTestItemBase::Group)
	{
		Item->Accept(ItemDetailsVisitor.Get());
		return ItemDetailsVisitor->DetailsObject.Get();
	}
	return nullptr;
}

bool FModularTestViewModel::CaptureCheckedRun(FCheckedRunCapture& OutCapture) const
{
	ModularTestViewModel::Private::FCheckedTestsCollector Visitor;
	Visitor.VisitRecursive(RootItems);

	if (Visitor.CheckedPluginNames.Num() == 0)
	{
		return false;
	}

	// A filter-hidden checked test never dispatches, so ResetForRun must not wipe its prior status or log.
	for (const TSharedPtr<FTestItemBase>& CheckedTest : Visitor.CheckedTests)
	{
		if (!VisibilityFilter || VisibilityFilter(CheckedTest))
		{
			OutCapture.VisibleCheckedTests.Add(CheckedTest);
		}
	}

	const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem& Leaf)
	{
		return Leaf.IsValid();
	};

	// Checked-but-context-excluded leaves never dispatch; carry their count so the summary reconciles what was armed.
	for (const TSharedPtr<FTestItemBase>& CheckedTest : Visitor.CheckedTests)
	{
		// A filter-hidden leaf is not dispatched, so it must not count toward the run's excluded total either.
		if (VisibilityFilter && !VisibilityFilter(CheckedTest))
		{
			continue;
		}

		if (CheckedTest.IsValid() && !IsApplicable(static_cast<const FTestCaseItem&>(*CheckedTest)))
		{
			++OutCapture.ContextExcludedCount;
		}
	}

	// Filtering by the items' exact registered paths keeps the dispatch identical to the Run button's count.
	OutCapture.CheckedRunPaths = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItems, IsApplicable, VisibilityFilter);

	// Captured from the same set the dispatch filter consumes, so the manifest mirrors exactly what dispatches.
	OutCapture.Manifest = ModularTestRunnerUICore::BuildRunManifest(TestItems, OutCapture.CheckedRunPaths, OutCapture.VisibleCheckedTests, IsApplicable);
	OutCapture.Manifest.RunCount = RunCount;

	OutCapture.CheckedPluginNames = MoveTemp(Visitor.CheckedPluginNames);

	return true;
}

void FModularTestViewModel::RunCheckedTests()
{
	if (!CanRun())
	{
		// An accept during a live run parks the captured set; the run-gate release dispatches it later.
		if (IsRunning() && !FModularTestRunner::IsDiscovering())
		{
			EnqueueCheckedRun();
		}

		return;
	}

	ResetMountingItems();

	FCheckedRunCapture Capture;
	if (!CaptureCheckedRun(Capture))
	{
		return;
	}

	ModularTestRunnerUICore::ResetForRun(RunTally, RootItems, Capture.VisibleCheckedTests, Capture.CheckedPluginNames);

	OnRunStateChanged.Broadcast();

	RunTally.Excluded = Capture.ContextExcludedCount;

	TArray<FModularTestUnresolvedPluginRef> CheckedPlugins;
	Algo::Transform(Capture.CheckedPluginNames, CheckedPlugins, [](const FString& PluginName) { return FModularTestUnresolvedPluginRef(PluginName); });

	FModularTestRunParams Params;
	Params.PluginNames = CheckedPlugins;
	Params.RunCount = RunCount;
	Params.TestFilter = MakeUnique<FModularTestFilter>(FModularTestFilter::FPredicate::CreateLambda(
	[CheckedRunPaths = MoveTemp(Capture.CheckedRunPaths)](const FModularTestFilterCandidate& Candidate)
	{
		return CheckedRunPaths.Contains(ModularTestRunnerUICore::MakeBroadcastKey(FString(Candidate.FullPath)));
	}));

	DispatchRun(MoveTemp(Params), MoveTemp(Capture.Manifest));
}

void FModularTestViewModel::EnqueueCheckedRun()
{
	FCheckedRunCapture Capture;
	if (!CaptureCheckedRun(Capture))
	{
		return;
	}

	// A park whose rows all turn out undispatchable is not eaten here; its dispatch refusal freezes the tab visibly instead.
	Capture.Manifest.QueueId = NextQueueId++;

	FQueuedRun QueuedRun;
	QueuedRun.Manifest = MoveTemp(Capture.Manifest);

	// Broadcast from the local: a handler growing PendingRuns must not invalidate the payload under itself.
	OnRunQueued.Broadcast(QueuedRun.Manifest);

	PendingRuns.Add(MoveTemp(QueuedRun));
}

void FModularTestViewModel::RerunManifest(const ModularTestRunnerUICore::FRunManifest& Manifest, int32 InRunCount)
{
	// The rerun's set comes from the manifest, so only dispatcher ownership gates it, never the current selection.
	if (IsRunning() || FModularTestRunner::IsDiscovering())
	{
		return;
	}

	TSet<FString> RunKeys;
	TSet<FString> PluginNames;
	TArray<TSharedPtr<FTestItemBase>> KnownTests;
	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Manifest.Rows)
	{
		if (Row.Kind != ModularTestRunnerUICore::ERunManifestRowKind::Test || Row.Dispatch != ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			continue;
		}

		RunKeys.Add(Row.BroadcastKey);
		PluginNames.Add(Row.PluginName);

		// A re-registration can have dropped rows since the source run, so the tree resets only what it still knows.
		const TSharedPtr<FTestItemBase> KnownTest = TestItems.FindRef(Row.BroadcastKey);
		if (KnownTest.IsValid())
		{
			KnownTests.Add(KnownTest);
		}
	}

	if (RunKeys.Num() == 0)
	{
		return;
	}

	ModularTestRunnerUICore::ResetForRun(RunTally, RootItems, KnownTests, PluginNames);

	OnRunStateChanged.Broadcast();

	TArray<FModularTestUnresolvedPluginRef> RunPlugins;
	Algo::Transform(PluginNames, RunPlugins, [](const FString& PluginName) { return FModularTestUnresolvedPluginRef(PluginName); });

	FModularTestRunParams Params;
	Params.PluginNames = RunPlugins;
	Params.RunCount = InRunCount;
	Params.TestFilter = MakeUnique<FModularTestFilter>(FModularTestFilter::FPredicate::CreateLambda(
	[RunKeys = MoveTemp(RunKeys)](const FModularTestFilterCandidate& Candidate)
	{
		return RunKeys.Contains(ModularTestRunnerUICore::MakeBroadcastKey(FString(Candidate.FullPath)));
	}));

	// The captured manifest is the run's exact test set; session-global knobs are pushed live at dispatch, not replayed from it.
	ModularTestRunnerUICore::FRunManifest RerunCopy = Manifest;
	RerunCopy.RunCount = InRunCount;

	DispatchRun(MoveTemp(Params), MoveTemp(RerunCopy));
}

void FModularTestViewModel::DispatchRun(FModularTestRunParams&& Params, ModularTestRunnerUICore::FRunManifest&& Manifest)
{
	// The runner and the overrides are process-global while this gate is per-instance; a dispatch against another host's live run would overwrite the overrides that run pushed, and its refusal below would misread that run's registrations as this one's.
	if (FModularTestRunner::IsRunning() || FModularTestRunner::IsDiscovering())
	{
		return;
	}

	Params.bTestDependencies = bTestDependencies;

	PushAdvancedRunOptionOverrides();

	Running = true;
	IsBeforeAllTestsCalled = false;
	{
		TGuardValue<bool> DispatchingRunTestsScope(bDispatchingRunTests, true);
		FModularTestRunner::RunTests(MoveTemp(Params));
	}

	// Surviving registration records are the one synchronous mark RunTests leaves; every refusal resets them.
	// A refusal after deferred discovery is not detectable here: that tab stays closable by hand,
	// and the run gate stays shut until some other automation run drives OnAfterAllTests,
	// with every parked run stranded behind it until then - and the pushed overrides armed with it,
	// released by whichever OnAfterAllTests or window close ends the wedge.
	if (FModularTestRunner::GetRegisteredParentRecords().IsEmpty() && !FModularTestRunner::IsDiscovering())
	{
		// Nothing fires OnAfterAllTests for a run that never started, so the run gate must reopen here and the pushed overrides must not outlive the refusal.
		Running = false;
		ReleaseAdvancedRunOptionOverrides();

		// A prior run's boundary settled inside this RunTests was dropped above, so an advance armed for it is released here.
		if (bQueueAdvanceArmed)
		{
			bQueueAdvanceArmed = false;
			ScheduleQueueAdvance();
		}
		return;
	}

	bRunBoundarySeen = false;

	// A release still armed for the previous run must not fire against this run's freshly pushed overrides.
	bOverrideReleaseArmed = false;

	OnRunDispatched.Broadcast(Manifest);
}

#endif // WITH_MODULAR_TEST_RUNNER