// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "IAutomationControllerManager.h"
#include "Internationalization/LocKeyFuncs.h"
#include "Misc/AutomationTest.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Templates/ValueOrError.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "DelegateHandleRaii.h"

#include "PythonTestRunner.generated.h"

/// Search parameters for Python tests.
///
/// Mirrors _unittest_runner.unittest_runner.TestSearchOptions, which is where the
/// defaults for any field left empty here come from.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestRunnerSearchOptions
{
	GENERATED_BODY()

	/// Python module / package to search under.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString RootModule;

	/// Glob used to match test module names.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString TestModuleGlob;

	/// Globs used to match individual test names.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	TArray<FString> TestNameGlobs;
};

/// One test's outcome within a run.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestOutcome
{
	GENERATED_BODY()

	/// Fully qualified name of the test.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString TestId;

	/// Whether the test itself passed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	bool bIsSuccessful = false;

	/// This test's own failure text, the reason its class or module fixture skipped it, or a
	/// note that the fixture failed. A fixture-skipped test is successful and still has text.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString Message;
};

/// How long a still-running test has been executing.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestRunningElapsed
{
	GENERATED_BODY()

	/// Fully qualified name of the test.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString TestId;

	/// Seconds since this test's own setUp() began.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	float ElapsedSeconds = 0.0f;
};

/// Tests found by a discovery request.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestDiscovery
{
	GENERATED_BODY()

	/// Whether discovery ran. False means Error says why, rather than there being no tests.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	bool bSucceeded = false;

	/// Ids discovered, empty when none matched.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	TArray<FString> TestIds;

	/// Why discovery failed. Only meaningful when bSucceeded is false.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString Error;
};

/// Handle to a started run.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestRunHandle
{
	GENERATED_BODY()

	/// Whether the run started. False means Error says why.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	bool bSucceeded = false;

	/// Addresses the run in GetRunStatus() and DiscardRun().
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString RunId;

	/// Ids the run will execute.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	TArray<FString> TestIds;

	/// Why the run could not be started. Only meaningful when bSucceeded is false.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString Error;
};

/// Snapshot of a run's progress.
USTRUCT(BlueprintType, Category="PythonTestRunner")
struct FPythonTestRunStatus
{
	GENERATED_BODY()

	/// Whether the status could be read. False means Error says why.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	bool bSucceeded = false;

	/// Whether the run has finished, including its class and module fixtures.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	bool bIsComplete = false;

	/// Outcome of each test that has finished so far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	TArray<FPythonTestOutcome> Outcomes;

	/// Elapsed time of each test still running. Absent from both this and Outcomes if not
	/// started yet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	TArray<FPythonTestRunningElapsed> RunningTests;

	/// A class or module fixture failure, belonging to the run rather than to any one test.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString SuiteError;

	/// Why the status could not be read. Only meaningful when bSucceeded is false.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PythonTestRunner")
	FString Error;
};

/// Discovers and runs Python tests on behalf of FPythonAutomationTest.
///
/// Implementations translate the calls below; those returning a struct report failures in its
/// Error, so a caller can tell a broken implementation from one that found nothing.
UCLASS(Blueprintable, MinimalAPI)
class UPythonTestBridge : public UObject
{
	GENERATED_BODY()

public:
	/// Discover every test id matching search options.
	///
	/// @param SearchOptions Scope to discover within.
	///
	/// @returns The ids found, or an error if discovery could not run.
	UFUNCTION(BlueprintNativeEvent, Category="PythonTestRunner")
	FPythonTestDiscovery DiscoverTests(const FPythonTestRunnerSearchOptions& SearchOptions);
	virtual FPythonTestDiscovery DiscoverTests_Implementation(
		const FPythonTestRunnerSearchOptions& SearchOptions)
	{
		FPythonTestDiscovery Discovery;
		Discovery.Error = NoImplementationError(TEXT("DiscoverTests"));
		return Discovery;
	}

	/// Start running tests, returning immediately with a handle to poll.
	///
	/// @param SearchOptions Scope to discover within.
	/// @param TestIds Ids to run. Empty runs everything discovered. Ids discovery does not
	///   yield are dropped.
	///
	/// @returns Handle addressing the run and listing what it covers, or an error if it could
	///   not be started.
	UFUNCTION(BlueprintNativeEvent, Category="PythonTestRunner")
	FPythonTestRunHandle StartRun(
		const FPythonTestRunnerSearchOptions& SearchOptions, const TArray<FString>& TestIds);
	virtual FPythonTestRunHandle StartRun_Implementation(
		const FPythonTestRunnerSearchOptions& SearchOptions, const TArray<FString>& TestIds)
	{
		FPythonTestRunHandle Handle;
		Handle.Error = NoImplementationError(TEXT("StartRun"));
		return Handle;
	}

