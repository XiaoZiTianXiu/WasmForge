// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModularTestDiscoveryProvider.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestSuite.h"
#include "Engine/EngineTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "ModularTestSelfTests.generated.h"

UCLASS()
class USelfTest_BasicAssertions : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_RequiredPluginGate : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AssertIsValid : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AsyncPhases : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	bool IsSetupComplete_Implementation() override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;

private:
	int32 TicksRemaining = 3;
	bool bSetupCallbackFired = false;
};

UCLASS()
class USelfTest_AsyncRunTest : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	bool IsTestComplete_Implementation() override;

private:
	int32 TicksRemaining = 3;
	bool bRunTestFired = false;
};

UCLASS()
class USelfTest_TeardownPhase : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	void Teardown_Implementation(UModularTestSuite* Suite) override;
	bool IsTeardownComplete_Implementation() override;

private:
	int32 TeardownTicks = 2;
	bool bTeardownCalled = false;
};

UCLASS()
class USelfTest_SuiteOwnerContext : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_DiscoveryErrorState : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_ResolverFallback : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_ResolverReadiness_Spec : public UModularSpec
{
	GENERATED_BODY()

public:
	void Define() override;
};

UCLASS()
class USelfTest_Discovery : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_DiscoveryProviderJoin : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	bool IsSetupComplete_Implementation() override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	void BeginDestroy() override;

private:
#if WITH_MODULAR_TEST_RUNNER
	// Two providers with different completion speeds: a broken join that fires on the
	// first provider to report in (instead of waiting for all of them) would resolve as
	// soon as FastProvider completes, before SlowProvider's deferred ticks ever land.
	class FDeferredJoinProbeProvider : public IModularTestDiscoveryProvider
	{
	public:
		int32 RemainingTicksBeforeComplete = 3;
		bool bWasInvoked = false;

		// Guards the ticker against firing after the owning test object is gone -
		// FTSTicker has no concept of UObject lifetime, so a cancelled/superseded run
		// that skips Teardown would otherwise leave this ticking against freed memory.
		TWeakObjectPtr<UObject> OwningTestWeak;

		void OnTestCompanionsMounted(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnComplete) override;
		void DiscoverTests(const FString& TestCompanionName, const FString& PluginUnderTestName) override {}
	};

	class FImmediateJoinProbeProvider : public IModularTestDiscoveryProvider
	{
	public:
		bool bWasInvoked = false;

		void OnTestCompanionsMounted(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnComplete) override;
		void DiscoverTests(const FString& TestCompanionName, const FString& PluginUnderTestName) override {}
	};

	FDeferredJoinProbeProvider SlowProvider;
	FImmediateJoinProbeProvider FastProvider;
#endif

	bool bDiscoveryCompleted = false;
	int32 SetupPollCount = 0;
};

UCLASS()
class USelfTest_PythonDiscovery : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldSkip_Implementation(FString& OutReason) const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FingerprintNoPriorIsDirty : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FingerprintMatchIsClean : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FingerprintHashDifferentIsDirty : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FingerprintForgetRemoves : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_NoMap : public UModularTest
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AlwaysSkipped : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldSkip_Implementation(FString& OutReason) const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AlwaysXfail : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FailureRecording : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AssertionFailures : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_FatalAssertions : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_SkipAndXfail : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_DiagnosticMessages : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_ComparisonAssertions : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_ExtendedRequire : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Verifies the latent command pipeline executes phases in order and
// records each phase call so we can assert the sequence after completion.
UCLASS()
class USelfTest_LatentPhaseOrder : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	void Teardown_Implementation(UModularTestSuite* Suite) override;

private:
	TArray<FString> PhaseLog;
};

// Verifies that a fatal failure in Setup prevents RunTest from executing.
// Setup marks xfail then calls RequireTrue(false). If RunTest executes
// despite the fatal, it adds a distinct regression error.
UCLASS()
class USelfTest_FatalSkipsRunTest : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;

private:
	bool bRunTestCalled = false;
};

class FControlFlow;
class FControlFlowNode;

// Demonstrates using FControlFlow to sequence async steps within a test.
UCLASS()
class USelfTest_ControlFlowAsync : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	bool IsTestComplete_Implementation() override;

private:
	void StepOne();
	void StepTwoAsync(TSharedRef<FControlFlowNode> FlowHandle);
	void StepThree();

	TSharedPtr<FControlFlow> Flow;
	TArray<FString> StepLog;
};

// Demonstrates async Setup with a deferred callback.
// Setup schedules a ticker that fires after 2 ticks, IsSetupComplete
// polls the result. RunTest verifies the async work completed.
UCLASS()
class USelfTest_AsyncDelegateSetup : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	bool IsSetupComplete_Implementation() override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;

