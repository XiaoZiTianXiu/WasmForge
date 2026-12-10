// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutomationTestToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AutomationControllerSettings.h"
#include "AutomationGroupFilter.h"
#include "AutomationState.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "IAutomationControllerManager.h"
#include "IAutomationControllerModule.h"
#include "IAutomationReport.h"
#include "ISessionInfo.h"
#include "ISessionManager.h"
#include "ISessionServicesModule.h"
#include "Misc/App.h"
#include "Misc/FilterCollection.h"
#include "Subsystems/SubsystemCollection.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "AsyncFunctionResult/AsyncFunctionResultBool.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AutomationTestToolset)

static bool bEnableAutomationTestToolset = true;

static FDelegateHandle ObjectsReinstancedHandle;

// Takes the pending result out of its member and keeps it alive while it completes, since
// completing it can run a callback that sets a new pending result.
template <typename ResultType>
static TStrongObjectPtr<ResultType> TakePending(TObjectPtr<ResultType>& Pending)
{
	TStrongObjectPtr<ResultType> Taken(Pending.Get());
	Pending = nullptr;
	return Taken;
}

static void OnEnableAutomationTestToolsetChanged(IConsoleVariable* Variable)
{
	if (GEditor == nullptr)
	{
		return;
	}

	if (UAutomationTestToolset* Toolset = GEditor->GetEditorSubsystem<UAutomationTestToolset>())
	{
		Toolset->SetToolsetEnabled(Variable->GetBool());
	}
}

static FAutoConsoleVariableRef CVarEnableAutomationTestToolset(
	TEXT("AutomationTestToolset.Enable"),
	bEnableAutomationTestToolset,
	TEXT("Enable or disable AutomationTestToolset registration. When disabled, its tools will not appear in the MCP tool list."),
	FConsoleVariableDelegate::CreateStatic(&OnEnableAutomationTestToolsetChanged),
	ECVF_Default);

void UAutomationTestToolset::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bIsDeinitializing = false;

	BindToAutomationController();

	if (!ObjectsReinstancedHandle.IsValid())
	{
		ObjectsReinstancedHandle = FCoreUObjectDelegates::OnObjectsReinstanced.AddStatic(
			&UAutomationTestToolset::HandleObjectsReinstanced);
	}

	SetToolsetEnabled(bEnableAutomationTestToolset);
}

void UAutomationTestToolset::Deinitialize()
{
	bIsDeinitializing = true;
	FCoreUObjectDelegates::OnObjectsReinstanced.Remove(ObjectsReinstancedHandle);
	ObjectsReinstancedHandle.Reset();
	UnbindFromAutomationController();

	TStrongObjectPtr<UAsyncFunctionResultBool> DiscoveryResult = TakePending(PendingDiscoveryResult);
	TStrongObjectPtr<UToolCallAsyncResultAutomationTestRun> RunResult = TakePending(PendingRunResult);
	if (DiscoveryResult.IsValid() && !DiscoveryResult->bIsComplete)
	{
		DiscoveryResult->SetError(TEXT("Subsystem shutting down"));
	}
	if (RunResult.IsValid() && !RunResult->bIsComplete)
	{
		RunResult->SetError(TEXT("Subsystem shutting down"));
	}

	SetToolsetEnabled(false);
	Super::Deinitialize();
}

void UAutomationTestToolset::SetToolsetEnabled(bool bEnabled)
{
	// RegisterToolsetClass returns void and can bail without registering, so assuming success
	// here would latch the flag on and stop the guard below ever retrying.
	if (bEnabled && !bToolsetRegistered)
	{
		UToolsetRegistry::RegisterToolsetClass(UAutomationTestToolset::StaticClass());
		bToolsetRegistered = UToolsetRegistry::IsToolsetClassRegistered(
			UAutomationTestToolset::StaticClass());
	}
	else if (!bEnabled && bToolsetRegistered)
	{
		UToolsetRegistry::UnregisterToolsetClass(UAutomationTestToolset::StaticClass());
		bToolsetRegistered = UToolsetRegistry::IsToolsetClassRegistered(
			UAutomationTestToolset::StaticClass());
	}
}

