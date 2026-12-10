// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Internationalization/LocKeyFuncs.h"
#include "UObject/Object.h"

#include "PythonTestRunner.h"

#include "PythonTestRunnerTestBridge.generated.h"

// Test-only UPythonTestBridge implementation with each test id's eventual outcome configured
// directly, rather than delegating to a real Python test run. By default runs complete as
// soon as they start, so a spec sees a finished run on its first poll.
UCLASS()
class UPythonTestRunnerTestBridge : public UPythonTestBridge
{
	GENERATED_BODY()

public:
	// Configures TestId's outcome for runs that cover it. Ids left unconfigured pass.
	void SetTestOutcome(
		const FString& TestId, bool bSuccessful, const FString& Message = FString());

	// Configures the fixture failure reported against the run as a whole.
	void SetSuiteError(const FString& SuiteError);

	// Makes every subsequent DiscoverTests()/StartRun()/GetRunStatus() report this error
	// instead of succeeding, so a spec can exercise a bridge that is broken rather than empty.
	void SetError(const FString& Error);

	// Whether TestId has finished, and so appears in a run's outcomes. Ids left unconfigured
	// have finished. Independent of SetRunComplete(), so a spec can model a run still going
	// with some of its tests already done, or a finished run that never accounted for a test.
	void SetTestComplete(const FString& TestId, bool bComplete);

	// Configures TestId as running for this many seconds. Pair with SetTestComplete(TestId,
	// false); an incomplete id with nothing configured here is reported as not yet started.
	void SetTestElapsedSeconds(const FString& TestId, float ElapsedSeconds);

	// Whether runs report themselves finished.
	void SetRunComplete(bool bComplete);

	// Drops TestId from the handle StartRun() returns, so a spec can model a run that does not
	// cover everything it was asked for.
	void SetOmitFromRun(const FString& TestId, bool bOmit = true);

	// Ids passed to the most recent StartRun() call.
	const TArray<FString>& GetLastRunTestIds() const { return LastRunTestIds; }

	// Search options passed to the most recent StartRun() call. The real bridge re-discovers
	// under these and drops ids they do not yield, so passing the wrong ones covers nothing.
	const FPythonTestRunnerSearchOptions& GetLastRunSearchOptions() const
	{
		return LastRunSearchOptions;
	}

	// How many runs StartRun() has handed out, so a caller can tell reusing a run in flight
	// from starting a second one.
	int32 GetStartedRunCount() const { return NextRunId; }

	// Ids passed to DiscardRun(), in call order.
	const TArray<FString>& GetDiscardedRunIds() const { return DiscardedRunIds; }

	// Reports SearchOptions.TestNameGlobs as the discovered ids, so a spec's search options
	// are also its test list.
	virtual FPythonTestDiscovery DiscoverTests_Implementation(
		const FPythonTestRunnerSearchOptions& SearchOptions) override;
	virtual FPythonTestRunHandle StartRun_Implementation(
		const FPythonTestRunnerSearchOptions& SearchOptions,
		const TArray<FString>& TestIds) override;
	virtual FPythonTestRunStatus GetRunStatus_Implementation(const FString& RunId) override;
	virtual void DiscardRun_Implementation(const FString& RunId) override;

private:
	struct FOutcome
	{
		bool bSuccessful = true;
		FString Message;
		bool bComplete = true;
	};

	// Case-sensitive keys so ids differing only in case stay distinct, as Python treats them.
	TMap<FString, FOutcome, FDefaultSetAllocator, FLocKeyMapFuncs<FOutcome>> OutcomesById;
	TMap<FString, float, FDefaultSetAllocator, FLocKeyMapFuncs<float>> ElapsedSecondsById;
	TMap<FString, TArray<FString>, FDefaultSetAllocator, FLocKeyMapFuncs<TArray<FString>>>
		TestIdsByRunId;
	TArray<FString> LastRunTestIds;
	FPythonTestRunnerSearchOptions LastRunSearchOptions;
	TArray<FString> DiscardedRunIds;
	TSet<FString, FLocKeySetFuncs> OmittedFromRunIds;
	FString ConfiguredSuiteError;
	FString ConfiguredError;
	bool bRunComplete = true;
	int32 NextRunId = 0;
};