private:
	bool bAsyncWorkDone = false;
	int32 TickCount = 0;
};

// Demonstrates conditional skip based on runtime state.
// Skips if a specific module is not loaded (e.g. editor-only module).
UCLASS()
class USelfTest_ConditionalSkip : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldSkip_Implementation(FString& OutReason) const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Concrete UObject for GC lifetime tests - no logic, just something to track.
UCLASS()
class UTeardownTestObject : public UObject
{
	GENERATED_BODY()
};

// Demonstrates teardown with cleanup verification.
// Setup creates a root-set UObject, RunTest verifies it,
// Teardown removes it from root and runs GC.
UCLASS()
class USelfTest_TeardownCleanup : public UModularTest
{
	GENERATED_BODY()
public:
	void Setup_Implementation(UModularTestSuite* Suite) override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	void Teardown_Implementation(UModularTestSuite* Suite) override;

private:
	TWeakObjectPtr<UTeardownTestObject> WeakRef;
};

// Verifies parameterization: one class produces three test instances.
UCLASS()
class USelfTest_Parameterized : public UModularTest
{
	GENERATED_BODY()
public:
	TArray<FName> GetParameterNames_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UCustomMapTestSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	void SetupTestSuite_Implementation() override;
	void TeardownTestSuite_Implementation() override;

	UWorld* GetLoadedWorld() const;

private:
	UPROPERTY()
	TObjectPtr<UWorld> LoadedWorld = nullptr;

	bool bOwnsWorld = false;
	EWorldType::Type PreviousWorldType = EWorldType::None;
};

UCLASS()
class USelfTest_CustomMap : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldSkip_Implementation(FString& OutReason) const override;
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Counts OnBefore/OnAfterTest hook fires and asserts they match inside TeardownTestSuite.
// A mismatch there surfaces as [MTF-SuiteLifecycle-FAIL] + non-zero process exit via the
// suite-teardown-failure path. Order-agnostic: assertion doesn't care which test ran first.
UCLASS()
class UHookTrackingSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	void OnBeforeTest(UModularTest* Test) override;
	void OnAfterTest(UModularTest* Test) override;
	void TeardownTestSuite_Implementation() override;

	int32 BeforeTestCount = 0;
	int32 AfterTestCount = 0;
	TWeakObjectPtr<UModularTest> LastBeforeTest;
	TWeakObjectPtr<UModularTest> LastAfterTest;
};

UCLASS()
class USelfTest_OnBeforeAfterTest : public UModularTest
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// FErrorLogCapture self-test: fires a UE_LOGF(Error) from a non-LogModularTest category
// and verifies it was attributed to this test as an error. Works because the atomic-pointer
// pattern in FErrorLogCapture calls AddError at Serialize time (no buffering).
UCLASS()
class USelfTest_ErrorLogCapture : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// LogOutputDevice stays a full drop even for a tolerant test - no downgrade - because the ensure floor owns
// that category; unlisted Errors still fail, and E2E suites read tolerant while the default suite stays strict.
UCLASS()
class USelfTest_LogOutputDeviceDroppedWhenTolerant : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldFailOnIgnoreListedErrors_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// A failed ensure still fails a test that tolerates ignore-listed errors. The injected error is cleared so a
// working floor leaves the test green while a broken floor leaves the assertion red.
UCLASS()
class USelfTest_EnsureFailsWhenTolerant : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldFailOnIgnoreListedErrors_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// A failed ensure fails a strict test exactly once through the floor; the injected error is cleared so only
// the assertion decides the result.
UCLASS()
class USelfTest_EnsureFailsWhenStrict : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// The environment fingerprint reports keys from *DeveloperSettings sections and explicitly watched sections,
// skips everything else, and truncates oversized values.
UCLASS()
class USelfTest_EnvFingerprintLines : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Config-listed categories downgrade for a tolerant test and stay errors for a strict one. Drives a
// stack-local FErrorLogCapture so the executor's GLog/GActive registration is untouched.
UCLASS()
class USelfTest_ConfigCategoryDowngradedOnlyWhenTolerant : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// An error an AddExpectedError pattern already covers must leave the captured-error budget untouched, so a
// flood of expected noise cannot crowd the one real failure out of the result.
UCLASS()
class USelfTest_ExpectedErrorDoesNotSpendCaptureBudget : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Occurrence tallies come from AddError, so a pattern expecting more matches than the budget holds is only
// met if every match still reaches it.
UCLASS()
class USelfTest_ExpectedErrorTallyCountsPastCap : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// The budget still bounds errors nothing expects, and still says so once.
UCLASS()
class USelfTest_UnexpectedErrorsStillCap : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// The capture must test the same text the engine's matcher will: AddError flattens, so a pattern spanning a
// line break matches only once both sides see the flattened form.
UCLASS()
class USelfTest_ExpectedErrorMatchesFlattenedText : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Test-owned windows downgrade, framework-owned windows drop. Suspends the stack-local capture directly:
// the RAII scope targets the executor's registered capture, not locals.
UCLASS()
class USelfTest_SuspendedErrorDowngradedToWarning : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Calls HandleEnsureFailed directly: broadcasting OnEnsureFailed would also record on the executor's capture.
UCLASS()
class USelfTest_SuspendedEnsureDowngradedToWarning : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_AmbientWarningCaptureWhenEnabled : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Caps exist so a spewing suspend window cannot flood the report.
UCLASS()
class USelfTest_SuppressedWarningCap : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// The escalation knob: Drop attaches nothing to the test (ensures fall back to the log marker), Error fails it.
UCLASS()
class USelfTest_SuppressedBehaviorKnob : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// An author-declared expected-error pattern suppresses the capture downgrade entirely: no warning entry, and
// no occurrence tally from suspended fires.
UCLASS()
class USelfTest_ExpectedErrorNotDowngradedToWarning : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// The deferred window buffers no-current-test errors and ensures, honors tolerance and suspend scopes,
// ring-keeps the newest records past the cap, and drains exactly once. Stack-local capture, as above.
UCLASS()
class USelfTest_DeferredWindowBuffersUnownedErrors : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_RequireEqualName : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Inert UModularTest used as the inner subject in USelfTestSpec_ExpectedErrors so we can
// drive AddExpectedError state without dragging it into the outer Spec's execution info.
UCLASS()
class UExpectedErrorHarness : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override {}
};