void UAutomationTestToolset::BindToAutomationController()
{
	IAutomationControllerModule& ControllerModule = FModuleManager::LoadModuleChecked<IAutomationControllerModule>("AutomationController");
	AutomationController = ControllerModule.GetAutomationController();

	TestsAvailableHandle = AutomationController->OnTestsAvailable().AddUObject(this, &UAutomationTestToolset::HandleTestsAvailable);
	TestsRefreshedHandle = AutomationController->OnTestsRefreshed().AddUObject(this, &UAutomationTestToolset::HandleTestsRefreshed);

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAutomationTestToolset::OnTick));
}

void UAutomationTestToolset::UnbindFromAutomationController()
{
	FTSTicker::RemoveTicker(TickerHandle);

	if (AutomationController.IsValid())
	{
		AutomationController->OnTestsAvailable().Remove(TestsAvailableHandle);
		AutomationController->OnTestsRefreshed().Remove(TestsRefreshedHandle);
	}
}

void UAutomationTestToolset::HandleObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstanceMap)
{
	for (const TPair<UObject*, UObject*>& OldAndNew : OldToNewInstanceMap)
	{
		// Only the replacement is touched. The old object was built by the code from before the
		// reload, so its native members need not be where this code expects them; whatever has to
		// carry over is a UPROPERTY and has already been copied. Its own bindings are to a garbage
		// object now and stop firing on their own.
		UAutomationTestToolset* Replacement = Cast<UAutomationTestToolset>(OldAndNew.Value);
		if (!Replacement || Replacement->HasAnyFlags(RF_ClassDefaultObject))
		{
			continue;
		}

		Replacement->BindToAutomationController();
		if (Replacement->bDiscoveryRequested)
		{
			// The session manager is not a UPROPERTY, so a discovery in flight starts over.
			Replacement->RequestWorkerDiscovery();
		}
	}
}

UObject* UAutomationTestToolset::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UAutomationTestToolset>() : nullptr;
}

// Developer iteration recipe (Python, run via run_python_file or similar):
//
//   import importlib, my_pkg.tests.test_foo
//   importlib.reload(my_pkg.tests.test_foo)
//   unreal.ToolsetRegistry.execute_tool(
//       "AutomationTestToolset.AutomationTestToolset", "DiscoverTests",
//       '{"bForceRediscover": true}')
//
// The tools declare no BlueprintCallable specifier, so PyGenUtil does not expose them as
// methods on the class or on the subsystem instance; execute_tool dispatches through the
// registry, which is the same path an agent takes.
//
// The existing PythonTestRunner stays put - its FPythonAutomationTest::GetTests
// re-calls unittest_runner.discover_tests, which walks the reloaded module dict
// and yields any added or removed test methods.
UAsyncFunctionResultBool* UAutomationTestToolset::DiscoverTests(bool bForceRediscover)
{
	using namespace UE::AsyncFunctionResult;

	if (bIsDeinitializing)
	{
		return MakeErrorResult<UAsyncFunctionResultBool>(TEXT("Subsystem shutting down"));
	}

	if (!bForceRediscover && AutomationController.IsValid() && AutomationController->GetFilteredReports().Num() > 0)
	{
		UAsyncFunctionResultBool* Result = NewObject<UAsyncFunctionResultBool>();
		Result->SetValue(true);
		return Result;
	}

	// Force-rediscover path: re-trigger the worker handshake so the controller re-polls
	// FAutomationTestFramework. Each registered test's GetTests() runs again, picking up
	// any Python modules that were reloaded mid-session.
	UAsyncFunctionResultBool* Result = NewObject<UAsyncFunctionResultBool>();
	SetPendingDiscoveryResult(Result);
	RequestWorkerDiscovery();
	return Result;
}

