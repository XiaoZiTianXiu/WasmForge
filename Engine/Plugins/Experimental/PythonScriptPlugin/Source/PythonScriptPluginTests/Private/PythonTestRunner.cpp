// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonTestRunner.h"

#include "Engine/Engine.h"
#include "HAL/PlatformTime.h"
#include "IAutomationControllerManager.h"
#include "IAutomationControllerModule.h"
#include "Misc/AssertionMacros.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

#include "Module.h"

namespace
{
	// Bridge class used by Create() calls that omit their own (see
	// UPythonTestRunner::SetDefaultBridgeClass). Held by a strong pointer because a
	// script-generated class has no owning native module and isn't rooted, so nothing else would
	// keep it alive.
	TStrongObjectPtr<UClass> GDefaultBridgeClass;

	// Returns the enabled test names the automation controller reports, or none when it is
	// unavailable.
	TArray<FString> GetEnabledTestNamesFromController()
	{
		TArray<FString> EnabledTestNames;
		if (IAutomationControllerModule* ControllerModule =
				FModuleManager::GetModulePtr<IAutomationControllerModule>("AutomationController"))
		{
			ControllerModule->GetAutomationController()->GetEnabledTestNames(EnabledTestNames);
		}
		return EnabledTestNames;
	}

	// Whether TestIds already holds exactly TestId. Used in place of TArray::Contains and
	// AddUnique, which compare with FString::operator== and so fold case, merging ids Python
	// treats as distinct.
	bool ContainsTestId(const TArray<FString>& TestIds, const FString& TestId)
	{
		return TestIds.ContainsByPredicate(
			[&TestId](const FString& Candidate)
			{
				return Candidate.Equals(TestId, ESearchCase::CaseSensitive);
			});
	}

	void AddUniqueTestId(TArray<FString>& TestIds, const FString& TestId)
	{
		if (!ContainsTestId(TestIds, TestId))
		{
			TestIds.Add(TestId);
		}
	}

	// Returns the names belonging to TestNamePrefix, with that prefix stripped back off.
	TArray<FString> FilterEnabledTestIdsForPrefix(
		const TArray<FString>& EnabledTestNames, const FString& TestNamePrefix)
	{
		TArray<FString> Result;
		const FString FullNamePrefix = TestNamePrefix + TEXT(".");
		for (const FString& EnabledName : EnabledTestNames)
		{
			if (EnabledName.StartsWith(FullNamePrefix, ESearchCase::CaseSensitive))
			{
				AddUniqueTestId(Result, EnabledName.RightChop(FullNamePrefix.Len()));
			}
		}
		return Result;
	}

	// TestId's class scope: everything up to and including its last '.'. Empty if TestId has
	// no class to group with.
	FString ClassPrefixOf(const FString& TestId)
	{
		int32 LastDotIndex;
		if (!TestId.FindLastChar(TEXT('.'), LastDotIndex))
		{
			return FString();
		}
		return TestId.Left(LastDotIndex + 1);
	}

	// Returns the ids from TestIds that share TestId's class, so a run only batches classmates.
	TArray<FString> FilterToSameClass(const TArray<FString>& TestIds, const FString& TestId)
	{
		const FString ClassPrefix = ClassPrefixOf(TestId);
		if (ClassPrefix.IsEmpty())
		{
			return {};
		}
		TArray<FString> Result;
		for (const FString& Candidate : TestIds)
		{
			if (Candidate.StartsWith(ClassPrefix, ESearchCase::CaseSensitive))
			{
				AddUniqueTestId(Result, Candidate);
			}
		}
		return Result;
	}

	// Backstop if PollForTestCompletion() never resolves on its own; sized to be longer than
	// any one suite should take.
	constexpr float PollingFailsafeSeconds = 3600.0f;
}