	/// Get a run's progress so far.
	///
	/// @param RunId Run to query, as returned by StartRun().
	///
	/// @returns The run's status, or an error if it could not be read.
	UFUNCTION(BlueprintNativeEvent, Category="PythonTestRunner")
	FPythonTestRunStatus GetRunStatus(const FString& RunId);
	virtual FPythonTestRunStatus GetRunStatus_Implementation(const FString& RunId)
	{
		FPythonTestRunStatus Status;
		Status.Error = NoImplementationError(TEXT("GetRunStatus"));
		return Status;
	}

	/// Forget a run and its results.
	///
	/// @param RunId Run to release, as returned by StartRun(). Unknown ids are ignored.
	UFUNCTION(BlueprintNativeEvent, Category="PythonTestRunner")
	void DiscardRun(const FString& RunId);
	virtual void DiscardRun_Implementation(const FString& RunId) {}

private:
	/// Error the defaults above report, so an unimplemented bridge names itself.
	static FString NoImplementationError(const TCHAR* FunctionName)
	{
		return FString::Printf(
			TEXT("UPythonTestBridge has no implementation: override %s in a subclass. A Python "
				"bridge whose override no longer matches this function reaches this too."),
			FunctionName);
	}
};

// Used to access internals of FPythonAutomationTest in tests.
class FPythonAutomationTestAccessor;

class UPythonTestRunner;

namespace UE::PythonScriptPlugin
{
	/// Presents Python tests to the automation framework, running them through a bridge.
	///
	/// A run covers every enabled id sharing the requested test's class, so a class's tests
	/// share one setUpClass(). It outlives the RunTest() that opened it, and whichever test
	/// reports last releases it.
	class FPythonAutomationTest :
		public FAutomationTestBase,
		public TSharedFromThis<FPythonAutomationTest>
	{
		friend FPythonAutomationTestAccessor;

	public:
		/// Construct a Python automation test.
		///
		/// @param Name Base name of the test case (e.g. My.Tests) which will be prefixed
		///   to all Python test case names in the test automation view.
		/// @param SearchOptions Options used to discover Python test cases.
		/// @param Owner Runner this test belongs to, which owns the bridge it calls.
		/// @param TimeoutInSeconds Longest a single test's own setUp()/test/tearDown() may run.
		FPythonAutomationTest(
			const FString& Name,
			const FPythonTestRunnerSearchOptions& SearchOptions,
			UPythonTestRunner* Owner,
			float TimeoutInSeconds = 60.0f);
		virtual ~FPythonAutomationTest() override;

		virtual EAutomationTestFlags GetTestFlags() const override;
		virtual FString GetBeautifiedTestName() const override;
		virtual uint32 GetRequiredDeviceNum() const override;

		/// Discover Python tests.
		///
		/// @param OutBeautifiedNames Same as OutTestCommands.
		/// @param OutTestCommands Fully qualified names of Python tests discovered by this
		///   class.
		virtual void GetTests(
			TArray<FString>& OutBeautifiedNames,
			TArray<FString>& OutTestCommands) const override;

		/// Run requested Python test.
		///
		/// @param Parameters Test command to execute (see GetTests()).
		///
		/// @returns true if the test started, false otherwise.
		virtual bool RunTest(const FString& Parameters) override;

		/// Abandon the run currently in flight, if any, without waiting for it to finish.
		void AbandonCurrentRun();

	private:
		// The bridge to call, which the owning runner constructs and replaces as needed.
		UPythonTestBridge* GetBridge() const;

		// Ids enabled for this test that share TestId's class, so a run batches only that
		// class's tests together.
		TArray<FString> GetEnabledTestIds(const FString& TestId) const;

		// Start a run covering TestId and its currently enabled classmates, returning an
		// error if it could not be started.
		TValueOrError<FString, FString> StartRunCovering(const FString& TestId);

		// Poll the current run for TestId, returning false to continue polling and true to
		// stop. Reports the test's failure, and any fixture failure, as automation errors.
		bool PollForTestCompletion(const FString& TestId);

		// Release the current run once every test it covers has been reported.
		void DiscardRunIfFullyReported();

		// Report TestId as timed out and stop owing it. Stopping owing it is the part that
		// matters: a test the framework has given up on would otherwise hold its run open for
		// good, and the next request for that id would poll a run nothing will ever complete.
		void ReportTimedOut(const FString& TestId);

	private:
		FPythonTestRunnerSearchOptions SearchOptions;

		// Weak: the runner is a UObject and may be collected while this shared test outlives it.
		TWeakObjectPtr<UPythonTestRunner> Owner;

		// Supplies the automation controller's enabled test names. Indirected because the
		// controller is a global, and is itself mid-run whenever this code executes.
		TFunction<TArray<FString>()> EnabledTestNamesDelegate;

		float TimeoutInSeconds;

		// Run currently in flight, empty when there is none. The bridge owns the run and its
		// results; this is only the handle addressing them.
		FString CurrentRunId;

		// Ids the current run covers that are not yet reported to the framework. Case-sensitive
		// keys, as in ContainsTestId(). Emptying it means the run can be discarded.
		TSet<FString, FLocKeySetFuncs> UnreportedTestIds;

		// How many tests the current run had finished as of the last poll.
		int32 LastObservedOutcomeCount = 0;

		// Wall-clock time something in the run was last seen running or finishing.
		double LastRunProgressSeconds = 0.0;

		// Set once a test in this run is confirmed timed out, so its still-blocked classmates
		// time out immediately instead of separately waiting out the same fate.
		bool bCurrentRunTimedOut = false;
	};
}

