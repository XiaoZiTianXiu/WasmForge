// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"
#include "Internationalization/LocKeyFuncs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "PythonTestRunner.h"

#include "PythonTestRunnerTestBridge.h"

#if WITH_AUTOMATION_TESTS

class FPythonAutomationTestAccessor
{
public:
	static TValueOrError<FString, FString> StartRunCovering(
		UE::PythonScriptPlugin::FPythonAutomationTest& Test, const FString& TestId)
	{
		return Test.StartRunCovering(TestId);
	}

	static bool PollForTestCompletion(
		UE::PythonScriptPlugin::FPythonAutomationTest& Test, const FString& TestId)
	{
		return Test.PollForTestCompletion(TestId);
	}

	// Simulates the owning runner having been collected.
	static void ClearOwner(UE::PythonScriptPlugin::FPythonAutomationTest& Test)
	{
		Test.Owner = nullptr;
	}

	// Stands in for the automation controller's enabled test names.
	static void SetEnabledTestNames(
		UE::PythonScriptPlugin::FPythonAutomationTest& Test, TArray<FString> EnabledTestNames)
	{
		Test.EnabledTestNamesDelegate =
			[Names = MoveTemp(EnabledTestNames)]()
			{
				return Names;
			};
	}

	// The body of the latent command RunTest() enqueues on a timeout. Called directly because
	// that command cannot be observed: the framework drains its own commands first.
	static void ReportTimedOut(
		UE::PythonScriptPlugin::FPythonAutomationTest& Test, const FString& TestId)
	{
		Test.ReportTimedOut(TestId);
	}

	static const TSet<FString, FLocKeySetFuncs>& GetUnreportedTestIds(
		UE::PythonScriptPlugin::FPythonAutomationTest& Test)
	{
		return Test.UnreportedTestIds;
	}

	// Errors the test under test recorded against itself. They land in that test's own
	// execution info rather than this spec's, so the spec can neither expect them via
	// AddExpectedError nor be failed by them.
	static FString GetRecordedErrors(UE::PythonScriptPlugin::FPythonAutomationTest& Test)
	{
		FAutomationTestExecutionInfo ExecutionInfo;
		Test.GetExecutionInfo(ExecutionInfo);
		TArray<FString> Messages;
		for (const FAutomationExecutionEntry& Entry : ExecutionInfo.GetEntries())
		{
			if (Entry.Event.Type == EAutomationEventType::Error)
			{
				Messages.Add(Entry.Event.Message);
			}
		}
		return FString::Join(Messages, TEXT("\n"));
	}
};

class FPythonTestRunnerAccessor
{
public:
	static TSharedPtr<UE::PythonScriptPlugin::FPythonAutomationTest> GetTest(
		const TStrongObjectPtr<UPythonTestRunner>& Runner)
	{
		return Runner->Test;
	}

	static void SetRunTestDelegate(
		const TStrongObjectPtr<UPythonTestRunner>& Runner,
		TFunction<void(const FString&)>&& RunTestDelegate)
	{
		Runner->RunTestDelegate = MoveTemp(RunTestDelegate);
	}

	static UPythonTestBridge* GetBridge(const TStrongObjectPtr<UPythonTestRunner>& Runner)
	{
		return Runner->GetBridge();
	}

	static void NotifyControllerState(
		const TStrongObjectPtr<UPythonTestRunner>& Runner,
		EAutomationControllerModuleState::Type NewState)
	{
		Runner->OnAutomationControllerStateChanged(NewState);
	}
};

