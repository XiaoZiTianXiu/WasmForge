// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Containers/Ticker.h"
#include "Misc/AutomationTest.h"
#include "ModularTest.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestScheduler.h"
#include "MTFProgressNotification.h"

class UModularTest;
class UModularTestSuite;
class FControlFlow;
class FControlFlowNode;
class FErrorLogCapture;

using FControlFlowNodeRef = TSharedRef<FControlFlowNode>;

/**
 * MTF implementation of IAutomationTestExecutor. Keeps the current suite hot across
 * dispatches from the same bucket; tears down on bucket switch or Cleanup. Each
 * ExecuteTest builds a FControlFlow that drives the test through its phases.
 */
class FModularTestExecutor : public IAutomationTestExecutor, public TSharedFromThis<FModularTestExecutor>
{
public:
	MODULARTESTRUNNER_API FModularTestExecutor();
	MODULARTESTRUNNER_API ~FModularTestExecutor();

	MODULARTESTRUNNER_API void RegisterBucket(const FString& BucketKey, TSharedRef<struct FModularTestBucket> Bucket, const TArray<FString>& TestPaths, const TArray<UModularTest*>& Tests, const TArray<FString>& InnerSpecPaths, int32 SortPriority);

	/** Registers the synthesized SuiteSetup/SuiteTeardown entries for a bucket.
	 *  Returns false (and registers nothing for the bucket) when either path is already taken - the lazy bucket-swap lifecycle remains the fallback for that bucket. */
	MODULARTESTRUNNER_API bool RegisterSuiteLifecycle(const FString& BucketKey, class UModularSuiteLifecycleTest* SetupTest, const FString& SetupPath, int32 SetupPriority, class UModularSuiteLifecycleTest* TeardownTest, const FString& TeardownPath, int32 TeardownPriority);

	/** Enables runtime dep-cascade skipping. When true, if a test's plugin dependency fails, dependents skip. */
	MODULARTESTRUNNER_API void SetTestDependenciesEnabled(bool bEnabled);

	MODULARTESTRUNNER_API void SetDiscoveryFailures(TSet<FString> Companions, TSet<FString> Plugins, const TMap<FString, TSet<FString>>& InNonOwnerClaimantsByCompanion);

	MODULARTESTRUNNER_API void SetUnhostedPrerequisites(TSet<FString> Refused, TSet<FString> Failed);

	const TSet<FString>& GetFailedPlugins() const { return FailedPlugins; }

	/** True if ANY of Companion's "Then" prerequisites did not pass (prereq set is unioned across all declaring
	 *  parents). A failed prereq takes precedence over a self-skipped one; bOutPrereqFailed reports which. */
	static MODULARTESTRUNNER_API bool ShouldSkipForUnsatisfiedPrereq(const FString& Companion, const TMap<FString, TSet<FString>>& CompanionDependencies, const TSet<FString>& InFailedCompanions, const TSet<FString>& InSkippedCompanions, FString& OutPrereq, bool& bOutPrereqFailed);

	/** Records a failed prerequisite suite: companion always (the "Then" gate is always live), plugin only under -TestDependencies. */
	static MODULARTESTRUNNER_API void RecordPrereqSuiteFailure(const FString& Companion, const FString& PluginName, bool bTestDependenciesEnabled, TSet<FString>& OutFailedCompanions, TSet<FString>& OutFailedPlugins);

	/** Records only PluginName: every claimant registers its own slice, so each is recorded by its own failures.
	 *  Residual: a claimant whose slice ended up empty registers nothing and so is never recorded, and a dependent
	 *  declaring a plugin dependency on it under -TestDependencies no longer skips when a sibling slice fails. */
	static MODULARTESTRUNNER_API void RecordFailedPlugin(const FString& PluginName, TSet<FString>& OutFailedPlugins);

	/** True when any of Deps failed; OutFailedDep names one. A null Deps never gates. */
	static MODULARTESTRUNNER_API bool ShouldSkipForFailedPluginDependency(const TSet<FString>* Deps, const TSet<FString>& InFailedPlugins, FString& OutFailedDep);

	/** True when a test's MarkSkipped request should report Skipped. Errors outrank the request so a skip cannot mask a failure. */
	static MODULARTESTRUNNER_API bool ShouldReportMidRunSkip(bool bSkipRequested, bool bHasUnexpectedErrors, bool bMetExpectedErrors);