/// Python automation test runner.
UCLASS(MinimalAPI, BlueprintType, Category="PythonTestRunner")
class UPythonTestRunner : public UObject
{
	// Used to access internals of this class in tests.
	friend class FPythonTestRunnerAccessor;

	// Calls GetBridge() on the runner that owns it.
	friend class UE::PythonScriptPlugin::FPythonAutomationTest;

	GENERATED_BODY()

public:
	virtual ~UPythonTestRunner() override;

	/// Discover tests.
	///
	/// @returns Test IDs discovered by this runner.
	UFUNCTION(BlueprintCallable, Category="PythonTestRunner")
	TArray<FString> GetTests() const;

	/// Run a test.
	///
	/// @param TestId Python test ID to run. This must be a test ID returned by
	///    GetTests().
	UFUNCTION(BlueprintCallable, Category="PythonTestRunner")
	void RunTest(const FString& TestId);

	/// Give up this runner's tests and the base name they were registered under.
	///
	/// Call before creating a replacement for the same name: dropping the last reference is not
	/// enough, as the name stays claimed until this object is collected. Doing nothing when
	/// already released.
	UFUNCTION(BlueprintCallable, Category="PythonTestRunner")
	void Release();

	/// Registers the bridge class used by Create() calls that omit BridgeClass.
	///
	/// @param BridgeClass Default bridge implementation. See UPythonTestBridge.
	UFUNCTION(BlueprintCallable, Category="PythonTestRunner")
	static void SetDefaultBridgeClass(TSubclassOf<UPythonTestBridge> BridgeClass);

	/// Read the registered default bridge class.
	///
	/// @returns The bridge class Create() falls back to, or null if none is registered.
	static TSubclassOf<UPythonTestBridge> GetDefaultBridgeClass();

private:
	// Built on demand and replaced if invalidated. Null if no class is available. Private:
	// handing it out would let a caller drive runs this runner cannot see.
	UPythonTestBridge* GetBridge();

	// Ensure the instance is initialized, otherwise log an error and return false.
	bool CheckInitialized() const;

	// Initialize the instance.
	void Initialize(
		const FString& BaseName,
		const FPythonTestRunnerSearchOptions& SearchOptions,
		float TimeoutInSeconds,
		TSubclassOf<UPythonTestBridge> BridgeClass);

	// Bound to the automation controller's OnTestsAvailable delegate; abandons a run left in
	// flight once it reports no run is currently active.
	void OnAutomationControllerStateChanged(EAutomationControllerModuleState::Type NewState);

private:
	TSharedPtr<UE::PythonScriptPlugin::FPythonAutomationTest> Test;

	// Strong reference keeping the bridge alive: nothing else roots it.
	UPROPERTY()
	TObjectPtr<UPythonTestBridge> Bridge;

	// Bridge class passed to Create(), or null when it asked for the registered default. Null is
	// kept distinct so GetBridge() re-reads the default rather than pinning whichever class
	// happened to be registered at creation time.
	UPROPERTY()
	TSubclassOf<UPythonTestBridge> ExplicitBridgeClass;

	// Runs a test by name. Overridable by tests, which cannot recursively drive the
	// automation framework.
	TFunction<void(const FString&)> RunTestDelegate;

	UE::PythonScriptPlugin::FDelegateHandleRaii OnExitDelegateHandle;
	UE::PythonScriptPlugin::FDelegateHandleRaii ControllerStateChangedHandle;

public:
	/// Create a test runner.
	///
	/// A plugin registering its own tests usually wants
	/// _unittest_runner.unittest_runner_bridge.register_test_runner() instead, which
	/// calls this, scopes the search to the calling package, and keeps the result referenced.
	///
	/// @param BaseName Base name prefixed to every discovered test id in the automation test
	///   view, e.g. My.Tests. Each runner needs its own, as registration is keyed by it.
	/// @param SearchOptions Options used to discover test cases.
	/// @param TimeoutInSeconds See FPythonAutomationTest's constructor.
	/// @param BridgeClass Bridge implementation to use, or null for the registered default
	///   (see SetDefaultBridgeClass).
	///
	/// @returns Instance holding a FPythonAutomationTest, or nullptr if it could not be
	///   initialized. The caller is responsible for keeping the returned instance referenced;
	///   it is collected like any other UObject once unreachable.
	UFUNCTION(BlueprintCallable, Category="PythonTestRunner")
	static UPythonTestRunner* Create(
		const FString& BaseName,
		const FPythonTestRunnerSearchOptions& SearchOptions,
		float TimeoutInSeconds = 60.0f,
		TSubclassOf<UPythonTestBridge> BridgeClass = nullptr);
};