BEGIN_DEFINE_SPEC(
	FPythonTestRunnerTest,
	"System.Plugins.PythonScriptPlugin.PythonTestRunnerTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
private:
	static FPythonTestRunnerSearchOptions GetSearchOptions(const FString& TestNameGlob)
	{
		FPythonTestRunnerSearchOptions Options;
		Options.RootModule = TestRootModule;
		Options.TestModuleGlob = TestModule;
		if (!TestNameGlob.IsEmpty())
		{
			// The test bridge echoes its globs back as the ids it discovered, so leaving
			// them empty is how a spec asks for a search that finds nothing.
			Options.TestNameGlobs.Add(TestNameGlob);
		}
		return Options;
	}

	// The bridge the runner under test built for itself, which is what a spec seeds.
	UPythonTestRunnerTestBridge* GetBridge()
	{
		check(CurrentRunner);
		return CastChecked<UPythonTestRunnerTestBridge>(
			FPythonTestRunnerAccessor::GetBridge(CurrentRunner));
	}

	// Builds a test whose enabled set is exactly the ids given, so a spec controls the batch
	// without touching the automation controller mid-run. The test belongs to a runner, so
	// one is created and kept alive for as long as the spec needs it.
	TSharedPtr<UE::PythonScriptPlugin::FPythonAutomationTest> CreatePythonAutomationTest(
		const FString& TestNameGlob, const TArray<FString>& EnabledTestIds = {},
		float TimeoutInSeconds = DefaultTimeoutInSeconds)
	{
		CreatePythonTestRunner(TestNameGlob, TimeoutInSeconds);
		check(CurrentRunner);
		TSharedPtr<UE::PythonScriptPlugin::FPythonAutomationTest> Test =
			FPythonTestRunnerAccessor::GetTest(CurrentRunner);
		// Handed to the test the way the automation controller reports them, fully qualified,
		// so every spec exercises the prefix matching rather than bypassing it.
		TArray<FString> EnabledTestNames;
		for (const FString& TestId : EnabledTestIds)
		{
			// Built from the registered name, not the raw base name: the controller reports
			// the normalized one, and so does the prefix the runner filters on.
			EnabledTestNames.Add(Test->GetTestName() + TEXT(".") + TestId);
		}
		FPythonAutomationTestAccessor::SetEnabledTestNames(*Test, MoveTemp(EnabledTestNames));
		return Test;
	}

	// Runners created here are tracked so AfterEach can release the base name.
	// Registration is by name and refuses a duplicate, so a runner left alive by an earlier
	// spec would make every later Create() return null.
	TStrongObjectPtr<UPythonTestRunner> CreatePythonTestRunner(
		const FString& TestNameGlob, float TimeoutInSeconds = DefaultTimeoutInSeconds,
		TSubclassOf<UPythonTestBridge> BridgeClass = UPythonTestRunnerTestBridge::StaticClass())
	{
		CurrentRunner = TStrongObjectPtr<UPythonTestRunner>(
			UPythonTestRunner::Create(
				TestBaseName, GetSearchOptions(TestNameGlob), TimeoutInSeconds, BridgeClass));
		return CurrentRunner;
	}

private:
	void ExpectPythonTestRunnerNotCreatedError(int32 Occurrences = 1)
	{
		AddExpectedError(
			TEXT("must be instanced using create"),
			EAutomationExpectedMessageFlags::MatchType::Contains, Occurrences, true);
	}

private:
	TStrongObjectPtr<UPythonTestRunner> CurrentRunner;

private:
	// Long enough that no spec reaches it: a spec that wants the timeout passes its own.
	static constexpr float DefaultTimeoutInSeconds = 5.0f;

	static const TCHAR TestBaseName[];
	static const TCHAR TestRootModule[];
	static const TCHAR TestModule[];
	static const TCHAR SuccessTestId[];
	static const TCHAR FailTestId[];
	static const TCHAR ErrorTestId[];
	END_DEFINE_SPEC(FPythonTestRunnerTest)

// Spaced, because FAutomationTestBase normalizes spaces to underscores when it claims a name -
// so anything comparing against a raw base name has to normalize too.
const TCHAR FPythonTestRunnerTest::TestBaseName[] = TEXT("Python Automation Test");

// Shaped like the Python ids the runner carries in production, but naming nothing real: the
// bridge these specs use is the C++ double, so no Python is imported and these are opaque
// strings to everything that reads them.
const TCHAR FPythonTestRunnerTest::TestRootModule[] = TEXT("example.tests");
const TCHAR FPythonTestRunnerTest::TestModule[] = TEXT("test_example_cases");
const TCHAR FPythonTestRunnerTest::SuccessTestId[] =
	TEXT("example.tests.test_example_cases.TestSuccess.test_succeed");
const TCHAR FPythonTestRunnerTest::FailTestId[] =
	TEXT("example.tests.test_example_cases.TestFailure.test_fail");
// Same class as FailTestId, matching how a real run would group them. The specs' batching
// comes from the enabled list, not the id.
const TCHAR FPythonTestRunnerTest::ErrorTestId[] =
	TEXT("example.tests.test_example_cases.TestFailure.test_error");

void FPythonTestRunnerTest::Define()
{
	using namespace UE::PythonScriptPlugin;

	AfterEach([this]()
	{
		if (CurrentRunner)
		{
			// Dropping the pointer alone would leave the registration until the next GC, and
			// every later spec reuses this base name.
			CurrentRunner->Release();
			CurrentRunner.Reset();
		}
	});

	Describe(TEXT("FPythonAutomationTest"), [this]()
	{
		Describe(TEXT("GetTests"), [this]
		{
			It(TEXT("Returns discovered tests"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId);
				TArray<FString> TestIds;
				TArray<FString> BeautifiedNames;
				AutomationTest->GetTests(BeautifiedNames, TestIds);
				TestEqual(
					TEXT("TestIds"), FString::Join(TestIds, TEXT(", ")), SuccessTestId);
				TestEqual(
					TEXT("TestIds match beautified names"),
					FString::Join(BeautifiedNames, TEXT(", ")),
					FString::Join(TestIds, TEXT(", ")));
			});

			It(TEXT("Reports a discovery failure rather than finding no tests"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId);
				GetBridge()->SetError(TEXT("deliberate discovery failure"));

				// The bridge's error reaches the log rather than reading as "no tests".
				AddExpectedError(
					TEXT("deliberate discovery failure"),
					EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
				TArray<FString> TestIds;
				TArray<FString> BeautifiedNames;
				AutomationTest->GetTests(BeautifiedNames, TestIds);
				TestEqual(TEXT("TestIds count"), TestIds.Num(), 0);
			});

			It(TEXT("Reports finding no tests rather than a discovery failure"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FString());

				// A working bridge that matched nothing is a different problem from a
				// broken one, and says so.
				AddExpectedError(
					TEXT("found none"),
					EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
				TArray<FString> TestIds;
				TArray<FString> BeautifiedNames;
				AutomationTest->GetTests(BeautifiedNames, TestIds);
				TestEqual(TEXT("TestIds count"), TestIds.Num(), 0);
			});
		});

		Describe(TEXT("StaleBridge"), [this]()
		{
			It(TEXT("Builds a replacement when the bridge is invalidated"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId);
				UPythonTestBridge* Original =
					FPythonTestRunnerAccessor::GetBridge(CurrentRunner);
				if (!TestNotNull(TEXT("Original bridge"), Original))
				{
					return;
				}
				// A script module reload regenerates the class and invalidates its instances.
				Original->MarkAsGarbage();

				UPythonTestBridge* Replacement =
					FPythonTestRunnerAccessor::GetBridge(CurrentRunner);
				TestNotNull(TEXT("Replacement bridge"), Replacement);
				TestTrue(TEXT("Is a new instance"), Replacement != Original);

				// And the test can discover through it again.
				TArray<FString> TestIds;
				TArray<FString> BeautifiedNames;
				AutomationTest->GetTests(BeautifiedNames, TestIds);
				TestEqual(
					TEXT("TestIds"), FString::Join(TestIds, TEXT(", ")), SuccessTestId);
			});

			It(TEXT("Reports no bridge once its runner is gone"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId);
				FPythonAutomationTestAccessor::ClearOwner(*AutomationTest);

				AddExpectedError(
					TEXT("no bridge configured"),
					EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
				TArray<FString> TestIds;
				TArray<FString> BeautifiedNames;
				AutomationTest->GetTests(BeautifiedNames, TestIds);
				TestEqual(TEXT("TestIds count"), TestIds.Num(), 0);
			});
		});

		Describe(TEXT("StartRunCovering"), [this]()
		{
			It(TEXT("Runs the requested test's enabled siblings as one batch"), [this]()
			{
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, SiblingIds);

				TValueOrError<FString, FString> MaybeRunId =
					FPythonAutomationTestAccessor::StartRunCovering(
						*AutomationTest, FailTestId);
				if (!TestTrue(TEXT("Has run id"), MaybeRunId.HasValue()))
				{
					return;
				}

				TestEqual(
					TEXT("Batch"),
					FString::Join(GetBridge()->GetLastRunTestIds(), TEXT(", ")),
					FString::Join(SiblingIds, TEXT(", ")));
				// The run's scope travels with it: the real bridge re-discovers under these,
				// so wrong options mean every requested id is dropped and nothing is covered.
				TestEqual(
					TEXT("RootModule"),
					GetBridge()->GetLastRunSearchOptions().RootModule,
					FString(TestRootModule));
				TestEqual(
					TEXT("TestModuleGlob"),
					GetBridge()->GetLastRunSearchOptions().TestModuleGlob,
					FString(TestModule));
			});

			It(TEXT("Excludes enabled ids from another class from the batch"), [this]()
			{
				// SuccessTestId is a different class than FailTestId/ErrorTestId, and must
				// not join their batch just because it is also enabled.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, {FailTestId, ErrorTestId, SuccessTestId});

				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				TestEqual(
					TEXT("Batch"),
					FString::Join(GetBridge()->GetLastRunTestIds(), TEXT(", ")),
					FString::Join(
						TArray<FString>{FailTestId, ErrorTestId}, TEXT(", ")));
			});

			It(TEXT("Ignores enabled names belonging to another test"), [this]()
			{
				// The controller reports every test enabled in the session, not just this
				// one's, so a name under a different prefix must not join this batch.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				const FString RegisteredName = AutomationTest->GetTestName();
				FPythonAutomationTestAccessor::SetEnabledTestNames(
					*AutomationTest,
					{RegisteredName + TEXT(".") + FailTestId,
					 FString(TEXT("SomeOtherTest.")) + ErrorTestId,
					 // Starts with this test's name but continues into another: matching has
					 // to require the separator, or a sibling runner whose name merely extends
					 // this one's would have its tests folded into this batch.
					 RegisteredName + TEXT("Extra.") + ErrorTestId});

				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				TestEqual(
					TEXT("Batch"),
					FString::Join(GetBridge()->GetLastRunTestIds(), TEXT(", ")),
					FString(FailTestId));
			});

			It(TEXT("Includes the requested test even when it is not enabled"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {ErrorTestId});

				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				// Compared exactly, since TArray::Contains folds case.
				TestTrue(
					TEXT("Batch contains the requested test"),
					GetBridge()->GetLastRunTestIds().ContainsByPredicate(
						[](const FString& Id)
						{
							return Id.Equals(FailTestId, ESearchCase::CaseSensitive);
						}));
			});

			It(TEXT("Keeps ids differing only by case as separate tests"), [this]()
			{
				// Varies the method name's case, not the class's, so both ids still batch.
				const FString UpperId = FailTestId;
				const FString LowerId =
					UpperId.Replace(TEXT("test_fail"), TEXT("test_faiL"));
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(UpperId, {UpperId, LowerId});
				GetBridge()->SetTestOutcome(UpperId, false);
				// Only the upper id has finished, so a result for the lower one could only
				// come from the two being conflated. The run stays open so polling the lower
				// id has to keep waiting rather than give up on a finished run.
				GetBridge()->SetTestComplete(LowerId, false);
				GetBridge()->SetRunComplete(false);

				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, UpperId).HasValue()))
				{
					return;
				}

				// Both ids are still owed to the framework: a case-folding set would collapse
				// them into one, so reporting either would look like the whole run reported.
				TestEqual(
					TEXT("Unreported ids"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					2);
				// Still waiting on the lower id rather than reporting the upper one's failure
				// against it, which is what a case-folding outcome lookup would do.
				TestFalse(
					TEXT("Keeps polling the lower id"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, LowerId));
				TestEqual(
					TEXT("No errors recorded"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest),
					FString());
			});

			It(TEXT("Fails when the bridge cannot start a run"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {ErrorTestId});
				GetBridge()->SetError(TEXT("deliberate start failure"));

				TValueOrError<FString, FString> MaybeRunId =
					FPythonAutomationTestAccessor::StartRunCovering(
						*AutomationTest, FailTestId);
				if (!TestTrue(TEXT("Has error"), MaybeRunId.HasError()))
				{
					return;
				}
				TestTrue(
					TEXT("Surfaces the bridge's error"),
					MaybeRunId.GetError().Contains(TEXT("deliberate start failure")));
			});

			It(TEXT("Fails when the run does not cover the requested test"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetOmitFromRun(FailTestId);

				TValueOrError<FString, FString> MaybeRunId =
					FPythonAutomationTestAccessor::StartRunCovering(
						*AutomationTest, FailTestId);
				if (!TestTrue(TEXT("Has error"), MaybeRunId.HasError()))
				{
					return;
				}
				TestTrue(
					TEXT("Names the test the run left out"),
					MaybeRunId.GetError().Contains(TEXT("was not among the")));
				TestEqual(
					TEXT("Releases the run the bridge already started"),
					GetBridge()->GetDiscardedRunIds().Num(), 1);
			});

			It(TEXT("Covers only what the run took, when a sibling was dropped"), [this]()
			{
				// The common real case: a sibling was renamed or reloaded away between the
				// controller listing it as enabled and the bridge starting the run. The
				// requested test still runs; the sibling must not be counted as covered, or
				// the run would never look fully reported.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId, ErrorTestId});
				GetBridge()->SetOmitFromRun(ErrorTestId);

				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}
				TestEqual(
					TEXT("Unreported ids"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					1);

				// Not covered, so running it starts its own run. Un-omitted first, or that run
				// would be refused for the same reason it was dropped.
				GetBridge()->SetOmitFromRun(ErrorTestId, false);
				AutomationTest->RunTest(ErrorTestId);
				TestEqual(TEXT("Runs started"), GetBridge()->GetStartedRunCount(), 2);
			});

			It(TEXT("Abandons a run once the controller stops running tests"), [this]()
			{
				// Nothing else releases a run the framework simply stopped asking about, and
				// the next RunTest() for a covered id would poll the stale one.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				FPythonTestRunnerAccessor::NotifyControllerState(
					CurrentRunner, EAutomationControllerModuleState::Running);
				TestEqual(
					TEXT("Kept while still running"),
					GetBridge()->GetDiscardedRunIds().Num(), 0);

				FPythonTestRunnerAccessor::NotifyControllerState(
					CurrentRunner, EAutomationControllerModuleState::Ready);
				TestEqual(
					TEXT("Released once idle"), GetBridge()->GetDiscardedRunIds().Num(), 1);
				TestEqual(
					TEXT("Nothing left owed"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					0);
			});

			It(TEXT("Replaces a run still in flight"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});

				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				// The abandoned run is released rather than left behind in the bridge.
				TestEqual(
					TEXT("Discarded runs"),
					FString::Join(GetBridge()->GetDiscardedRunIds(), TEXT(", ")),
					TEXT("run-0"));
			});
		});

		Describe(TEXT("RunTest"), [this]()
		{
			It(TEXT("Starts a fresh run after the previous one was abandoned"), [this]()
			{
				// An abandoned run must leave nothing behind that looks in flight, or the
				// next test skips starting a run and then finds none to poll.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);
				AutomationTest->AbandonCurrentRun();

				TestTrue(TEXT("Runs"), AutomationTest->RunTest(FailTestId));
				TestEqual(TEXT("Runs started"), GetBridge()->GetStartedRunCount(), 2);
				TestEqual(
					TEXT("No errors recorded"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest),
					FString());
			});

			It(TEXT("Waits without error while a test is still going"), [this]()
			{
				// Polled directly rather than through RunTest(): RunTest() would hand the
				// framework a latent command that outlives this spec, and the waiting is
				// what is under test here.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				TestFalse(
					TEXT("Keeps polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestEqual(TEXT("Runs started"), GetBridge()->GetStartedRunCount(), 1);
				TestEqual(
					TEXT("No errors yet"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest),
					FString());
				TestEqual(
					TEXT("Run not discarded"), GetBridge()->GetDiscardedRunIds().Num(), 0);
			});

			It(TEXT("Stops owing a timed-out test, and releases its run"), [this]()
			{
				// Otherwise the run stays owed forever: it is never discarded, and the next
				// request for this id joins a run nothing will complete.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				FPythonAutomationTestAccessor::ReportTimedOut(*AutomationTest, FailTestId);

				TestEqual(
					TEXT("Nothing left owed"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					0);
				TestEqual(
					TEXT("Run released"), GetBridge()->GetDiscardedRunIds().Num(), 1);
				TestTrue(
					TEXT("Says it timed out"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("timed out")));
			});

			It(TEXT("Leaves an unfinished test unreported rather than passing it"), [this]()
			{
				// Waiting on the command RunTest() enqueues would deadlock, so this checks
				// the half that matters: an unfinished test must not be reported. That command
				// is left queued on the framework rather than this spec's own object, so it is
				// resolved below instead of waiting out a timeout.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);

				// Only what is unique to going through RunTest(): the waiting itself is
				// covered by the spec above.
				TestTrue(TEXT("Runs"), AutomationTest->RunTest(FailTestId));
				TestTrue(
					TEXT("Still unreported"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Contains(FailTestId));

				GetBridge()->SetTestComplete(FailTestId, true);
				GetBridge()->SetRunComplete(true);
			});

			It(TEXT("Reuses the run in flight for the batch's other tests"), [this]()
			{
				// The point of batching: the second test of a group must not start its own
				// run, or each test would pay for its own class setup.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, SiblingIds);

				AutomationTest->RunTest(FailTestId);
				AutomationTest->RunTest(ErrorTestId);

				TestEqual(TEXT("Runs started"), GetBridge()->GetStartedRunCount(), 1);
			});

			It(TEXT("Reports a failure when no run can be started"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetError(TEXT("deliberate start failure"));

				AddExpectedError(
					TEXT("deliberate start failure"),
					EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
				TestFalse(
					TEXT("Does not start"), AutomationTest->RunTest(FailTestId));
			});
		});

		Describe(TEXT("PollForTestCompletion"), [this]()
		{
			It(TEXT("Reports a fixture failure as the group's, not the test's"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});
				GetBridge()->SetSuiteError(TEXT("tearDownClass deliberately fails"));
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, SuccessTestId);

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));

				// The test itself passed, so the error names the fixture rather than reading
				// as this test failing.
				const FString RecordedErrors =
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest);
				TestTrue(
					TEXT("Blames the fixture"),
					RecordedErrors.Contains(
						TEXT("class or module fixture in this test's group failed")));
				TestTrue(
					TEXT("Includes the fixture's message"),
					RecordedErrors.Contains(TEXT("tearDownClass deliberately fails")));
				TestFalse(
					TEXT("Does not also blame the test"),
					RecordedErrors.Contains(TEXT("Expected 'Test succeeded'")));
			});

			It(TEXT("Waits for the run to finish before reporting the last remaining test"),
				[this]()
			{
				// tearDownClass()/tearDownModule() can still be running after the last test's
				// own outcome is recorded: unittest runs them inside the same TestSuite.run()
				// call, after the last stopTest(). Reporting and discarding as soon as this
				// test's own outcome appears would leave a fixture failure landing moments
				// later with no run left to be recorded against.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});
				GetBridge()->SetRunComplete(false);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, SuccessTestId);

				TestFalse(
					TEXT("Keeps polling while the run has not finished"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				TestEqual(
					TEXT("Not discarded yet"), GetBridge()->GetDiscardedRunIds().Num(), 0);

				// The fixture fails right as the run finishes.
				GetBridge()->SetRunComplete(true);
				GetBridge()->SetSuiteError(TEXT("tearDownClass deliberately fails"));

				TestTrue(
					TEXT("Stops polling once the run finishes"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				TestTrue(
					TEXT("Still catches the fixture failure"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("tearDownClass deliberately fails")));
				TestEqual(
					TEXT("Discarded once finished"),
					GetBridge()->GetDiscardedRunIds().Num(), 1);
			});

			It(TEXT("Times out a test whose own elapsed time exceeds its budget"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, {FailTestId}, /*TimeoutInSeconds=*/5.0f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestElapsedSeconds(FailTestId, 5.01f);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestTrue(
					TEXT("Says it timed out"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("timed out")));
				TestEqual(
					TEXT("Nothing left owed"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					0);
			});

			It(TEXT("Times out every other pending test once one overruns its budget"), [this]()
			{
				// A run's tests execute strictly in sequence on one thread: once one is
				// confirmed stuck, its still-owed classmates are permanently blocked behind
				// it and must not each separately wait out their own backstop.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, SiblingIds, /*TimeoutInSeconds=*/5.0f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestComplete(ErrorTestId, false);
				GetBridge()->SetTestElapsedSeconds(FailTestId, 5.01f);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				TestTrue(
					TEXT("First test stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));

				// ErrorTestId never started (no elapsed time configured for it), yet must not
				// wait out its own backstop now that its classmate is known stuck.
				TestTrue(
					TEXT("Sibling stops polling too"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, ErrorTestId));
				TestEqual(
					TEXT("Nothing left owed"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					0);
			});

			It(TEXT("Keeps waiting on a test that is still within its own budget"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, {FailTestId}, /*TimeoutInSeconds=*/5.0f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestElapsedSeconds(FailTestId, 4.99f);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				TestFalse(
					TEXT("Keeps polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestEqual(
					TEXT("No errors yet"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest),
					FString());
			});

			It(TEXT("Keeps waiting on a test that has not started, immediately after ")
				TEXT("the run starts"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, {FailTestId}, /*TimeoutInSeconds=*/5.0f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				// Deliberately not configured with an elapsed time: not started yet.

				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}
				TestFalse(
					TEXT("Does not time out"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestEqual(
					TEXT("No errors"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest),
					FString());
			});

			It(TEXT("Times out when the run shows no progress for a full budget"), [this]()
			{
				// Nothing has started or finished for anyone in the run: presumed dead, e.g.
				// a hung class or module fixture, rather than merely slow.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, SiblingIds, /*TimeoutInSeconds=*/0.05f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestComplete(ErrorTestId, false);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				FPlatformProcess::Sleep(0.1f);

				TestTrue(
					TEXT("Times out once stale"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));

				// Propagated to ErrorTestId too, once the framework gets around to asking.
				TestTrue(
					TEXT("Sibling stops polling too"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, ErrorTestId));
				TestEqual(
					TEXT("Nothing left owed"),
					FPythonAutomationTestAccessor::GetUnreportedTestIds(
						*AutomationTest).Num(),
					0);
			});

			It(TEXT("Keeps waiting while a classmate keeps the run's progress fresh"), [this]()
			{
				// FailTestId itself has not started, but ErrorTestId finishing proves the run
				// is still alive, so FailTestId must not be blamed for that.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, SiblingIds, /*TimeoutInSeconds=*/0.05f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestComplete(ErrorTestId, false);
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				GetBridge()->SetTestComplete(ErrorTestId, true);
				FPlatformProcess::Sleep(0.1f);

				TestFalse(
					TEXT("Still waiting, not timed out"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
			});

			It(TEXT("Keeps waiting on a test that has not started while a classmate runs ")
				TEXT("within its own budget"), [this]()
			{
				// A running classmate is proof of life, even though ErrorTestId itself has
				// not started.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(
						FailTestId, SiblingIds, /*TimeoutInSeconds=*/0.05f);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(FailTestId, false);
				GetBridge()->SetTestElapsedSeconds(FailTestId, 0.01f);
				GetBridge()->SetTestComplete(ErrorTestId, false);
				// ErrorTestId deliberately has no elapsed time configured: not started yet.
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, FailTestId).HasValue()))
				{
					return;
				}

				FPlatformProcess::Sleep(0.1f);

				TestFalse(
					TEXT("Does not time out"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, ErrorTestId));
			});

			It(TEXT("Substitutes its own text when a failing test reports none"), [this]()
			{
				// What an unexpected success looks like: unittest records the test as failed
				// with nothing to say about it, so the reason has to come from here.
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetTestOutcome(FailTestId, false);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestTrue(
					TEXT("Reports the test as failed"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("Expected 'Test succeeded'")));
			});

			It(TEXT("Reports a failing test and its group's fixture separately"), [this]()
			{
				// Both belong on the report: the test failed on its own terms and its group
				// was invalidated, and one does not explain the other.
				const FString FailureMessage = TEXT("deliberate failure");
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, {FailTestId});
				GetBridge()->SetTestOutcome(FailTestId, false, FailureMessage);
				GetBridge()->SetSuiteError(TEXT("tearDownClass deliberately fails"));
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));

				const FString RecordedErrors =
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest);
				TestTrue(
					TEXT("Reports the test's own message"),
					RecordedErrors.Contains(FailureMessage));
				TestTrue(
					TEXT("Also blames the fixture"),
					RecordedErrors.Contains(
						TEXT("class or module fixture in this test's group failed")));
			});

			It(TEXT("Stops rather than polling when no run is in flight"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});

				// Nothing started, so failing fast beats polling to the timeout.
				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				TestTrue(
					TEXT("Says why"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("no run in flight")));
			});

			It(TEXT("Stops rather than polling when the runner has gone away"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});
				if (!TestTrue(
						TEXT("Started"),
						FPythonAutomationTestAccessor::StartRunCovering(
							*AutomationTest, SuccessTestId).HasValue()))
				{
					return;
				}

				// A run is in flight, so only the missing bridge can stop the poll - and the
				// message has to say so rather than blame the run.
				FPythonAutomationTestAccessor::ClearOwner(*AutomationTest);
				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				const FString RecordedErrors =
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest);
				TestTrue(
					TEXT("Blames the bridge"),
					RecordedErrors.Contains(TEXT("no bridge configured")));
				TestFalse(
					TEXT("Does not blame the run"),
					RecordedErrors.Contains(TEXT("no run in flight")));
			});

			It(TEXT("Releases the run when its status cannot be read"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, SuccessTestId);
				GetBridge()->SetError(TEXT("deliberate status failure"));

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				TestTrue(
					TEXT("Surfaces the bridge's error"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("deliberate status failure")));
				TestEqual(
					TEXT("Run released"), GetBridge()->GetDiscardedRunIds().Num(), 1);
			});

			It(TEXT("Reports a finished test before the rest of its run finishes"), [this]()
			{
				// A finished test reports now rather than waiting for the slowest in its
				// group.
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, SiblingIds);
				GetBridge()->SetRunComplete(false);
				GetBridge()->SetTestComplete(ErrorTestId, false);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				TestTrue(
					TEXT("Finished test stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, FailTestId));
				TestFalse(
					TEXT("Unfinished sibling keeps polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, ErrorTestId));
			});

			It(TEXT("Reports a test its finished run never accounted for"), [this]()
			{
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(SuccessTestId, {SuccessTestId});
				// Run finished, but this test never reported an outcome.
				GetBridge()->SetTestComplete(SuccessTestId, false);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, SuccessTestId);

				TestTrue(
					TEXT("Stops polling"),
					FPythonAutomationTestAccessor::PollForTestCompletion(
						*AutomationTest, SuccessTestId));
				TestTrue(
					TEXT("Says the run never accounted for it"),
					FPythonAutomationTestAccessor::GetRecordedErrors(*AutomationTest)
						.Contains(TEXT("finished without reporting a result")));
			});

			It(TEXT("Discards the run once every test it covers is reported"), [this]()
			{
				const TArray<FString> SiblingIds = {FailTestId, ErrorTestId};
				TSharedPtr<FPythonAutomationTest> AutomationTest =
					CreatePythonAutomationTest(FailTestId, SiblingIds);
				(void)FPythonAutomationTestAccessor::StartRunCovering(
					*AutomationTest, FailTestId);

				FPythonAutomationTestAccessor::PollForTestCompletion(
					*AutomationTest, FailTestId);
				TestEqual(
					TEXT("Not discarded while a sibling is unreported"),
					GetBridge()->GetDiscardedRunIds().Num(), 0);

				FPythonAutomationTestAccessor::PollForTestCompletion(
					*AutomationTest, ErrorTestId);
				TestEqual(
					TEXT("Discarded once both are reported"),
					GetBridge()->GetDiscardedRunIds().Num(), 1);
			});
		});
	});

	Describe(TEXT("UPythonTestRunner"), [this]()
	{
		It(TEXT("Refuses a base name another runner still holds"), [this]()
		{
			// FAutomationTestBase declines a duplicate name but releases it unconditionally in
			// its destructor, so a second runner sharing a name would be invisible to the
			// framework and still evict the first one's tests on the way out.
			TStrongObjectPtr<UPythonTestRunner> First =
				CreatePythonTestRunner(SuccessTestId);
			if (!TestNotNull(TEXT("First"), First.Get()))
			{
				return;
			}

			AddExpectedError(
				TEXT("already registered under that name"),
				EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
			// Not through CreatePythonTestRunner(), which would drop the tracked first runner.
			TStrongObjectPtr<UPythonTestRunner> Second(
				UPythonTestRunner::Create(
					TestBaseName, GetSearchOptions(SuccessTestId), DefaultTimeoutInSeconds,
					UPythonTestRunnerTestBridge::StaticClass()));
			TestNull(TEXT("Second"), Second.Get());
		});

		It(TEXT("Is inert once released"), [this]()
		{
			// Dropping the test matters as much as freeing the name: a test left behind would
			// unregister that name again when it is finally collected, evicting whichever
			// runner holds it by then.
			TStrongObjectPtr<UPythonTestRunner> Runner =
				CreatePythonTestRunner(SuccessTestId);
			if (!TestNotNull(TEXT("Runner"), Runner.Get()))
			{
				return;
			}
			Runner->Release();

			ExpectPythonTestRunnerNotCreatedError(2);
			TestEqual(TEXT("Discovers nothing"), Runner->GetTests().Num(), 0);
			Runner->RunTest(SuccessTestId);
		});

		It(TEXT("Frees its base name for a replacement once released"), [this]()
		{
			TStrongObjectPtr<UPythonTestRunner> First =
				CreatePythonTestRunner(SuccessTestId);
			if (!TestNotNull(TEXT("First"), First.Get()))
			{
				return;
			}
			First->Release();

			// Claimable straight away, rather than only once the released runner is collected,
			// which is what a re-registering plugin needs.
			TStrongObjectPtr<UPythonTestRunner> Second(
				UPythonTestRunner::Create(
					TestBaseName, GetSearchOptions(SuccessTestId), DefaultTimeoutInSeconds,
					UPythonTestRunnerTestBridge::StaticClass()));
			if (TestNotNull(TEXT("Second"), Second.Get()))
			{
				Second->Release();
			}
		});

		Describe(TEXT("DefaultBridgeClass"), [this]()
		{
			It(TEXT("Is used when Create() is given no class"), [this]()
			{
				TSubclassOf<UPythonTestBridge> Previous =
					UPythonTestRunner::GetDefaultBridgeClass();
				UPythonTestRunner::SetDefaultBridgeClass(
					UPythonTestRunnerTestBridge::StaticClass());
				ON_SCOPE_EXIT
				{
					UPythonTestRunner::SetDefaultBridgeClass(Previous);
				};

				TStrongObjectPtr<UPythonTestRunner> Runner = CreatePythonTestRunner(
					SuccessTestId, DefaultTimeoutInSeconds, nullptr);
				if (!TestNotNull(TEXT("Runner"), Runner.Get()))
				{
					return;
				}
				TestEqual(
					TEXT("TestIds"),
					FString::Join(Runner->GetTests(), TEXT(", ")),
					SuccessTestId);
			});

			It(TEXT("Is overridden by a class passed to Create()"), [this]()
			{
				// The base class stands in for "some other registered default": it is
				// concrete, so the runner can build one, and telling it apart from the test
				// bridge is the whole assertion. Without this the precedence only holds by
				// accident of whatever the editor's Python registered at startup.
				TSubclassOf<UPythonTestBridge> Previous =
					UPythonTestRunner::GetDefaultBridgeClass();
				UPythonTestRunner::SetDefaultBridgeClass(UPythonTestBridge::StaticClass());
				ON_SCOPE_EXIT
				{
					UPythonTestRunner::SetDefaultBridgeClass(Previous);
				};

				TStrongObjectPtr<UPythonTestRunner> Runner =
					CreatePythonTestRunner(SuccessTestId);
				if (!TestNotNull(TEXT("Runner"), Runner.Get()))
				{
					return;
				}
				UPythonTestBridge* Bridge = FPythonTestRunnerAccessor::GetBridge(Runner);
				if (!TestNotNull(TEXT("Bridge"), Bridge))
				{
					return;
				}
				TestTrue(
					TEXT("Uses the class Create() was given"),
					Bridge->IsA<UPythonTestRunnerTestBridge>());
			});

			It(TEXT("Fails Create() when no class is passed and none is registered"), [this]()
			{
				TSubclassOf<UPythonTestBridge> Previous =
					UPythonTestRunner::GetDefaultBridgeClass();
				UPythonTestRunner::SetDefaultBridgeClass(nullptr);
				ON_SCOPE_EXIT
				{
					UPythonTestRunner::SetDefaultBridgeClass(Previous);
				};

				AddExpectedError(
					TEXT("no bridge class was passed and no default is registered"),
					EAutomationExpectedMessageFlags::MatchType::Contains, 1, true);
				TStrongObjectPtr<UPythonTestRunner> Runner = CreatePythonTestRunner(
					SuccessTestId, DefaultTimeoutInSeconds, nullptr);
				TestNull(TEXT("Runner"), Runner.Get());
			});
		});

		Describe(TEXT("TestExecution"), [this]()
		{
			It(TEXT("Fails on an instance that was not created through Create()"), [this]()
			{
				// Both entry points guard on the same check, so they are covered together.
				TStrongObjectPtr<UPythonTestRunner> Runner(NewObject<UPythonTestRunner>());
				ExpectPythonTestRunnerNotCreatedError(2);
				(void)Runner->GetTests();
				Runner->RunTest(SuccessTestId);
			});

			Describe(TEXT("RunTest"), [this]()
			{
				It(TEXT("Can run a test"), [this]()
				{
					TStrongObjectPtr<UPythonTestRunner> Runner =
						CreatePythonTestRunner(SuccessTestId);
					if (!TestNotNull(TEXT("Runner"), Runner.Get()))
					{
						return;
					}
					FString TestNameToRun;
					FPythonTestRunnerAccessor::SetRunTestDelegate(
					Runner,
						[&TestNameToRun](const FString& ReceivedTestNameToRun)
						{
							TestNameToRun = ReceivedTestNameToRun;
						});
					Runner->RunTest(SuccessTestId);
					// The registered name, not the base name it was created from: this string
					// goes to "Automation RunTests", which only matches what is registered.
					TestEqual(
						TEXT("Test Name"),
						TestNameToRun,
						FString::Printf(
							TEXT("%s.%s"),
							*FPythonTestRunnerAccessor::GetTest(Runner)->GetTestName(),
							SuccessTestId));
				});
			});
		});
	});
}

#endif  // WITH_AUTOMATION_TESTS