FAutomationTestListResult UAutomationTestToolset::ListTests(const FString& NameFilter, const FString& TagFilter, int32 Limit)
{
	FAutomationTestListResult ListResult;

	if (!AutomationController.IsValid())
	{
		return ListResult;
	}

	TArray<TSharedPtr<IAutomationReport>>& TopLevelReports = AutomationController->GetFilteredReports();

	TArray<TSharedPtr<IAutomationReport>> LeafReports;
	CollectLeafReports(TopLevelReports, LeafReports);

	for (const TSharedPtr<IAutomationReport>& Report : LeafReports)
	{
		if (!Report.IsValid())
		{
			continue;
		}

		const FString& FullPath = Report->GetFullTestPath();

		if (!NameFilter.IsEmpty() && !FullPath.Contains(NameFilter))
		{
			continue;
		}
		if (!TagFilter.IsEmpty() && !Report->GetTags().Contains(TagFilter))
		{
			continue;
		}

		ListResult.Total++;

		if (Limit > 0 && ListResult.Tests.Num() >= Limit)
		{
			continue;
		}

		ListResult.Tests.Add(FullPath);
	}

	ListResult.Returned = ListResult.Tests.Num();
	return ListResult;
}

UToolCallAsyncResultAutomationTestRun* UAutomationTestToolset::RunTests(const TArray<FString>& TestNames)
{
	using namespace UE::AsyncFunctionResult;

	if (bIsDeinitializing)
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Subsystem shutting down"));
	}

	if (!AutomationController.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Automation controller is not available"));
	}

	if (TestNames.IsEmpty())
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("No test names provided"));
	}

	AutomationController->StopTests();
	AutomationController->SetEnabledTests(TestNames);

	UToolCallAsyncResultAutomationTestRun* Result = NewObject<UToolCallAsyncResultAutomationTestRun>();
	SetPendingRunResult(Result, TestNames);

	AutomationController->RunTests(true);

	// Enable completion polling only after RunTests has set the controller to Running.
	EnableRunResultPolling();

	return Result;
}

UToolCallAsyncResultAutomationTestRun* UAutomationTestToolset::RunTestsByFilter(const FString& FilterExpression)
{
	using namespace UE::AsyncFunctionResult;

	if (bIsDeinitializing)
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Subsystem shutting down"));
	}

	if (!AutomationController.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Automation controller is not available"));
	}

	if (FilterExpression.IsEmpty())
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Filter expression is empty"));
	}

	// Parse the filter expression. Syntax mirrors AutomationCommandline.cpp's
	// GenerateTestNamesFromCommandLine so the LLM and the -ExecCmds=Automation
	// RunTests path accept the same input.
	TArray<FString> ArgumentNames;
	FilterExpression.ParseIntoArray(ArgumentNames, TEXT("+"), true);

	UAutomationControllerSettings* Settings =
		UAutomationControllerSettings::StaticClass()->GetDefaultObject<UAutomationControllerSettings>();

	TArray<FAutomatedTestFilter> FiltersList;
	for (FString ArgumentName : ArgumentNames)
	{
		ArgumentName.TrimStartAndEndInline();
		if (ArgumentName.IsEmpty())
		{
			continue;
		}

		const FString FilterPrefix = TEXT("StartsWith:");
		const FString GroupPrefix = TEXT("Group:");

		if (ArgumentName.StartsWith(FilterPrefix))
		{
			FString FilterName = ArgumentName.RightChop(FilterPrefix.Len()).TrimStart();
			if (!FilterName.EndsWith(TEXT(".")))
			{
				FilterName += TEXT(".");
			}
			FiltersList.Add(FAutomatedTestFilter(FilterName, true, false));
		}
		else if (ArgumentName.StartsWith(GroupPrefix))
		{
			FString GroupName = ArgumentName.RightChop(GroupPrefix.Len()).TrimStart();
			bool bFoundGroup = false;
			for (const FAutomatedTestGroup& GroupEntry : Settings->Groups)
			{
				if (GroupEntry.Name == GroupName)
				{
					bFoundGroup = true;
					FiltersList.Append(GroupEntry.Filters);
					break;
				}
			}
			if (!bFoundGroup)
			{
				return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(FString::Printf(TEXT("No matching automation test group named '%s'"), *GroupName));
			}
		}
		else
		{
			bool bMatchFromStart = false;
			bool bMatchFromEnd = false;
			if (ArgumentName.StartsWith(TEXT("^")))
			{
				bMatchFromStart = true;
				ArgumentName.RightChopInline(1);
			}
			if (ArgumentName.EndsWith(TEXT("$")))
			{
				bMatchFromEnd = true;
				ArgumentName.LeftChopInline(1);
			}
			FiltersList.Add(FAutomatedTestFilter(ArgumentName, bMatchFromStart, bMatchFromEnd));
		}
	}

	if (FiltersList.IsEmpty())
	{
		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(TEXT("Filter expression yielded no filters"));
	}

	AutomationController->StopTests();

	// Two-pass filter so the runner actually picks the right set:
	//   1. Widen the filter to the full tree and disable everything. The
	//      post-discovery state has bEnabled=true on every leaf, and the
	//      runner's selector (FAutomationReport::GetEnabledTestReports) walks
	//      the full ChildReports tree -- not FilteredChildReports -- collecting
	//      any leaf with bEnabled=true. If we skip this step, every test runs.
	//   2. Narrow to the filter expression and enable only the matching subset
	//      in a single recursion via SetVisibleTestsEnabled. This avoids the
	//      O(LeafReports * RequestedNames) per-leaf membership check that
	//      FAutomationReport::SetEnabledTests does in the explicit-names path.
	TSharedPtr<AutomationFilterCollection> EmptyFilters = MakeShared<AutomationFilterCollection>();
	AutomationController->SetFilter(EmptyFilters);
	AutomationController->SetVisibleTestsEnabled(false);

	TSharedPtr<AutomationFilterCollection> FilterCollection = MakeShared<AutomationFilterCollection>();
	TSharedPtr<FAutomationGroupFilter> GroupFilter = MakeShared<FAutomationGroupFilter>(FiltersList);
	FilterCollection->Add(GroupFilter);
	AutomationController->SetFilter(FilterCollection);
	AutomationController->SetVisibleTestsEnabled(true);

	TArray<FString> EnabledNames;
	AutomationController->GetEnabledTestNames(EnabledNames);

	if (EnabledNames.IsEmpty())
	{
		// Widen the tree back before returning; SetFilter above narrowed it.
		AutomationController->SetFilter(EmptyFilters);
		AutomationController->SetVisibleTestsEnabled(true);

		return MakeErrorResult<UToolCallAsyncResultAutomationTestRun>(FString::Printf(TEXT("No automation tests matched filter '%s'"), *FilterExpression));
	}

	UToolCallAsyncResultAutomationTestRun* Result = NewObject<UToolCallAsyncResultAutomationTestRun>();
	SetPendingRunResult(Result, EnabledNames);
	bRestoreFilterOnComplete = true;

	AutomationController->RunTests(true);
	EnableRunResultPolling();

	return Result;
}

