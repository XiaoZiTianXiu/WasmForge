// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutomationState.h"
#include "CoreMinimal.h"
#include "E2E/MTFEnv.h"
#include "ModularTestConfig.h"
#include "MTFResolutionPreference.h"
#include "ModularTestRunnerUICore.h"
#include "TestItems.h"
#include "Widgets/Input/SCheckBox.h"

#if WITH_MODULAR_TEST_RUNNER

class UModularTestSuite;
class UModularTest;
class FTestItemBase;
struct FItemDetailsVisitor;
struct FModularTestPhaseEvent;
struct FModularTestUnmountParentResult;
struct FScopedSlowTask;

class FModularTestViewModel : public TSharedFromThis<FModularTestViewModel>
{
public:
	MODULARTESTRUNNERUI_API FModularTestViewModel();
	MODULARTESTRUNNERUI_API ~FModularTestViewModel();

	// Owns delegate registrations released in the destructor.
	FModularTestViewModel(const FModularTestViewModel&) = delete;
	FModularTestViewModel& operator=(const FModularTestViewModel&) = delete;
	FModularTestViewModel(FModularTestViewModel&&) = delete;
	FModularTestViewModel& operator=(FModularTestViewModel&&) = delete;

	MODULARTESTRUNNERUI_API void Initialize();
	MODULARTESTRUNNERUI_API void Refresh();
	void Refresh(bool bResetCheckDefaults);
	const TArray<TSharedPtr<FTestItemBase>>& GetRootItems() const { return RootItems; }
	MODULARTESTRUNNERUI_API int GetCheckedTestItemsCount() const;
	void SetVisibilityFilter(TFunction<bool(const TSharedPtr<FTestItemBase>&)> InVisibilityFilter);
	ModularTestRunnerUICore::FRunConfigCounts ComputeRunConfigCounts(TArray<ModularTestRunnerUICore::FRunConfigSuiteRow>* OutSuiteRows = nullptr) const;

	// For mutations the counts cache cannot observe, like the window rebuilding its filter map behind the visibility functor.
	MODULARTESTRUNNERUI_API void InvalidateRunConfigCounts();

	// Moves whenever a fold input can have changed; per-tick consumers skip their rebuild while it holds still.
	MODULARTESTRUNNERUI_API uint64 GetRunConfigCountsDirtySerial() const;

	MODULARTESTRUNNERUI_API UObject* GetDetailsObject(const TSharedPtr<FTestItemBase>& Item) const;

	void RunCheckedTests();
	void RerunManifest(const ModularTestRunnerUICore::FRunManifest& Manifest, int32 InRunCount);
	MODULARTESTRUNNERUI_API bool IsRunning() const;
	void CancelTests();
	MODULARTESTRUNNERUI_API bool CanRun() const;
	MODULARTESTRUNNERUI_API bool CanQueueRun() const;
	MODULARTESTRUNNERUI_API int32 GetQueuedRunCount() const;
	void DequeueRun(int32 QueueId);
	void ClearResults();

	EMTFBackend GetBackend() const { return SelectedBackend; }
	void SetBackend(EMTFBackend NewBackend);

	EModularTestResolutionPreference GetResolutionPreference() const { return ResolutionPreference; }
	MODULARTESTRUNNERUI_API void SetResolutionPreference(EModularTestResolutionPreference NewPreference);

	int32 GetRunCount() const { return RunCount; }
	MODULARTESTRUNNERUI_API void SetRunCount(int32 NewRunCount);

	void PersistRunCount() const;

	bool GetTestDependencies() const { return bTestDependencies; }
	MODULARTESTRUNNERUI_API void SetTestDependencies(bool bNewTestDependencies);

	TOptional<double> GetTimeoutScaleOverride() const { return TimeoutScaleOverride; }
	MODULARTESTRUNNERUI_API void SetTimeoutScaleOverride(TOptional<double> NewOverride);

	bool GetSuspendTimeouts() const { return bSuspendTimeouts; }
	MODULARTESTRUNNERUI_API void SetSuspendTimeouts(bool bNewSuspendTimeouts);

	TOptional<bool> GetRecycleEnvOverride() const { return RecycleEnvOverride; }
	MODULARTESTRUNNERUI_API void SetRecycleEnvOverride(TOptional<bool> NewOverride);