namespace UE::PythonScriptPlugin
{
	FPythonAutomationTest::FPythonAutomationTest(
		const FString& Name, const FPythonTestRunnerSearchOptions& InSearchOptions,
		UPythonTestRunner* InOwner, float InTimeoutInSeconds) :
		FAutomationTestBase(Name, false),
		SearchOptions(InSearchOptions),
		Owner(InOwner),
		EnabledTestNamesDelegate(&GetEnabledTestNamesFromController),
		TimeoutInSeconds(InTimeoutInSeconds)
	{
	}
	FPythonAutomationTest::~FPythonAutomationTest() {}

	UPythonTestBridge* FPythonAutomationTest::GetBridge() const
	{
		UPythonTestRunner* Runner = Owner.Get();
		return Runner ? Runner->GetBridge() : nullptr;
	}

	TArray<FString> FPythonAutomationTest::GetEnabledTestIds(const FString& TestId) const
	{
		check(EnabledTestNamesDelegate);
		TArray<FString> EnabledForRunner =
			FilterEnabledTestIdsForPrefix(EnabledTestNamesDelegate(), GetTestName());
		return FilterToSameClass(EnabledForRunner, TestId);
	}

	EAutomationTestFlags FPythonAutomationTest::GetTestFlags() const
	{
		return EAutomationTestFlags::EditorContext |
			EAutomationTestFlags::ProductFilter |
			EAutomationTestFlags::CriticalPriority;
	}

	FString FPythonAutomationTest::GetBeautifiedTestName() const { return GetTestName(); }

	uint32 FPythonAutomationTest::GetRequiredDeviceNum() const { return 1; }

	void FPythonAutomationTest::GetTests(
		TArray<FString>& OutBeautifiedNames,
		TArray <FString>& OutTestCommands) const
	{
		UPythonTestBridge* BridgeObject = GetBridge();
		if (!BridgeObject)
		{
			UE_LOGF(
				LogPythonScriptPluginTests, Error, "Discovering %ls tests failed, no bridge configured",
				*GetTestName());
			return;
		}
		FPythonTestDiscovery Discovery = BridgeObject->DiscoverTests(SearchOptions);
		if (!Discovery.bSucceeded)
		{
			UE_LOGF(
				LogPythonScriptPluginTests, Error, "Discovering %ls tests failed: %ls",
				*GetTestName(), *Discovery.Error);
			return;
		}
		if (Discovery.TestIds.Num() == 0)
		{
			UE_LOGF(
				LogPythonScriptPluginTests, Error, "Discovering %ls tests found none",
				*GetTestName());
			return;
		}
		OutBeautifiedNames = Discovery.TestIds;
		OutTestCommands = Discovery.TestIds;
	}

	bool FPythonAutomationTest::RunTest(const FString& Parameters)
	{
		if (!UnreportedTestIds.Contains(Parameters))
		{
			// Not covered by a run already in flight, so start one that batches this test with
			// its enabled classmates.
			TValueOrError<FString, FString> MaybeStarted = StartRunCovering(Parameters);
			if (MaybeStarted.HasError())
			{
				UE_LOGF(LogPythonScriptPluginTests, Error, "%ls", *MaybeStarted.GetError());
				return false;
			}
		}

		if (!PollForTestCompletion(Parameters))
		{
			AddCommand(
				new FUntilCommand(
					[This = AsShared(), TestId = Parameters]() -> bool
					{
						return This->PollForTestCompletion(TestId);
					},
					[This = AsShared(), TestId = Parameters]() -> bool
					{
						This->ReportTimedOut(TestId);
						return true;
					},
					PollingFailsafeSeconds));
		}
		return true;
	}