FAutomationTestRunResults UAutomationTestToolset::GetTestResults()
{
	if (!AutomationController.IsValid())
	{
		return FAutomationTestRunResults();
	}

	return BuildRunResults(AutomationController, RunningTestNames);
}

FAutomationControllerStatus UAutomationTestToolset::GetTestStatus()
{
	FAutomationControllerStatus Status;

	Status.State = TEXT("Disabled");

	if (!AutomationController.IsValid())
	{
		return Status;
	}

	switch (AutomationController->GetTestState())
	{
	case EAutomationControllerModuleState::Ready:    Status.State = TEXT("Ready");    break;
	case EAutomationControllerModuleState::Running:  Status.State = TEXT("Running");  break;
	case EAutomationControllerModuleState::Disabled: Status.State = TEXT("Disabled"); break;
	}

	TArray<TSharedPtr<IAutomationReport>> EnabledReports = AutomationController->GetEnabledReports();
	TArray<TSharedPtr<IAutomationReport>> LeafReports;
	CollectLeafReports(EnabledReports, LeafReports);

	for (const TSharedPtr<IAutomationReport>& Report : LeafReports)
	{
		if (!Report.IsValid())
		{
			continue;
		}
		EAutomationState State = Report->GetState(0, 0);
		if (State == EAutomationState::Success)
		{
			Status.NumComplete++;
			Status.NumPassed++;
		}
		else if (State == EAutomationState::Fail)
		{
			Status.NumComplete++;
			Status.NumFailed++;
		}
		else if (State == EAutomationState::Skipped)
		{
			Status.NumComplete++;
		}
	}

	Status.NumEnabled = AutomationController->GetEnabledTestsNum();

	return Status;
}

