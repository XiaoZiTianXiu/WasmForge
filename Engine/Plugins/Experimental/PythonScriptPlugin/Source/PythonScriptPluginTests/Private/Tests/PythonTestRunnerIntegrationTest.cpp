// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "Templates/SubclassOf.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "PythonTestRunner.h"

#if WITH_AUTOMATION_TESTS

// Drives the real Python bridge, unlike PythonTestRunnerTest which substitutes a C++ one.
//
// The seam between them is invisible to every other test: the bridge overrides UPythonTestBridge
// from Python by name, so renaming a UFUNCTION or a struct property silently stops the override
// taking effect. Discovery then fails inside GetTests(), which only logs - it belongs to no test,
// so nothing goes red and the whole Python suite just stops appearing.
BEGIN_DEFINE_SPEC(
	FPythonTestRunnerIntegrationTest,
	"System.Plugins.PythonScriptPlugin.PythonTestRunnerIntegrationTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
private:
	// The bridge Python registered. Null means Python is absent, or its bridge failed to
	// import - the regression above, so that case errors rather than skips.
	UPythonTestBridge* CreatePythonBridge()
	{
		TSubclassOf<UPythonTestBridge> BridgeClass = UPythonTestRunner::GetDefaultBridgeClass();
		if (!BridgeClass)
		{
			if (FModuleManager::Get().IsModuleLoaded(TEXT("PythonScriptPlugin")))
			{
				AddError(
					TEXT("Python is loaded but registered no bridge class, so "
						"unittest_runner_bridge.py did not import. Check the log for its "
						"traceback: a renamed UFUNCTION or struct property does this."));
			}
			else
			{
				AddInfo(TEXT("Skipped: Python is not loaded in this build."));
			}
			return nullptr;
		}
		Bridge = TStrongObjectPtr<UPythonTestBridge>(
			NewObject<UPythonTestBridge>(GetTransientPackage(), BridgeClass));
		return Bridge.Get();
	}

	// Scoped to the module holding these cases. It is named to fall outside the default
	// discovery glob, so its deliberate failures never reach the editor's test tree.
	static FPythonTestRunnerSearchOptions GetSearchOptions()
	{
		FPythonTestRunnerSearchOptions Options;
		Options.RootModule = PythonTestsRootModule;
		Options.TestModuleGlob = TEXT("_unittest_runner_test_cases");
		return Options;
	}

	// As above, narrowed to one class. Every real registration passes a glob, so this is the
	// only test that carries TestNameGlobs across the boundary.
	static FPythonTestRunnerSearchOptions GetSearchOptionsForPassingClass()
	{
		FPythonTestRunnerSearchOptions Options = GetSearchOptions();
		Options.TestNameGlobs.Add(TEXT("*TestSuccess*"));
		return Options;
	}

	TStrongObjectPtr<UPythonTestBridge> Bridge;

	static const TCHAR PythonTestsRootModule[];
	static const TCHAR PassingTestId[];
	static const TCHAR FailingTestId[];
END_DEFINE_SPEC(FPythonTestRunnerIntegrationTest)

const TCHAR FPythonTestRunnerIntegrationTest::PythonTestsRootModule[] =
	TEXT("_unittest_runner");
const TCHAR FPythonTestRunnerIntegrationTest::PassingTestId[] =
	TEXT("_unittest_runner._unittest_runner_test_cases.TestSuccess.test_succeed");
const TCHAR FPythonTestRunnerIntegrationTest::FailingTestId[] =
	TEXT("_unittest_runner._unittest_runner_test_cases.TestFailure.test_fail");

void FPythonTestRunnerIntegrationTest::Define()
{
	AfterEach([this]()
	{
		Bridge.Reset();
	});

	It(TEXT("Discovers Python tests through the bridge Python registered"), [this]()
	{
		UPythonTestBridge* BridgeObject = CreatePythonBridge();
		if (!BridgeObject)
		{
			return;
		}

		FPythonTestDiscovery Discovery = BridgeObject->DiscoverTests(GetSearchOptions());
		if (!TestTrue(TEXT("Discovery succeeded"), Discovery.bSucceeded))
		{
			AddError(Discovery.Error);
			return;
		}
		TestTrue(
			TEXT("Found the passing test"), Discovery.TestIds.Contains(PassingTestId));
		TestTrue(
			TEXT("Found the failing test"), Discovery.TestIds.Contains(FailingTestId));

		// root_module keeps one plugin out of another's tests; the glob narrows further, for
		// two runners registered against the same tests package.
		FPythonTestDiscovery Narrowed =
			BridgeObject->DiscoverTests(GetSearchOptionsForPassingClass());
		if (TestTrue(TEXT("Narrowed discovery succeeded"), Narrowed.bSucceeded))
		{
			TestTrue(
				TEXT("Kept the matching test"), Narrowed.TestIds.Contains(PassingTestId));
			TestFalse(
				TEXT("Dropped the others"), Narrowed.TestIds.Contains(FailingTestId));
		}
	});

	LatentIt(
		TEXT("Runs Python tests to completion, reporting each test's own outcome"),
		[this](const FDoneDelegate& Done)
		{
			UPythonTestBridge* BridgeObject = CreatePythonBridge();
			if (!BridgeObject)
			{
				Done.Execute();
				return;
			}

			const TArray<FString> RequestedIds = {PassingTestId, FailingTestId};
			FPythonTestRunHandle Handle =
				BridgeObject->StartRun(GetSearchOptions(), RequestedIds);
			if (!TestTrue(TEXT("Run started"), Handle.bSucceeded))
			{
				AddError(Handle.Error);
				Done.Execute();
				return;
			}
			TestEqual(TEXT("Run covers both tests"), Handle.TestIds.Num(), 2);

			// The run's test bodies are marshalled onto the editor thread's loop, so it only
			// advances as the editor ticks.
			AddCommand(
				new FUntilCommand(
					[this, BridgeObject, RunId = Handle.RunId, Done]() -> bool
					{
						FPythonTestRunStatus Status = BridgeObject->GetRunStatus(RunId);
						if (!Status.bSucceeded)
						{
							AddError(
								FString::Printf(
									TEXT("Reading the run's status failed: %s"), *Status.Error));
							Done.Execute();
							return true;
						}
						if (!Status.bIsComplete)
						{
							return false;
						}

						const FPythonTestOutcome* Passing = Status.Outcomes.FindByPredicate(
							[](const FPythonTestOutcome& Outcome)
							{
								return Outcome.TestId == PassingTestId;
							});
						const FPythonTestOutcome* Failing = Status.Outcomes.FindByPredicate(
							[](const FPythonTestOutcome& Outcome)
							{
								return Outcome.TestId == FailingTestId;
							});

						if (TestNotNull(TEXT("Passing test reported"), Passing))
						{
							TestTrue(TEXT("Passing test passed"), Passing->bIsSuccessful);
						}
						if (TestNotNull(TEXT("Failing test reported"), Failing))
						{
							TestFalse(TEXT("Failing test failed"), Failing->bIsSuccessful);
							// Its own assertion text, which is what the automation framework
							// surfaces as the reason the test failed.
							TestTrue(
								TEXT("Failing test explains itself"),
								Failing->Message.Contains(TEXT("assertTrue")));
						}
						// No fixture failed, so nothing is blamed on the run as a whole.
						TestEqual(TEXT("SuiteError"), Status.SuiteError, FString());

						// Releasing the run makes its id unknown, which is the only observable
						// proof that DiscardRun's override took effect at all.
						BridgeObject->DiscardRun(RunId);
						TestFalse(
							TEXT("Released run is no longer known"),
							BridgeObject->GetRunStatus(RunId).bSucceeded);
						Done.Execute();
						return true;
					},
					[this, Done]() -> bool
					{
						AddError(TEXT("The Python run never reported itself complete."));
						Done.Execute();
						return true;
					},
					30.0f));
		});
}

#endif // WITH_AUTOMATION_TESTS