// Verifies AddExpectedError, HasUnexpectedErrors, and HasMetExpectedErrors end-to-end.
UCLASS()
class USelfTestSpec_ExpectedErrors : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Verifies that the runner's soft and hard timeout mechanism works.
// Uses a tiny phase timeout (0.5s) so the test completes in ~1.5s.
// RunTest stalls IsTestComplete forever; the runner's soft timeout
// records "Phase timed out" at 0.5s, hard timeout forces continuation at 1.5s.
UCLASS()
class USelfTest_PhaseTimeout : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldSkip_Implementation(FString& OutReason) const override;
	float GetPhaseTimeout_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
	bool IsTestComplete_Implementation() override;
};

// Tracks suite lifecycle callbacks for the hot-bucket reuse test:
//   SetupCount    :: exactly 1 proves the suite was reused across the bucket
//   TeardownCount :: stays 0 until end-of-bucket (catches teardown-between-tests)
UCLASS()
class UHotBucketCountSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	void SetupTestSuite_Implementation() override;
	void TeardownTestSuite_Implementation() override;

	int32 SetupCount = 0;
	int32 TeardownCount = 0;
};

// Parameterized across { "A", "B" } so one class produces two guaranteed dispatches into the
// same bucket. Both instances make identical assertions so the test is order-agnostic - a
// test randomizer couldn't regress the check.
UCLASS()
class USelfTest_HotBucketReuse : public UModularTest
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	TArray<FName> GetParameterNames_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Verifies AddTelemetryData routes through the shim into ExecutionInfo.TelemetryItems.
// Regresses if the shim isn't wired (TelemetryItems stays empty after the call).
UCLASS()
class USelfTest_Telemetry : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Verifies AddAnalyticsItem routes through the shim into ExecutionInfo.AnalyticsItems.
UCLASS()
class USelfTest_Analytics : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Inert carrier for tags/name, used by USelfTest_NameFilter + USelfTest_SuiteRunByDefault.
UCLASS()
class USelfTest_FilterStub : public UModularTest
{
	GENERATED_BODY()
public:
	FString StubTags;
	FString StubName;