	/** Cancels any active test flow and tears down the current hot bucket. */
	void CancelCurrentRun();

	void ListLoadedTests() const;

	/** Subscribes this executor to the controller's OnTestsComplete broadcast. Idempotent. */
	void BindOnTestsComplete();

	/** Unsubscribes from the controller's OnTestsComplete broadcast. Idempotent. */
	void UnbindOnTestsComplete();

	/** True once the first ExecuteTest has dispatched. Distinct from bRunStartTimeSet,
	 *  which may be true earlier via SeedRunStartTime. */
	bool IsRunStarted() const;

	/** True from the first ExecuteTest dispatch until HandleOnTestsComplete has run. FModularTestRunner::IsRunning()
	 *  keys off this and IsRunDispatchQueued, so it reads false while the final suite teardown still runs; GetLiveStatus
	 *  keeps reporting running through that window via bFinalTeardownPending. */
	bool IsRunActive() const;

	/** Called by FModularTestRunner::RunTests once its automation dispatch is queued. Takes over the run's progress
	 *  toast, which then covers the wait for the first dispatch and closes with the final tally. */
	void OnRunDispatchQueued(UE::MTF::FMTFProgressScope&& RunProgressScope);

	/** True from OnRunDispatchQueued until the first dispatch, Cleanup, AbandonRun, or a tally reached without any dispatch. */
	bool IsRunDispatchQueued() const;

	/** For a registration being replaced while the automation worker may still hold this executor: closes the run's toast and
	 *  emits its run boundary now (its real outcome after a natural tally, canceled otherwise), rather than from a Cleanup or
	 *  deferred final report that could land after the next run starts. Always marks the executor abandoned, so its later
	 *  Cleanup and deferred final report leave the process-wide overrides and exit request to the replacing registration. */
	void AbandonRun();

	/** Hands this executor the run-override hold its registration applied, to be released once at the run boundary. */
	void AdoptRunOverrides();

	/** Seeds RunStartTime so the end-of-run elapsed-time print is bounded even if
	 *  OnTestsComplete fires before any ExecuteTest dispatch. Does not flip bRunStarted -
	 *  IsRunActive() must stay false until a real dispatch. Idempotent. */
	void SeedRunStartTime(double Now);

	/** Snapshot of the run/phase currently in flight, for the run's progress surfaces. Rebuilt at most
	 *  once per short wall-clock window, so a caller may see state up to that window old. */
	FModularTestLiveStatus GetLiveStatus() const;

	MODULARTESTRUNNER_API virtual void GetTests(TArray<FAutomationTestInfo>& OutTests) const override;
	virtual void ExecuteTest(const FString& FullTestPath, FOnExecutorTestComplete OnComplete) override;
	virtual void Cleanup() override;

private:
	bool HasRunFailures() const;
	void QueueSuiteTeardown(FControlFlow& Flow, const FString& OldBucketKey);
	void QueueSuiteSetup(FControlFlow& Flow, TWeakObjectPtr<UModularTestSuite> WeakSuite, const FString& BucketKey);
	void FinishAndReport();
	void FireAndReset(FAutomationTestExecutionInfo&& Info);
	void EmitEndAndReport(FAutomationTestExecutionInfo&& Info);
	void EmitCancelledEnd();

	/** Inspects a suite after teardown for accumulated errors and logs [MTF-SuiteLifecycle-FAIL]
	 *  per error. When bCountAsUnreportedTeardownFailure is true, also bumps NumSuiteTeardownFailed
	 *  and appends to the end-of-run summary; callers pass false when a dispatched SuiteTeardown
	 *  entry already carries the failure, so the fallback counter must not double-count. */
	void ReportSuiteTeardownErrors(UModularTestSuite* Suite, const FString& Companion, const FString& PluginName, bool bCountAsUnreportedTeardownFailure = true);

	/** Polls IsComplete() each tick until true, then advances FlowHandle. Soft timeout records
	 *  error + keeps waiting; hard timeout (3x) forces continuation. Ticker bails if the
	 *  executor is destroyed, the bound flow is destroyed, the executor has moved on to a
	 *  different flow, or the bound flow has been cancelled/completed. */
	void PollUntilComplete(FControlFlowNodeRef FlowHandle, TFunction<bool()> IsComplete, float Timeout, TFunction<void()> OnTimeout);