	TValueOrError<FString, FString> FPythonAutomationTest::StartRunCovering(
		const FString& TestId)
	{
		UPythonTestBridge* BridgeObject = GetBridge();
		if (!BridgeObject)
		{
			return MakeError(
				FString::Printf(
					TEXT("Running %s test %s failed, no bridge configured"),
					*GetTestName(), *TestId));
		}

		TArray<FString> TestIds = GetEnabledTestIds(TestId);
		AddUniqueTestId(TestIds, TestId);

		AbandonCurrentRun();
		FPythonTestRunHandle Handle = BridgeObject->StartRun(SearchOptions, TestIds);
		if (!Handle.bSucceeded)
		{
			return MakeError(
				FString::Printf(
					TEXT("Running %s test %s failed: %s"),
					*GetTestName(), *TestId, *Handle.Error));
		}
		if (!ContainsTestId(Handle.TestIds, TestId))
		{
			// The bridge already started this run; nothing else references its id, so it has
			// to be released here or it leaks in the bridge for the life of the process.
			BridgeObject->DiscardRun(Handle.RunId);
			return MakeError(
				FString::Printf(
					TEXT("Running %s test %s failed. Requested test was not among the ")
					TEXT("%d test(s) the run covers."),
					*GetTestName(), *TestId, Handle.TestIds.Num()));
		}
		CurrentRunId = Handle.RunId;
		UnreportedTestIds.Append(Handle.TestIds);
		return MakeValue(CurrentRunId);
	}

	bool FPythonAutomationTest::PollForTestCompletion(const FString& TestId)
	{
		// NOTE: RunTest() polls once inline, then repeats this from an FUntilCommand under a
		// timeout.
		UPythonTestBridge* BridgeObject = GetBridge();
		if (!BridgeObject || CurrentRunId.IsEmpty())
		{
			// Fail fast here instead of polling until timeout. Named apart because a missing
			// bridge and a missing run are different problems to chase.
			UnreportedTestIds.Remove(TestId);
			AddError(
				FString::Printf(
					TEXT("Getting %s test %s status failed, %s"),
					*GetTestName(), *TestId,
					BridgeObject ? TEXT("no run in flight") : TEXT("no bridge configured")));
			return true;
		}

		if (bCurrentRunTimedOut)
		{
			ReportTimedOut(TestId);
			return true;
		}

		FPythonTestRunStatus Status = BridgeObject->GetRunStatus(CurrentRunId);
		if (!Status.bSucceeded)
		{
			UnreportedTestIds.Remove(TestId);
			AddError(
				FString::Printf(
					TEXT("Getting %s test %s status failed: %s"),
					*GetTestName(), *TestId, *Status.Error));
			DiscardRunIfFullyReported();
			return true;
		}

		// Tracked across every id polled, not just TestId: this is evidence the run is alive.
		if (Status.RunningTests.Num() > 0 || Status.Outcomes.Num() > LastObservedOutcomeCount)
		{
			LastObservedOutcomeCount = Status.Outcomes.Num();
			LastRunProgressSeconds = FPlatformTime::Seconds();
		}

		const FPythonTestOutcome* Outcome = Status.Outcomes.FindByPredicate(
			[&TestId](const FPythonTestOutcome& Candidate)
			{
				return Candidate.TestId.Equals(TestId, ESearchCase::CaseSensitive);
			});
		if (!Outcome)
		{
			// Any test in the run, not just TestId: they run in strict sequence, so one
			// overrunning blocks every other unreported test behind it.
			const FPythonTestRunningElapsed* Overrun = Status.RunningTests.FindByPredicate(
				[this](const FPythonTestRunningElapsed& Candidate)
				{
					return Candidate.ElapsedSeconds > TimeoutInSeconds;
				});
			if (Overrun)
			{
				if (UnreportedTestIds.Num() > 1)
				{
					bCurrentRunTimedOut = true;
				}
				ReportTimedOut(TestId);
				return true;
			}
			if (Status.RunningTests.Num() == 0 &&
				FPlatformTime::Seconds() - LastRunProgressSeconds > TimeoutInSeconds)
			{
				// Presumed dead, e.g. a hung class or module fixture.
				if (UnreportedTestIds.Num() > 1)
				{
					bCurrentRunTimedOut = true;
				}
				ReportTimedOut(TestId);
				return true;
			}
			if (!Status.bIsComplete)
			{
				return false;
			}
			UnreportedTestIds.Remove(TestId);
			AddError(
				FString::Printf(
					TEXT("Running %s test %s finished without reporting a result"),
					*GetTestName(), *TestId));
			DiscardRunIfFullyReported();
			return true;
		}

		if (UnreportedTestIds.Num() == 1 && !Status.bIsComplete)
		{
			// tearDownClass()/tearDownModule() can still be running after this test's own
			// outcome is recorded; discarding now could drop a suite error reported moments
			// later, with nothing left to record it against.
			return false;
		}

		UnreportedTestIds.Remove(TestId);
		if (!Outcome->bIsSuccessful)
		{
			AddError(
				Outcome->Message.IsEmpty()
					? TEXT("Expected 'Test succeeded' to be true.")
					: Outcome->Message);
		}
		if (!Status.SuiteError.IsEmpty())
		{
			// Reported against every test in the run: a fixture failure invalidates the group,
			// but it is the group that failed rather than this test.
			AddError(
				FString::Printf(
					TEXT("A class or module fixture in this test's group failed: %s"),
					*Status.SuiteError));
		}
		DiscardRunIfFullyReported();
		return true;
	}