	MODULARTESTRUNNERUI_API bool AreAdvancedRunOptionsDefault() const;
	MODULARTESTRUNNERUI_API void ResetAdvancedRunOptions();
	void PersistAdvancedRunOptions() const;
	MODULARTESTRUNNERUI_API void PushAdvancedRunOptionOverrides();
	MODULARTESTRUNNERUI_API void ReleaseAdvancedRunOptionOverrides();

	MODULARTESTRUNNERUI_API void SetPendingCheckedTestKeys(TSet<FName> CheckedKeys);

	void MountPlugin(const TSharedPtr<FTestItemBase>& PluginItem);
	MODULARTESTRUNNERUI_API void MountPlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems);
	// Starts discovery for a ref that has no row in the tree, typically a Verse path, and keeps it in the mounted union
	// if it registers a parent. Returns false when nothing was started (empty ref, or a run or mount is busy).
	MODULARTESTRUNNERUI_API bool DiscoverExternal(const FString& UnresolvedRef);
	void MountAll();
	void UnmountPlugin(const TSharedPtr<FTestItemBase>& PluginItem);
	void UnmountPlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems);
	bool IsMountInFlight() const;
	bool IsDispatchBusy() const;

	DECLARE_MULTICAST_DELEGATE(FOnDataChanged);
	FOnDataChanged OnDataChanged;

	DECLARE_MULTICAST_DELEGATE(FOnRunStateChanged);
	FOnRunStateChanged OnRunStateChanged;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRunDispatched, const ModularTestRunnerUICore::FRunManifest&);
	FOnRunDispatched OnRunDispatched;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRunQueued, const ModularTestRunnerUICore::FRunManifest&);
	FOnRunQueued OnRunQueued;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnQueuedRunRefused, int32);
	FOnQueuedRunRefused OnQueuedRunRefused;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRunTestStateChanged, const ModularTestRunnerUICore::FRunTestState&);
	FOnRunTestStateChanged OnRunTestStateChanged;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRunPhaseEvent, const FModularTestPhaseEvent&);
	FOnRunPhaseEvent OnRunPhaseEvent;

