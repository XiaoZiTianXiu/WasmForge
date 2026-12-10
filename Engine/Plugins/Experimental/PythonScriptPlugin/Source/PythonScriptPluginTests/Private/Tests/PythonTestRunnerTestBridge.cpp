// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonTestRunnerTestBridge.h"

void UPythonTestRunnerTestBridge::SetTestOutcome(
	const FString& TestId, bool bSuccessful, const FString& Message)
{
	FOutcome& Outcome = OutcomesById.FindOrAdd(TestId);
	Outcome.bSuccessful = bSuccessful;
	Outcome.Message = Message;
}

void UPythonTestRunnerTestBridge::SetSuiteError(const FString& SuiteError)
{
	ConfiguredSuiteError = SuiteError;
}

void UPythonTestRunnerTestBridge::SetError(const FString& Error)
{
	ConfiguredError = Error;
}

void UPythonTestRunnerTestBridge::SetTestComplete(const FString& TestId, bool bComplete)
{
	OutcomesById.FindOrAdd(TestId).bComplete = bComplete;
}

void UPythonTestRunnerTestBridge::SetTestElapsedSeconds(
	const FString& TestId, float ElapsedSeconds)
{
	ElapsedSecondsById.Add(TestId, ElapsedSeconds);
}

void UPythonTestRunnerTestBridge::SetRunComplete(bool bComplete)
{
	bRunComplete = bComplete;
}

void UPythonTestRunnerTestBridge::SetOmitFromRun(const FString& TestId, bool bOmit)
{
	if (bOmit)
	{
		OmittedFromRunIds.Add(TestId);
	}
	else
	{
		OmittedFromRunIds.Remove(TestId);
	}
}

FPythonTestDiscovery UPythonTestRunnerTestBridge::DiscoverTests_Implementation(
	const FPythonTestRunnerSearchOptions& SearchOptions)
{
	FPythonTestDiscovery Discovery;
	if (!ConfiguredError.IsEmpty())
	{
		Discovery.Error = ConfiguredError;
		return Discovery;
	}
	Discovery.bSucceeded = true;
	Discovery.TestIds = SearchOptions.TestNameGlobs;
	return Discovery;
}

FPythonTestRunHandle UPythonTestRunnerTestBridge::StartRun_Implementation(
	const FPythonTestRunnerSearchOptions& SearchOptions, const TArray<FString>& TestIds)
{
	FPythonTestRunHandle Handle;
	if (!ConfiguredError.IsEmpty())
	{
		Handle.Error = ConfiguredError;
		return Handle;
	}
	LastRunTestIds = TestIds;
	LastRunSearchOptions = SearchOptions;
	TArray<FString> CoveredTestIds = TestIds.FilterByPredicate(
		[this](const FString& TestId)
		{
			return !OmittedFromRunIds.Contains(TestId);
		});
	Handle.bSucceeded = true;
	Handle.RunId = FString::Printf(TEXT("run-%d"), NextRunId++);
	Handle.TestIds = CoveredTestIds;
	TestIdsByRunId.Add(Handle.RunId, CoveredTestIds);
	return Handle;
}

FPythonTestRunStatus UPythonTestRunnerTestBridge::GetRunStatus_Implementation(
	const FString& RunId)
{
	FPythonTestRunStatus Status;
	if (!ConfiguredError.IsEmpty())
	{
		Status.Error = ConfiguredError;
		return Status;
	}
	const TArray<FString>* TestIds = TestIdsByRunId.Find(RunId);
	if (!TestIds)
	{
		Status.Error = FString::Printf(TEXT("Unknown run %s"), *RunId);
		return Status;
	}
	Status.bSucceeded = true;
	Status.bIsComplete = bRunComplete;
	Status.SuiteError = ConfiguredSuiteError;
	for (const FString& TestId : *TestIds)
	{
		const FOutcome* Outcome = OutcomesById.Find(TestId);
		if (Outcome && !Outcome->bComplete)
		{
			// Unconfigured means not started yet, not "running for zero seconds".
			if (const float* ElapsedSeconds = ElapsedSecondsById.Find(TestId))
			{
				FPythonTestRunningElapsed& Running = Status.RunningTests.AddDefaulted_GetRef();
				Running.TestId = TestId;
				Running.ElapsedSeconds = *ElapsedSeconds;
			}
			continue;
		}
		FPythonTestOutcome& Reported = Status.Outcomes.AddDefaulted_GetRef();
		Reported.TestId = TestId;
		Reported.bIsSuccessful = Outcome ? Outcome->bSuccessful : true;
		Reported.Message = Outcome ? Outcome->Message : FString();
	}
	return Status;
}

void UPythonTestRunnerTestBridge::DiscardRun_Implementation(const FString& RunId)
{
	DiscardedRunIds.Add(RunId);
	TestIdsByRunId.Remove(RunId);
}