	void FPythonAutomationTest::DiscardRunIfFullyReported()
	{
		if (CurrentRunId.IsEmpty() || UnreportedTestIds.Num() > 0)
		{
			return;
		}
		if (UPythonTestBridge* BridgeObject = GetBridge())
		{
			BridgeObject->DiscardRun(CurrentRunId);
		}
		CurrentRunId.Empty();
	}

	void FPythonAutomationTest::ReportTimedOut(const FString& TestId)
	{
		UnreportedTestIds.Remove(TestId);
		DiscardRunIfFullyReported();
		AddError(
			FString::Printf(
				TEXT("Running %s test %s timed out"), *GetTestName(), *TestId));
	}

	void FPythonAutomationTest::AbandonCurrentRun()
	{
		if (!CurrentRunId.IsEmpty())
		{
			if (UPythonTestBridge* BridgeObject = GetBridge())
			{
				BridgeObject->DiscardRun(CurrentRunId);
			}
			CurrentRunId.Empty();
		}
		UnreportedTestIds.Empty();
		LastObservedOutcomeCount = 0;
		LastRunProgressSeconds = FPlatformTime::Seconds();
		bCurrentRunTimedOut = false;
	}
}

UPythonTestRunner::~UPythonTestRunner()
{
	Release();
}

TArray<FString> UPythonTestRunner::GetTests() const
{
	TArray<FString> IgnoredNames;
	TArray<FString> TestIds;
	if (CheckInitialized()) Test->GetTests(IgnoredNames, TestIds);
	return TestIds;
}

void UPythonTestRunner::RunTest(const FString& TestId)
{
	if (CheckInitialized())
	{
		check(RunTestDelegate.IsSet());
		RunTestDelegate(FString::Printf(TEXT("%s.%s"), *Test->GetTestName(), *TestId));
	}
}

bool UPythonTestRunner::CheckInitialized() const
{
	if (!Test.IsValid())
	{
		UE_LOGF(LogPythonScriptPluginTests, Error, "PythonTestRunner must be instanced using create()");
		return false;
	}
	return true;
}

void UPythonTestRunner::SetDefaultBridgeClass(TSubclassOf<UPythonTestBridge> BridgeClass)
{
	GDefaultBridgeClass.Reset(BridgeClass.Get());
}

TSubclassOf<UPythonTestBridge> UPythonTestRunner::GetDefaultBridgeClass()
{
	return TSubclassOf<UPythonTestBridge>(GDefaultBridgeClass.Get());
}