bool UAutomationTestToolset::StopTests()
{
	if (!AutomationController.IsValid())
	{
		return false;
	}

	AutomationController->StopTests();

	if (PendingRunResult && !PendingRunResult->bIsComplete)
	{
		PendingRunResult->SetError(TEXT("Tests stopped by user"));
	}

	return true;
}

void UAutomationTestToolset::RequestWorkerDiscovery()
{
	if (!SessionManager.IsValid())
	{
		ISessionServicesModule& SessionServicesModule = FModuleManager::LoadModuleChecked<ISessionServicesModule>("SessionServices");
		SessionManager = SessionServicesModule.GetSessionManager();
	}
	DiscoveryElapsedSeconds = 0.0f;
	bDiscoveryRequested = true;
	bWorkersRequested = false;
}

void UAutomationTestToolset::CompleteDiscovery(bool bSuccessful)
{
	bDiscoveryRequested = false;
	TStrongObjectPtr<UAsyncFunctionResultBool> CompletedResult = TakePending(PendingDiscoveryResult);
	if (CompletedResult.IsValid() && !CompletedResult->bIsComplete)
	{
		if (bSuccessful)
		{
			CompletedResult->SetValue(true);
		}
		else
		{
			CompletedResult->SetError(TEXT("Discovery timed out"));
		}
	}
}

void UAutomationTestToolset::SetPendingDiscoveryResult(UAsyncFunctionResultBool* InResult)
{
	TStrongObjectPtr<UAsyncFunctionResultBool> SupersededResult = TakePending(PendingDiscoveryResult);
	PendingDiscoveryResult = InResult;
	if (SupersededResult.IsValid() && !SupersededResult->bIsComplete)
	{
		SupersededResult->SetError(TEXT("Superseded by new discovery request"));
	}
}

void UAutomationTestToolset::SetPendingRunResult(UToolCallAsyncResultAutomationTestRun* InResult, const TArray<FString>& InTestNames)
{
	TStrongObjectPtr<UToolCallAsyncResultAutomationTestRun> SupersededResult = TakePending(PendingRunResult);
	PendingRunResult = InResult;
	RunningTestNames = TSet<FString>(InTestNames);
	if (SupersededResult.IsValid() && !SupersededResult->bIsComplete)
	{
		SupersededResult->SetError(TEXT("Superseded by new test run"));
	}
}

void UAutomationTestToolset::EnableRunResultPolling()
{
	bWaitingForResults = true;
}

bool UAutomationTestToolset::OnTick(float DeltaTime)
{
	if (!AutomationController.IsValid())
	{
		return true;
	}

	IAutomationControllerModule::Get().Tick();
	AutomationController->Tick();

	// Discovery: find local session, request workers, wait for test list.
	// The timeout covers the entire process until HandleTestsRefreshed resolves
	// the pending discovery result.
	if (bDiscoveryRequested)
	{
		DiscoveryElapsedSeconds += DeltaTime;

		if (DiscoveryElapsedSeconds > DiscoveryTimeoutSeconds)
		{
			CompleteDiscovery(false);
		}
		else if (SessionManager.IsValid())
		{
			TSharedPtr<ISessionInfo> SelectedSession = SessionManager->GetSelectedSession();
			if (!SelectedSession.IsValid())
			{
				TArray<TSharedPtr<ISessionInfo>> Sessions;
				SessionManager->GetSessions(Sessions);
				for (const TSharedPtr<ISessionInfo>& Session : Sessions)
				{
					if (Session->GetSessionId() == FApp::GetSessionId())
					{
						SessionManager->SelectSession(Session);
						SelectedSession = Session;
						break;
					}
				}
			}

			if (SelectedSession.IsValid() && !bWorkersRequested)
			{
				AutomationController->RequestAvailableWorkers(SelectedSession->GetSessionId());
				bWorkersRequested = true;
			}
		}
	}

	// Poll for test run completion.
	if (bWaitingForResults && AutomationController->GetTestState() != EAutomationControllerModuleState::Running)
	{
		CompleteTestRun();
	}

	return true;
}