	/** Polls IsComplete() each tick until true, then fires OnComplete. Same soft/hard timeout
	 *  semantics as the flow-bound overload. Used outside an active FControlFlow (e.g. end-of-run
	 *  teardown). Ticker bails silently if the executor is destroyed. */
	void PollUntilComplete(TFunction<bool()> IsComplete, float Timeout, TFunction<void()> OnTimeout, TFunction<void()> OnComplete);

	/** True when every test in Bucket would skip: an unsatisfied "Then" companion prerequisite,
	 *  or (under -TestDependencies) every test's plugin dependency set intersecting FailedPlugins.
	 *  Shared by the lazy bucket-swap pre-check and the SuiteSetup lifecycle flow.
	 *  bOutSkipFromFailure reports whether the cascade is failure-rooted rather than by-design. */
	bool ShouldSkipEntireBucket(const struct FModularTestBucket& Bucket, bool& bOutSkipFromFailure) const;

	/** True when the run ended without dispatching anything; such a run reports as failed, not as an all-zero pass. */
	bool DispatchedNothing() const;

	/** Counts entries whose suite can run in this process - suite setups and teardowns are tests here, mirroring
	 *  GetTests' per-entry filter. Drives the run's progress totals. */
	int32 CountApplicableTests() const;

	/** Builds and runs the dedicated FControlFlow for a SuiteSetup/SuiteTeardown dispatch. */
	void ExecuteSuiteLifecycle(const FString& FullTestPath, class UModularSuiteLifecycleTest* LifecycleTest);

	/** OnFlowComplete handler for lifecycle flows; maps suite state to the entry's result. */
	void FinishAndReportSuiteLifecycle();

	// Lifecycle dispatch state, game-thread only, valid for one lifecycle flow.
	TWeakObjectPtr<class UModularSuiteLifecycleTest> CurrentLifecycleTest;
	bool bLifecycleTeardownWasHot = false;

	TMap<FString, FString> TestPathToBucketKey;
	TMap<FString, TWeakObjectPtr<UModularTest>> TestPathToTest;

	// Keyed by test path so priorities survive bucket rebuilds that swap UModularTest* instances.
	TMap<FString, int32> TestPathToSortPriority;
	TMap<FString, TSharedRef<struct FModularTestBucket>> Buckets;

	// Last logged not-applicable set, so the exclusion summary logs once and re-logs only when the set changes.
	mutable FString LastExclusionSignature;

	// Lifecycle entries are dispatched through a dedicated flow; this map routes ExecuteTest.
	TMap<FString, TWeakObjectPtr<class UModularSuiteLifecycleTest>> TestPathToLifecycle;

	// Keeps synthesized lifecycle UObjects alive (buckets only own discovered tests).
	TArray<TStrongObjectPtr<UModularTest>> LifecycleTests;

	// Set when the SuiteSetup entry reported the failure, so the fallback path doesn't double-report. Cleared on swap, not recycle.
	bool bSetupFailureReportedViaLifecycleTest = false;

	// True only while a SuiteTeardown entry runs its own bucket's teardown, so the fallback counter stays quiet. Reset per dispatch.
	bool bTeardownCountSuppressed = false;

	// Fence: entries below it were reported by the SuiteSetup entry, so teardown reads beyond it. Reset at next setup, not swap.
	int32 SuiteErrorEntriesReportedBySetup = 0;

	// Stored so the RunTest phase doesn't parse it back out of a dot-joined path.
	TMap<FString, FString> FullPathToInnerSpecPath;

	// CurrentFlow is set per dispatch; the poll ticker reads it to bail if cancelled. bFlowStepExecuting guards reentrancy during synchronous user code.
	TSharedPtr<FControlFlow> CurrentFlow;
	bool bFlowStepExecuting = false;

	FString CurrentHotBucketKey;

	TStrongObjectPtr<UModularTest> CurrentTest;
	TUniquePtr<UE::MTF::Private::FMTFCurrentTestScope> CurrentTestScope;
	TWeakObjectPtr<UModularTestSuite> CurrentSuite;
	FOnExecutorTestComplete PendingOnComplete;
	FString PendingTestPath;
	double TestStartTime = 0.0;
	bool bSkipped = false;
	bool bStartBroadcast = false;