void UPythonTestRunner::Initialize(
	const FString& BaseName,
	const FPythonTestRunnerSearchOptions& SearchOptions,
	float TimeoutInSeconds,
	TSubclassOf<UPythonTestBridge> BridgeClass)
{
	Release();
	ExplicitBridgeClass = BridgeClass;
	if (!GetBridge())
	{
		UE_LOGF(
			LogPythonScriptPluginTests, Error,
			"Creating %ls failed, no bridge class was passed and no default is registered (see "
			"UPythonTestRunner::SetDefaultBridgeClass)",
			*BaseName);
		return;
	}
	// FAutomationTestBase claims its name on construction and releases it on destruction, and
	// a duplicate claim is declined with only a warning - so a second test would be
	// unregistered yet
	// still release the first one's name on the way out. Refuse it up front instead.
	if (FAutomationTestFramework::Get().ContainsTest(BaseName.Replace(TEXT(" "), TEXT("_"))))
	{
		UE_LOGF(
			LogPythonScriptPluginTests, Error,
			"Creating %ls failed, an automation test is already registered under that name. "
			"Each runner needs its own base name, and a runner is only replaced once the "
			"previous one has been destroyed.",
			*BaseName);
		return;
	}
	Test = MakeShared<UE::PythonScriptPlugin::FPythonAutomationTest>(
		BaseName, SearchOptions, this, TimeoutInSeconds);
	RunTestDelegate =
		[](const FString& TestName) -> void
		{
			if (GEngine)
			{
				GEngine->Exec(
					GEngine->GetWorld(),
					*FString::Printf(TEXT("Automation RunTests %s"), *TestName));
			}
			else
			{
				UE_LOGF(
					LogPythonScriptPluginTests, Error, "Unable to run test %ls, engine not available",
					*TestName);
			}
		};
	OnExitDelegateHandle = UE::PythonScriptPlugin::FDelegateHandleRaii::Create(
		FCoreDelegates::OnEnginePreExit,
		FCoreDelegates::OnEnginePreExit.AddUObject(this, &UPythonTestRunner::Release));
	if (IAutomationControllerModule* ControllerModule =
			FModuleManager::GetModulePtr<IAutomationControllerModule>("AutomationController"))
	{
		IAutomationControllerManagerRef Controller = ControllerModule->GetAutomationController();
		ControllerStateChangedHandle = UE::PythonScriptPlugin::FDelegateHandleRaii::Create(
			Controller->OnTestsAvailable(),
			Controller->OnTestsAvailable().AddUObject(
				this, &UPythonTestRunner::OnAutomationControllerStateChanged));
	}
}

void UPythonTestRunner::Release()
{
	if (Test.IsValid())
	{
		// Safe by name: Initialize() refuses a taken one, so a runner with a Test owns its
		// name. Explicit because a latent command holding the test would delay the destructor.
		FAutomationTestFramework::Get().UnregisterAutomationTest(Test->GetTestName());
		Test.Reset();
	}
	Bridge = nullptr;
	ExplicitBridgeClass = nullptr;
	RunTestDelegate.Reset();
	OnExitDelegateHandle.Reset();
	ControllerStateChangedHandle.Reset();
}

UPythonTestBridge* UPythonTestRunner::GetBridge()
{
	if (IsValid(Bridge))
	{
		return Bridge;
	}
	// Read the class fresh each time: a script module reload regenerates it and invalidates
	// every instance, so a cached class or instance can be stale.
	TSubclassOf<UPythonTestBridge> BridgeClass =
		IsValid(ExplicitBridgeClass.Get())
			? ExplicitBridgeClass
			: TSubclassOf<UPythonTestBridge>(GDefaultBridgeClass.Get());
	if (!BridgeClass)
	{
		return nullptr;
	}
	Bridge = NewObject<UPythonTestBridge>(this, BridgeClass);
	return Bridge;
}

void UPythonTestRunner::OnAutomationControllerStateChanged(
	EAutomationControllerModuleState::Type NewState)
{
	if (NewState != EAutomationControllerModuleState::Running && Test.IsValid())
	{
		Test->AbandonCurrentRun();
	}
}

UPythonTestRunner* UPythonTestRunner::Create(
	const FString& BaseName,
	const FPythonTestRunnerSearchOptions& SearchOptions,
	float TimeoutInSeconds,
	TSubclassOf<UPythonTestBridge> BridgeClass)
{
	TObjectPtr<UPythonTestRunner> NewInstance = NewObject<UPythonTestRunner>();
	NewInstance->Initialize(BaseName, SearchOptions, TimeoutInSeconds, BridgeClass);
	return NewInstance->Test.IsValid() ? NewInstance.Get() : nullptr;
}