void UAutomationTestToolset::HandleTestsAvailable(EAutomationControllerModuleState::Type State)
{
	if (State == EAutomationControllerModuleState::Ready)
	{
		bControllerReady = true;
	}
	else if (State == EAutomationControllerModuleState::Disabled)
	{
		bControllerReady = false;
	}
}

void UAutomationTestToolset::HandleTestsRefreshed()
{
	bControllerReady = true;

	if (bDiscoveryRequested)
	{
		TSharedPtr<AutomationFilterCollection> Filters = MakeShared<AutomationFilterCollection>();
		AutomationController->SetFilter(Filters);
		AutomationController->SetVisibleTestsEnabled(true);

		CompleteDiscovery(true);
	}
}

void UAutomationTestToolset::CompleteTestRun()
{
	bWaitingForResults = false;

	TStrongObjectPtr<UToolCallAsyncResultAutomationTestRun> CompletedResult = TakePending(PendingRunResult);
	FAutomationTestRunResults RunResults;
	const bool bShouldCompleteResult = CompletedResult.IsValid() && !CompletedResult->bIsComplete;
	if (bShouldCompleteResult)
	{
		RunResults = BuildRunResults(AutomationController, RunningTestNames);
	}

	// RunTestsByFilter narrows GetFilteredReports() via SetFilter. Widen it back
	// to the post-discovery state (empty filter + all visible) so subsequent
	// ListTests / DiscoverTests calls see the full test set again.
	if (bRestoreFilterOnComplete && AutomationController.IsValid())
	{
		TSharedPtr<AutomationFilterCollection> EmptyFilters = MakeShared<AutomationFilterCollection>();
		AutomationController->SetFilter(EmptyFilters);
		AutomationController->SetVisibleTestsEnabled(true);
	}
	bRestoreFilterOnComplete = false;

	if (bShouldCompleteResult)
	{
		CompletedResult->SetValue(RunResults);
	}
}

void UAutomationTestToolset::CollectLeafReports(const TArray<TSharedPtr<IAutomationReport>>& Reports, TArray<TSharedPtr<IAutomationReport>>& OutLeaves)
{
	for (const TSharedPtr<IAutomationReport>& Report : Reports)
	{
		if (!Report.IsValid())
		{
			continue;
		}
		if (!Report->IsParent())
		{
			OutLeaves.Add(Report);
		}
		else
		{
			CollectLeafReports(Report->GetFilteredChildren(), OutLeaves);
		}
	}
}

FAutomationTestRunResults UAutomationTestToolset::BuildRunResults(const IAutomationControllerManagerPtr& Controller, const TSet<FString>& TestNames)
{
	FAutomationTestRunResults RunResults;

	const TArray<TSharedPtr<IAutomationReport>>& AllReports = Controller->GetFilteredReports();

	TArray<TSharedPtr<IAutomationReport>> LeafReports;
	CollectLeafReports(AllReports, LeafReports);

	for (const TSharedPtr<IAutomationReport>& Report : LeafReports)
	{
		if (!Report.IsValid() || !TestNames.Contains(Report->GetFullTestPath()))
		{
			continue;
		}

		EAutomationState State = Report->GetState(0, 0);
		const FAutomationTestResults& Results = Report->GetResults(0, 0);

		switch (State)
		{
		case EAutomationState::Success: RunResults.Passed++;  break;
		case EAutomationState::Fail:    RunResults.Failed++;  break;
		case EAutomationState::Skipped: RunResults.Skipped++; break;
		default: break;
		}

		RunResults.Duration += Results.Duration;

		FAutomationTestResultEntry& Entry = RunResults.Tests.AddDefaulted_GetRef();
		Entry.Name = Report->GetFullTestPath();
		Entry.State = State;
		Entry.Duration = Results.Duration;

		for (const FAutomationExecutionEntry& ExecutionEntry : Results.GetEntries())
		{
			if (ExecutionEntry.Event.Type == EAutomationEventType::Error)
			{
				Entry.Errors.Add(ExecutionEntry.Event.Message);
			}
			else if (ExecutionEntry.Event.Type == EAutomationEventType::Warning)
			{
				Entry.Warnings.Add(ExecutionEntry.Event.Message);
			}
		}
	}

	RunResults.Total = RunResults.Tests.Num();
	return RunResults;
}

bool UAutomationTestToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