	FString GetTags_Implementation() const override;
	FText GetDisplayName_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Exercises CreateNameFilter substring matching: spec inner paths, spec class names, Describe prefixes.
UCLASS()
class USelfTest_NameFilter : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves: GetTags() value is mirrored into FAutomation; multi-tag bracket parsing works;
// boolean tag patterns (AND/OR/NOT) evaluate against MTF-registered paths.
UCLASS()
class USelfTest_TagsMirroredAndPatternMatch : public UModularTest
{
	GENERATED_BODY()
public:
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves: a direct FAutomationTestFramework::RegisterAutomationTestTags call on a synthetic
// test name is queryable, then cleanly unregistered. Covers the third author path
// (direct C++ register) which the rework promised to keep working.
UCLASS()
class USelfTest_TagsDirectRegisterApplies : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves: the Automation.TestTagGlobalFilter CVar (the plumbing -TagFilter= writes through)
// is readable, set/get/clear round-trips, and survives the path the runner uses.
UCLASS()
class USelfTest_TagFilterCVarPlumbing : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves the runtime backend override wins over the cmdline value and restores the cmdline fallback when cleared.
UCLASS()
class USelfTest_BackendOverride : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves the timeout-suppression override beats the cmdline flag and the debugger check in both directions.
UCLASS()
class USelfTest_TimeoutsSuppressedOverride : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves the timeout-scale override beats the cmdline/settings max, rejects non-positive values, and restores the fallback when cleared.
UCLASS()
class USelfTest_TimeoutScaleOverride : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Suite that opts into env recycle - used as a fixture in USelfTest_EnvRecycleOverride.
UCLASS()
class URecycleOptInSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	bool ShouldRecycleEnvBetweenTests_Implementation() const override;
};

// Proves the env-recycle override beats both the suite opt-in and the cmdline flag in both directions.
UCLASS()
class USelfTest_EnvRecycleOverride : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves the run-carried overrides apply at registration, release back to baseline, and skip the flag when all-unset.
UCLASS()
class USelfTest_RunOverridesLifecycle : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Proves the claim identity fold tracks the emitted timeout args: untouched at the default state, distinct and deterministic per emitted value.
UCLASS()
class USelfTest_TimeoutOverrideConfigGuidFold : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Suite that opts out of bare RunAll via ShouldRunByDefault=false.
UCLASS()
class UOptOutSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	bool ShouldRunByDefault_Implementation() const override;
};

// Test whose suite opts out - used as a fixture in USelfTest_SuiteRunByDefault.
// Inherits StubTags/StubName from USelfTest_FilterStub so the same carrier pattern applies.
UCLASS()
class USelfTest_OptOutStub : public USelfTest_FilterStub
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
};

// Exercises UModularTestSuite::ShouldRunByDefault: default RunAll excludes opt-out suites;
// -ModularTest.Run=<plugin> honors the user and includes them.
UCLASS()
class USelfTest_SuiteRunByDefault : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Exercises the tag-filter bypass of ShouldRunByDefault: a positive tag match force-runs an opt-out;
// an exclusionary expression (NOT [X]) matches untagged tests and never forces anything.
UCLASS()
class USelfTest_TagFilterOptOutBypass : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Discovered opt-out fixture carrying a class-level tag, so a positive -TagFilter= can force it into a real run.
UCLASS()
class USelfTest_TaggedOptOutStub : public UModularTest
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	FString GetTags_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Opts out at the TEST level (suite stays default) - the decline gate's second branch, distinct from UOptOutSuite's.
UCLASS()
class USelfTest_TestLevelOptOutStub : public UModularTest
{
	GENERATED_BODY()
public:
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_TestConfig_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

UCLASS()
class USelfTest_ShimMirror_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Pins the registration-output contract at the assembly layer.
UCLASS()
class USelfTest_RegistrationContract_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

UCLASS()
class USelfTest_BackendRequirement_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Pins the on-demand dependency mount ordering, skip classification, and cycle handling.
UCLASS()
class USelfTest_DependencyMountPlan_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Pins the batched content-discovery contracts at the pure computation layer: one query per wave, one partition per companion.
UCLASS()
class USelfTest_DiscoveryBatch_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Inherits the default GetSupportedContexts (UE::MTF::All), so it is runnable in any process.
UCLASS()
class USelfTest_AllContextSuite : public UModularTestSuite
{
	GENERATED_BODY()
};

// Supports no context, so its intersection with any process is empty - always excluded by GetTests.
UCLASS()
class USelfTest_NoContextSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	EMTFTestContext GetSupportedContexts_Implementation() const override;
};

// Subscribes to the live-event hub from inside its own SetupTestSuite, so the executor's SuiteSetup
// PhaseCompleted - emitted after setup returns - is observable from a test running in this suite.
UCLASS()
class UMTFLiveEventsCaptureSuite : public UModularTestSuite
{
	GENERATED_BODY()
public:
	void SetupTestSuite_Implementation() override;
	void TeardownTestSuite_Implementation() override;

	void HandlePhaseEvent(const FModularTestPhaseEvent& Event);

	TArray<FModularTestPhaseEvent> CapturedEvents;
	FDelegateHandle CaptureHandle;
};

UCLASS()
class UMTFLiveEventsCapture_SeesOwnSetupComplete : public UModularTest
{
	GENERATED_BODY()
public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFInitReadiness_RoleGateDecisionTable : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFInitReadiness_ClientConnectRetryDecisionTable : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFInitReadiness_ClaimedSlotRecycleScope : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFInitReadiness_DisconnectResetRecycle : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFServerReadiness_GateDecision : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_ExternalSessionRoleSpec : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class USelfTest_RoleLaunchStateFold : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