private:
	// The editor-context test companion seeds the tree and drives the live-event handler directly.
	friend class FModularTestViewModelTestAccessor;

	// The window spec stages the run flag here; no other path sets it without dispatching a real run.
	friend class FModularTestRunnerWindowTestAccessor;

	MODULARTESTRUNNERUI_API void OnBeforeAllTests();
	MODULARTESTRUNNERUI_API void OnAfterAllTests();
	void DispatchRun(struct FModularTestRunParams&& Params, ModularTestRunnerUICore::FRunManifest&& Manifest);
	MODULARTESTRUNNERUI_API void OnTestStart(FAutomationTestBase* StartedTest) const;
	MODULARTESTRUNNERUI_API void OnTestEnd(FAutomationTestBase* CompletedTest) const;
	MODULARTESTRUNNERUI_API void HandlePhaseEvent(const FModularTestPhaseEvent& Event);
	void ScheduleQueueAdvance();
	MODULARTESTRUNNERUI_API bool AdvanceQueueTick(float DeltaSeconds);

	// Opening a project mounts plugins in bursts, so the rebuild is deferred one tick and collapsed instead of running per mount.
	void HandleConfigsInvalidated();
	bool RefreshFromRegistryTick(float DeltaSeconds);
	TSharedPtr<FTestItemBase> GetTestByFullName(const FString& TestFullName) const;

	void RegisterMountedUnion(const FText& SlowTaskLabel);
	void PruneUnregisteredExternalRefs();
	void DropPendingExternalRefs();

	/** Polls the mount dialog's Cancel button, and catches a union whose discovery was canceled elsewhere, whose completion never fires. */
	void WatchMountedUnion(TWeakPtr<FScopedSlowTask> WeakSlowTask, int32 UnionGeneration);
	void HandleMountedUnionCanceled();
	void HandleTestsCanceled();
	void RebuildTree(const TArray<FString>& RegisteredParents, const TMap<FString, FString>& CompanionSkipReasons, const TMap<FString, FString>& CompanionFailureReasons);
	void ResetMountingItems();
	void ApplyUnmountFailures(const TMap<FString, FModularTestUnmountParentResult>& FailuresByRefString);
	void ApplyCachedLoadability(FPluginItem& ParentItem, const FModularTestConfig& Config, const TMap<UE::Core::FVersePath, FString>& VersePathToName);

	// A run accepted while another is live parks here with its manifest frozen at accept time.
	struct FQueuedRun
	{
		ModularTestRunnerUICore::FRunManifest Manifest;
	};

	// Snapshots the checked tree with no reset side effects.
	struct FCheckedRunCapture
	{
		ModularTestRunnerUICore::FRunManifest Manifest;
		TSet<FString> CheckedRunPaths;
		TSet<FString> CheckedPluginNames;
		TArray<TSharedPtr<FTestItemBase>> VisibleCheckedTests;
		int32 ContextExcludedCount = 0;
	};

	bool CaptureCheckedRun(FCheckedRunCapture& OutCapture) const;
	void EnqueueCheckedRun();
	void TryDispatchQueuedRun();

	TArray<FQueuedRun> PendingRuns;
	int32 NextQueueId = 0;

	// The finishing run's executor still owes its deferred teardown report when the run gate releases,
	// so the queue advances only after that run's completion boundary has been broadcast.
	bool bQueueAdvanceArmed = false;
	bool bRunBoundarySeen = false;
	bool bQueueAdvanceScheduled = false;
	bool bOverrideReleaseArmed = false;
	bool bRegistryRefreshScheduled = false;
	bool bRefreshingFromRegistry = false;
	bool bRegistryInvalidatedDuringRefresh = false;
	bool bMountedUnionInFlight = false;
	bool bDispatchingRunTests = false;

	// Lets a union's cancel watcher stand down once a newer union owns the mount state.
	int32 MountedUnionGeneration = 0;

	// Set when the runner reports a cancel while the union still owns the active discovery; without it, a union that ends
	// unseen was superseded. The union's dialog lives exactly as long as its discovery keeps its completion.
	bool bMountedUnionCanceled = false;
	TWeakPtr<FScopedSlowTask> MountedUnionSlowTask;

	bool IsBeforeAllTestsCalled = false;
	bool Running = false;
	bool bResetCheckDefaultsOnRebuild = false;
	EMTFBackend SelectedBackend = EMTFBackend::InProcess;
	EModularTestResolutionPreference ResolutionPreference = EModularTestResolutionPreference::Local;
	int32 RunCount = 1;

	// Staged at edit time; the timeout and recycle knobs push as framework overrides at dispatch, dependencies rides the run params.
	bool bTestDependencies = false;
	bool bSuspendTimeouts = false;
	TOptional<double> TimeoutScaleOverride;
	TOptional<bool> RecycleEnvOverride;

	// Set by the push, consumed by the release: an instance that never pushed must not clear the framework overrides.
	bool bAdvancedOverridesPushed = false;

	// Unset separates "no selection to restore" from "restore an empty selection" once the rebuild lands.
	TOptional<TSet<FName>> PendingCheckedTestKeys;
	mutable ModularTestRunnerUICore::FRunTally RunTally;
	TArray<TSharedPtr<FTestItemBase>> RootItems;
	TMap<FString, TSharedPtr<FTestItemBase>> TestItems;
	TSharedRef<FItemDetailsVisitor> ItemDetailsVisitor;

	TArray<FModularTestUnresolvedPluginRef> MountedRefs;

	// Refs DiscoverExternal added that no row accounts for yet; pruned from MountedRefs when the union completes without registering them.
	TArray<FModularTestUnresolvedPluginRef> ExternalRefs;
	TMap<FString, FModularTestConfig> ConfigsByParent;

	// Loadability probes the module manager per companion, so verdicts are computed once per registry snapshot.
	struct FLoadabilityVerdict
	{
		EPluginLoadability Loadability = EPluginLoadability::MountNow;
		FString Reason;
	};
	TMap<FString, FLoadabilityVerdict> LoadabilityCache;

	// Mid-run registration discards the live run's intent, so mount requests park until the boundary tick.
	bool bMountRegistrationDeferred = false;
	FText DeferredMountLabel;

	TFunction<bool(const TSharedPtr<FTestItemBase>&)> VisibilityFilter;

	// One walk per frame serves every counts consumer; the check revision keeps a same-frame toggle from ever reading stale.
	mutable uint64 CountsCacheFrame = MAX_uint64;
	mutable uint64 CountsCacheCheckRevision = 0;
	uint64 CountsInvalidationSerial = 0;
	mutable ModularTestRunnerUICore::FRunConfigCounts CachedRunConfigCounts;
	mutable TArray<ModularTestRunnerUICore::FRunConfigSuiteRow> CachedSuiteRows;
};

#endif // WITH_MODULAR_TEST_RUNNER