	// Sticky per-bucket: set when SuiteSetup fails, cleared on swap. Keyed on this, not Suite->HasErrors(), so a stray AddError isn't read as failure.
	bool bSuiteSetupFailed = false;

	// Skips evaluating a suite whose setup the prerequisite gate bypassed.
	bool bSuiteSetupGateSkipped = false;
	bool bSuiteSetupGateSkippedFromFailure = false;

	TSharedPtr<FErrorLogCapture> ErrorCapture;
	bool bErrorCaptureRegistered = false;

	bool bTestDependenciesEnabled = false;

	// Snapshotted at discovery: the next discovery clears the owners map this was built from, and the discovery-failure
	// fan-out below still has to name these claimants after that.
	TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion;

	TSet<FString> FailedPlugins;
	TSet<FString> FailedCompanions;
	TSet<FString> DiscoveryFailedPlugins;
	TSet<FString> DiscoveryFailedCompanions;

	// Companions that self-skipped or were refused a mount; kept apart from FailedCompanions for an accurate
	// "did not run" cascade reason. Holds resolved names and, for the unhosted sets below, unresolved refs.
	TSet<FString> SkippedCompanions;

	// Re-seeded every pass: a refused prerequisite gates informationally, a failed one gates as failure-driven.
	TSet<FString> UnhostedRefusedPrerequisites;
	TSet<FString> UnhostedFailedPrerequisites;

	// Buckets whose SuiteSetup already failed this run; their remaining tests skip without re-running the doomed setup.
	TSet<FString> SetupFailedBucketsThisRun;

	// Per-prereq count of skipped dependents, rolled into the summary so a cascade isn't buried in the aggregate.
	TMap<FString, int32> PrereqSkipCounts;
	FString CurrentSkipReason;

	// Failure-driven skips report as warning events so a red setup cannot paint its tests clean; by-design skips stay informational.
	bool bCurrentSkipFromFailure = false;

	/** First repeat marks the pass boundary - AutomationControllerManager increments CurrentTestPass
	 *  internally with no broadcast event, so duplicate dispatch is the only signal MTF has. */
	TSet<FString> DispatchedPathsThisPass;

	int32 NumPassed = 0;
	int32 NumWarn = 0;
	int32 NumFailed = 0;
	int32 NumSkipped = 0;
	int32 NumXFail = 0;
	int32 NumXPass = 0;
	int32 NumSuiteTeardownFailed = 0;

	// Lifecycle entries land in the Num* buckets above; these break out the suite-phase share the summary reports.
	int32 NumLifecycleOutcomes = 0;
	int32 NumLifecycleFailed = 0;

	/** Attributes a suite-phase report by diffing the failure bucket it just moved. */
	void AccumulateLifecycleOutcome(int32 PriorFailed);
	TArray<FString> SuiteTeardownFailureSummary;
	double RunStartTime = 0.0;
	bool bRunStartTimeSet = false;
	bool bRunStarted = false;
	bool bTallyEmitted = false;

	// The controller-disable fallback forces the tally mid-run; the outcome then reads cancelled, not completed.
	bool bTallyFromControllerDisable = false;

	// Applicable (post-context-filter) dispatch count, suite setups and teardowns included as tests, fixed once at
	// run start so the progress totals match what dispatches.
	int32 RunApplicableTestCount = 0;

	// Progress counts dispatch, not reported outcomes: a test that never reports would strand the count short of the total.
	// Reset at each pass boundary so it measures the pass in flight against the per-pass total.
	TSet<FString> DispatchedPathsThisRun;
	int32 CompletedPassCount = 0;

	// The final teardown runs after the summary prints, so its failures are reported as a correction rather than lost.
	int32 SuitePhaseFailedAtSummary = 0;

	void RecordLivePhase(const FString& DisplayName, UModularTestSuite* Suite, double BudgetSeconds);
	void SetLivePhaseBudget(double BudgetSeconds);
	void ClearLivePhase();

	/** Emits one phase/run event. PluginName and BucketKey are passed per site because CurrentHotBucketKey
	 *  tracks the incoming test: it names the wrong bucket on a swap and is not yet committed when a
	 *  SuiteSetup starts. Run-level events pass empty strings. */
	void EmitLivePhaseEvent(EModularTestPhaseEventType Type, const FString& PhaseDisplayName, const FString& PluginName, const FString& BucketKey, const FString& SuiteDisplayName, double DurationSeconds, EModularTestPhaseOutcome Outcome);

	/** Runs on the 1 Hz core ticker and once per test completion: writes the run toast's per-test progress text, plus a log heartbeat for a long-running phase. */
	void TickLiveFeedback();

	FString LivePhaseDisplayName;
	TWeakObjectPtr<UModularTestSuite> LivePhaseSuite;
	double LivePhaseStartSeconds = 0.0;
	double LivePhaseBudgetSeconds = 0.0;
	FString LiveCurrentTestPath;
	bool bLiveSuiteSetupTimedOut = false;

	// Teardown can be what collects the suite and clears the hot bucket, so the completion event reports what was captured at start.
	FString LiveTeardownSuiteDisplayName;
	FString LiveTeardownPluginName;
	FString LiveTeardownBucketKey;

	// Emit-once guard: the normal end-of-run report and the cancel path both close the run.
	bool bLiveRunCompletedEmitted = false;

	// Set by AbandonRun: the run is settled, and the process-wide overrides and exit request now belong to the registration
	// that replaced this one, so the deferred final report and Cleanup must not act on them.
	bool bRunAbandoned = false;

	// Set by AdoptRunOverrides and cleared by the first release or AbandonRun: the run-wide holds are ref-counted, so a second
	// release would drop a hold owned by someone else. Executors never handed a hold (eg, the self-tests') never release.
	bool bOwnsRunOverrides = false;
	void ReleaseOwnedRunOverrides();

	FTSTicker::FDelegateHandle LiveTickerHandle;
	double LiveHeartbeatPhaseStartSeconds = 0.0;
	double LiveHeartbeatNextSeconds = 0.0;

	mutable FModularTestLiveStatus LiveStatusCache;
	mutable double LiveStatusBuiltSeconds = 0.0;
	mutable bool bLiveStatusCacheValid = false;

	// The run's share of the progress toast; draws nothing when headless, where TickLiveFeedback's log heartbeat reports progress.
	UE::MTF::FMTFProgressScope RunNotification;
	bool bRunDispatchQueued = false;

	// The final suite teardown runs after the tally, so the run stays live and the toast closes at the run boundary;
	// retiring at the tally hides the progress surface while real work is still running.
	bool bFinalTeardownPending = false;

	/** Closes and releases the run toast with a completion line formatted from the live counters. Callers check RunNotification first. */
	void CompleteRunNotification();

	FDelegateHandle OnTestsCompleteHandle;
	FDelegateHandle OnTestsAvailableHandle;

	void HandleOnTestsComplete();

	/** OnEndFrame-deferred end-of-run tail. Kicks off async suite teardown (poll predicate from
	 *  a per-frame ticker so the engine main tick keeps running between checks - InProcess EndPlayMap
	 *  is queued and only processes during a full editor tick), then chains to EmitFinalReportAndExit. */
	void FinalizeTeardownAndExit();

	/** The run's true boundary: completes the held run toast, emits the [MTF-SuiteLifecycle-FAIL-SUMMARY]
	 *  block and requests engine exit with the appropriate status code. Called once teardown polling has
	 *  resolved (success or timeout). */
	void EmitFinalReportAndExit();

	/** Synchronously tears down the current hot-bucket suite if one exists. Idempotent. Used by
	 *  the cancel path (Cleanup / dtor) where we cannot defer to a future tick. */
	void TeardownCurrentHotBucket();

	/** Replaces every cached Test/Suite UObject via FModularTestScheduler::RebuildBucket and
	 *  refreshes TestPathToTest weak pointers to point at the new instances. */
	void RebuildBucketsForPassBoundary();

	/** Shared teardown preamble (log + invoke). Callers own the post-teardown wait strategy
	 *  (sync tick pump in TeardownCurrentHotBucket; async ticker in FinalizeTeardownAndExit;
	 *  PollUntilComplete in the flow path) and pass the bucket being torn down, which the
	 *  swap path has already replaced by the time the completion event fires. */
	void BeginSuiteTeardown(UModularTestSuite* Suite, const FString& PluginName, const FString& BucketKey);
};

#endif // WITH_MODULAR_TEST_RUNNER
