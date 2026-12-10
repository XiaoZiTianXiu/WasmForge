// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestExecutor.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ControlFlow.h"
#include "ControlFlowNode.h"
#include "E2E/MTFEnv.h"
#include "E2E/ModularTestE2ESuite.h"
#include "MTFAutomationShim.h"
#include "MTFTestContext.h"
#include "ModularSpec.h"
#include "ModularSuiteLifecycleTest.h"
#include "ModularTestErrorCapture.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestLog.h"
#include "ModularTestRegistry.h"
#include "ModularTestRunner.h"
#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "IAutomationControllerModule.h"
#include "IAutomationControllerManager.h"
#include "Logging/StructuredLog.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "IPythonScriptPlugin.h"
#include "MessageLogModule.h"
#endif

// Matches the core state-trace lines in AutomationTest.cpp; parsed for crash attribution, so emitted unconditionally.
DEFINE_LOG_CATEGORY_STATIC(LogAutomationTestStateTrace, Log, All);

#define LOCTEXT_NAMESPACE "ModularTestExecutor"

namespace
{
	// Structured-results schema; fields, Outcome values and field meanings are a contract - bump on any rename,
	// removal or meaning change. v2: total/passed/failed/skipped include suite-phase outcomes; v1 counted tests only.
	constexpr int32 MTFResultsSchemaVersion = 2;

	constexpr double LiveHeartbeatFirstEmitSeconds = 10.0;
	constexpr double LiveHeartbeatRepeatSeconds = 30.0;

	// One rebuild per window instead of per call: the suite hook behind it can enter the BP VM.
	constexpr double LiveStatusCacheWindowSeconds = 0.05;

	// A test re-stamps its phase clock at every phase entry and poll, so sub-threshold elapsed is churn, not signal.
	constexpr double ToastElapsedMinSeconds = 5.0;

	constexpr int32 ToastActivityMaxChars = 96;

	void LogModularTestResult(const FString& TestName, const TCHAR* Outcome, double DurationSeconds)
	{
		UE_LOGFMT(LogModularTest, Display, "MTF test result: {Test} {Outcome} in {DurationSeconds}s",
			("SchemaVersion", MTFResultsSchemaVersion),
			("Test", TestName),
			("Outcome", Outcome),
			("DurationSeconds", DurationSeconds));
	}

	// Distinct event from a test result: a scraper counting test results must not see suite phases as tests.
	void LogModularSuitePhaseResult(const FString& SuiteName, const TCHAR* Phase, const TCHAR* Outcome, double DurationSeconds)
	{
		UE_LOGFMT(LogModularTest, Display, "MTF suite phase result: {Suite} {Phase} {Outcome} in {DurationSeconds}s",
			("SchemaVersion", MTFResultsSchemaVersion),
			("Suite", SuiteName),
			("Phase", Phase),
			("Outcome", Outcome),
			("DurationSeconds", DurationSeconds));
	}

	bool IsEnvRecycleForcedByCommandLine()
	{
		static const bool bForced = []()
		{
			const bool bParam = FParse::Param(FCommandLine::Get(), TEXT("MTF.RecycleEnvBetweenTests"));

			if (bParam)
			{
				UE_LOGF(LogModularTest, Display, "MTF.RecycleEnvBetweenTests: forcing env recycle between every test");
			}

			return bParam;
		}();

		return bForced;
	}

}

namespace UE::MTF
{
	// Game-thread-only; every writer and reader runs on the GT, so no locking.
	static TOptional<bool> GEnvRecycleOverride;

	void SetEnvRecycleOverride(TOptional<bool> Override)
	{
		check(IsInGameThread());

		GEnvRecycleOverride = Override;
	}

	TOptional<bool> GetEnvRecycleOverride()
	{
		return GEnvRecycleOverride;
	}

	bool IsEnvRecycleRequested(const UModularTestSuite& Suite)
	{
		// The override is absolute: an explicit false disables recycle even for suites that opt in.
		if (GEnvRecycleOverride.IsSet())
		{
			return GEnvRecycleOverride.GetValue();
		}

		return Suite.ShouldRecycleEnvBetweenTests() || IsEnvRecycleForcedByCommandLine();
	}

	static bool GRunOverridesApplied = false;

#if WITH_EDITOR
	// Ref-counted so nested Apply/Release pairs (eg, the run-override self-test inside a run) leave the enclosing run's holds in place.
	static int32 GRunHoldCount = 0;

	static TOptional<bool> GSavedMessageLogPopupDisabled;

	static const FName GPythonContentAllowAllOwner = "ModularTestFramework";
#endif

	void ApplyRunOverrides(const FModularTestRunOverrides& Overrides)
	{
		check(IsInGameThread());

#if WITH_EDITOR
		// Counted before acquiring: registering the Python override may synchronously run Python that re-enters the run-override lifecycle.
		if (++GRunHoldCount == 1)
		{
			// A popup mid-run steals focus, and the CVar holds against modules that re-enable the display mid-run; the log still accumulates for inspection afterwards.
			if (IConsoleVariable* DisableMessageLogPopup = IConsoleManager::Get().FindConsoleVariable(TEXT("MessageLog.DisablePopup")))
			{
				GSavedMessageLogPopupDisabled = DisableMessageLogPopup->GetBool();
				DisableMessageLogPopup->Set(true);
			}

			// Shipping Python (eg, a locked-down editor build) denies content Python by default; held until the run boundary so Python tests stay admitted from discovery through the run.
			if (IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get())
			{
				PythonPlugin->RegisterPythonContentAllowAllOverride(GPythonContentAllowAllOwner);
			}
		}
#endif

		ApplyRunOverrideKnobs(Overrides);
	}

	void ApplyRunOverrideKnobs(const FModularTestRunOverrides& Overrides)
	{
		check(IsInGameThread());

		// All-unset means the run carries no overrides; skipping keeps hosts that push the setters directly untouched.
		if (!Overrides.SuspendTimeouts.IsSet() && !Overrides.TimeoutScale.IsSet() && !Overrides.RecycleEnv.IsSet())
		{
			return;
		}

		// Suppression makes the scale irrelevant, so it applies unset rather than as a stale value.
		SetTimeoutsSuppressedOverride(Overrides.SuspendTimeouts);
		SetTimeoutScaleOverride(Overrides.SuspendTimeouts.Get(false) ? TOptional<double>() : Overrides.TimeoutScale);
		SetEnvRecycleOverride(Overrides.RecycleEnv);

		GRunOverridesApplied = true;
	}

	void ReleaseAppliedRunOverrides()
	{
		check(IsInGameThread());

#if WITH_EDITOR
		// Released ahead of the knob gate: the holds apply even to runs that carry no knob overrides.
		// A release with nothing held is a no-op, so the registration and cancel paths can release a replaced run's leftovers unconditionally.
		// Counted before releasing: unregistering the Python override may synchronously run Python that re-enters the run-override lifecycle.
		if (GRunHoldCount > 0 && --GRunHoldCount == 0)
		{
			if (GSavedMessageLogPopupDisabled.IsSet())
			{
				if (IConsoleVariable* DisableMessageLogPopup = IConsoleManager::Get().FindConsoleVariable(TEXT("MessageLog.DisablePopup")))
				{
					DisableMessageLogPopup->Set(GSavedMessageLogPopupDisabled.GetValue());
				}

				GSavedMessageLogPopupDisabled.Reset();
			}

			if (IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get())
			{
				PythonPlugin->UnregisterPythonContentAllowAllOverride(GPythonContentAllowAllOwner);
			}
		}
#endif

		if (!GRunOverridesApplied)
		{
			return;
		}

		GRunOverridesApplied = false;

		SetTimeoutsSuppressedOverride(TOptional<bool>());
		SetTimeoutScaleOverride(TOptional<double>());
		SetEnvRecycleOverride(TOptional<bool>());
	}

	bool AreRunOverridesApplied()
	{
		check(IsInGameThread());

		return GRunOverridesApplied;
	}

	EModularTestPhaseOutcome MapSuiteSetupOutcome(bool bGateSkipped, bool bTimedOut, bool bHasErrors, bool bShouldSkipTests)
	{
		if (bGateSkipped)
		{
			return EModularTestPhaseOutcome::Skipped;
		}

		if (bTimedOut)
		{
			return EModularTestPhaseOutcome::TimedOut;
		}

		if (bHasErrors)
		{
			return EModularTestPhaseOutcome::Failed;
		}

		if (bShouldSkipTests)
		{
			return EModularTestPhaseOutcome::Skipped;
		}

		return EModularTestPhaseOutcome::Completed;
	}
}

void FModularTestExecutor::RecordLivePhase(const FString& DisplayName, UModularTestSuite* Suite, double BudgetSeconds)
{
	LivePhaseDisplayName = DisplayName;
	LivePhaseSuite = Suite;
	LivePhaseStartSeconds = FPlatformTime::Seconds();
	LivePhaseBudgetSeconds = UE::MTF::AreTimeoutsSuppressed() ? 0.0 : BudgetSeconds;

	bLiveStatusCacheValid = false;
}

void FModularTestExecutor::SetLivePhaseBudget(double BudgetSeconds)
{
	LivePhaseBudgetSeconds = UE::MTF::AreTimeoutsSuppressed() ? 0.0 : BudgetSeconds;

	bLiveStatusCacheValid = false;
}

void FModularTestExecutor::ClearLivePhase()
{
	LivePhaseDisplayName.Reset();
	LivePhaseSuite.Reset();
	LivePhaseStartSeconds = 0.0;
	LivePhaseBudgetSeconds = 0.0;

	bLiveStatusCacheValid = false;
}

void FModularTestExecutor::EmitLivePhaseEvent(EModularTestPhaseEventType Type, const FString& PhaseDisplayName, const FString& PluginName, const FString& BucketKey, const FString& SuiteDisplayName, double DurationSeconds, EModularTestPhaseOutcome Outcome)
{
	FModularTestPhaseEvent Event;
	Event.Type = Type;
	Event.PhaseDisplayName = PhaseDisplayName;
	Event.PluginName = PluginName;
	Event.BucketKey = BucketKey;
	Event.SuiteDisplayName = SuiteDisplayName;
	Event.DurationSeconds = DurationSeconds;
	Event.Outcome = Outcome;

	FModularTestLiveEvents::Get().EmitPhaseEvent(Event);
}

FModularTestLiveStatus FModularTestExecutor::GetLiveStatus() const
{
	const double NowSeconds = FPlatformTime::Seconds();

	// Windowed on wall clock: commandlet loops and the hand-pumped teardown loop never advance a frame counter, so a frame-keyed memo would serve one snapshot forever.
	if (bLiveStatusCacheValid && NowSeconds - LiveStatusBuiltSeconds < LiveStatusCacheWindowSeconds)
	{
		return LiveStatusCache;
	}

	FModularTestLiveStatus Status;

	// The final-teardown window still has a live phase after bRunStarted drops, and it is the wait most in need of a surface.
	Status.bRunning = bRunStarted || bFinalTeardownPending || !LivePhaseDisplayName.IsEmpty();
	Status.ReportedOutcomes = NumPassed + NumWarn + NumFailed + NumSkipped + NumXFail + NumXPass;

	// Outcomes accumulate across passes while the total is per-pass, so the reported figure is folded into the
	// pass in flight before it can stand in for dispatch progress.
	const int32 ReportedThisPass = Status.ReportedOutcomes - CompletedPassCount * RunApplicableTestCount;

	// Skips and cascades never report an outcome, so counting dispatch is what lets progress reach the total.
	Status.CompletedTests = FMath::Clamp(FMath::Max(DispatchedPathsThisRun.Num(), ReportedThisPass), 0, RunApplicableTestCount);
	Status.TotalTests = RunApplicableTestCount;
	Status.CompletedPasses = CompletedPassCount;
	Status.CurrentTestPath = LiveCurrentTestPath;
	Status.PhaseDisplayName = LivePhaseDisplayName;
	Status.PhaseStartSeconds = LivePhaseStartSeconds;
	Status.PhaseBudgetSeconds = LivePhaseBudgetSeconds;
	Status.RunStartSeconds = RunStartTime;

	if (UModularTestSuite* Suite = LivePhaseSuite.Get())
	{
		Status.SuiteDisplayName = Suite->GetDisplayName().ToString();
		Status.DetailText = Suite->GetLiveStatusText();
	}

	LiveStatusCache = Status;
	LiveStatusBuiltSeconds = NowSeconds;
	bLiveStatusCacheValid = true;

	return Status;
}

void FModularTestExecutor::TickLiveFeedback()
{
	const FModularTestLiveStatus Status = GetLiveStatus();

	// bRunning outlives bRunStarted through the end-of-run teardown pump, which is the wait most in need of a surface.
	if (!Status.bRunning)
	{
		return;
	}

	const double NowSeconds = FPlatformTime::Seconds();
	const bool bHasLivePhase = !Status.PhaseDisplayName.IsEmpty() && Status.PhaseStartSeconds > 0.0;

	// A skipped test stamps no phase, so anchoring on the phase alone would freeze a whole cascade on whatever ran last.
	const double ElapsedSeconds = bHasLivePhase ? NowSeconds - Status.PhaseStartSeconds : NowSeconds - Status.RunStartSeconds;

	const bool bSuitePhase = Status.PhaseDisplayName == TEXT("SuiteSetup") || Status.PhaseDisplayName == TEXT("SuiteTeardown");

	FString Activity;
	if (bSuitePhase)
	{
		// A collected-suite completion has already dropped the live suite, leaving only the phase name.
		Activity = Status.SuiteDisplayName.IsEmpty() ? Status.PhaseDisplayName : Status.PhaseDisplayName + TEXT(": ") + Status.SuiteDisplayName;
	}
	else
	{
		Activity = Status.CurrentTestPath.IsEmpty() ? Status.PhaseDisplayName : Status.CurrentTestPath;
	}

	if (RunNotification.IsValid() && !Activity.IsEmpty())
	{
		FString TimeText;

		if (bSuitePhase || ElapsedSeconds >= ToastElapsedMinSeconds)
		{
			const FString BudgetText = bHasLivePhase && Status.PhaseBudgetSeconds > 0.0 ? FString::Printf(TEXT("/%.0fs"), Status.PhaseBudgetSeconds) : FString();
			TimeText = FString::Printf(TEXT(" - %.0fs%ls"), ElapsedSeconds, *BudgetText);
		}

		// Spec inner paths are sentence-length; the tail segments are the identifying ones.
		const FString ActivityText = Activity.Len() > ToastActivityMaxChars ? FString(TEXT("...")) + Activity.Right(ToastActivityMaxChars - 3) : Activity;

		const FString ProgressText = FString::Printf(TEXT("(%d/%d) %ls%ls"), FMath::Min(Status.CompletedTests, Status.TotalTests), Status.TotalTests, *ActivityText, *TimeText);
		RunNotification.SetProgressText(FText::FromString(ProgressText));
	}

	// The heartbeat reports a wait; a skip cascade has none.
	if (!bHasLivePhase)
	{
		return;
	}

	if (LiveHeartbeatPhaseStartSeconds != Status.PhaseStartSeconds)
	{
		LiveHeartbeatPhaseStartSeconds = Status.PhaseStartSeconds;
		LiveHeartbeatNextSeconds = Status.PhaseStartSeconds + LiveHeartbeatFirstEmitSeconds;
	}

	if (NowSeconds < LiveHeartbeatNextSeconds)
	{
		return;
	}

	const FString Detail = Status.DetailText.IsEmpty() ? FString() : FString::Printf(TEXT(" (%ls)"), *Status.DetailText);

	if (Status.PhaseBudgetSeconds > 0.0)
	{
		UE_LOGF(LogModularTest, Display, "[%ls] waiting %.0fs/%.0fs%ls", *Status.PhaseDisplayName, ElapsedSeconds, Status.PhaseBudgetSeconds, *Detail);
	}
	else
	{
		UE_LOGF(LogModularTest, Display, "[%ls] waiting %.0fs%ls", *Status.PhaseDisplayName, ElapsedSeconds, *Detail);
	}

	LiveHeartbeatNextSeconds = NowSeconds + LiveHeartbeatRepeatSeconds;
}

void FModularTestExecutor::PollUntilComplete(FControlFlowNodeRef FlowHandle, TFunction<bool()> IsComplete, float Timeout, TFunction<void()> OnTimeout)
{
	TWeakPtr<FModularTestExecutor> WeakSelf = AsWeak();
	// Weak-ref the flow this poll is bound to. If ExecuteTest runs again before this ticker
	// fires, the old flow may be cancelled and CurrentFlow reassigned. We must bail in that
	// case rather than drive ContinueFlow on a stale node or call a stale IsComplete closure.
	TWeakPtr<FControlFlow> WeakPollFlow = CurrentFlow;
	TSharedRef<double> StartTime = MakeShared<double>(FPlatformTime::Seconds());
	TSharedRef<bool> bTimeoutFired = MakeShared<bool>(false);
	// Scaled once here so every caller's GetPhaseTimeout() (base or override) grows under a debugger without each override having to know about it.
	const double ScaledTimeout = static_cast<double>(Timeout) * UE::MTF::GetEffectiveTimeoutScale();
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda(
			[WeakSelf, WeakPollFlow, FlowHandle, IsComplete = MoveTemp(IsComplete), ScaledTimeout, OnTimeout = MoveTemp(OnTimeout), StartTime, bTimeoutFired](float DeltaTime) -> bool
			{
				TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin();
				if (!Self.IsValid())
				{
					return false;
				}

				if (Self->bFlowStepExecuting)
				{
					return true;
				}

				// Bail if the flow we were bound to is gone, the executor has moved on to a
				// different flow, or the flow has been cancelled/completed. The IsRunning()
				// check matters because FlowHandle (captured by value) keeps the node alive
				// independently of its owning flow - we must not call ContinueFlow() on a
				// node whose flow is no longer driving its state machine.
				TSharedPtr<FControlFlow> PollFlow = WeakPollFlow.Pin();
				if (!PollFlow.IsValid() || PollFlow != Self->CurrentFlow || !PollFlow->IsRunning())
				{
					return false;
				}

				bool bComplete;
				{
					TGuardValue<bool> ReentrancyGuard(Self->bFlowStepExecuting, true);
					bComplete = IsComplete();
				}

				if (bComplete)
				{
					FlowHandle->ContinueFlow();
					return false;
				}

				if (UE::MTF::AreTimeoutsSuppressed())
				{
					return true;
				}

				double Elapsed = FPlatformTime::Seconds() - *StartTime;

				if (!*bTimeoutFired && Elapsed > ScaledTimeout)
				{
					*bTimeoutFired = true;
					TGuardValue<bool> ReentrancyGuard(Self->bFlowStepExecuting, true);
					if (OnTimeout)
					{
						OnTimeout();
					}
				}

				if (Elapsed > ScaledTimeout * 3.0)
				{
					FlowHandle->ContinueFlow();
					return false;
				}
				return true;
			}));
}

void FModularTestExecutor::PollUntilComplete(TFunction<bool()> IsComplete, float Timeout, TFunction<void()> OnTimeout, TFunction<void()> OnComplete)
{
	TWeakPtr<FModularTestExecutor> WeakSelf = AsWeak();
	TSharedRef<double> StartTime = MakeShared<double>(FPlatformTime::Seconds());
	TSharedRef<bool> bTimeoutFired = MakeShared<bool>(false);
	// Scaled once here so every caller's GetPhaseTimeout() (base or override) grows under a debugger without each override having to know about it.
	const double ScaledTimeout = static_cast<double>(Timeout) * UE::MTF::GetEffectiveTimeoutScale();
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda(
			[WeakSelf, IsComplete = MoveTemp(IsComplete), ScaledTimeout, OnTimeout = MoveTemp(OnTimeout), OnComplete = MoveTemp(OnComplete), StartTime, bTimeoutFired](float DeltaTime) -> bool
			{
				TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin();
				if (!Self.IsValid())
				{
					return false;
				}

				if (IsComplete())
				{
					if (OnComplete)
					{
						OnComplete();
					}
					return false;
				}

				if (UE::MTF::AreTimeoutsSuppressed())
				{
					return true;
				}

				double Elapsed = FPlatformTime::Seconds() - *StartTime;

				if (!*bTimeoutFired && Elapsed > ScaledTimeout)
				{
					*bTimeoutFired = true;
					if (OnTimeout)
					{
						OnTimeout();
					}
				}

				if (Elapsed > ScaledTimeout * 3.0)
				{
					if (OnComplete)
					{
						OnComplete();
					}
					return false;
				}
				return true;
			}));
}

FModularTestExecutor::FModularTestExecutor()
{
	ErrorCapture = MakeShared<FErrorLogCapture>();
}

FModularTestExecutor::~FModularTestExecutor()
{
	Cleanup();
}

void FModularTestExecutor::SetDiscoveryFailures(TSet<FString> Companions, TSet<FString> Plugins, const TMap<FString, TSet<FString>>& InNonOwnerClaimantsByCompanion)
{
	DiscoveryFailedCompanions = MoveTemp(Companions);
	DiscoveryFailedPlugins = MoveTemp(Plugins);
	NonOwnerClaimantsByCompanion = InNonOwnerClaimantsByCompanion;

	// A discovery failure blames only the elected owner, and it leaves every claimant of that companion with no tests at
	// all, so nothing else can ever mark them; this is the one fan-out the partition does not make redundant.
	if (bTestDependenciesEnabled)
	{
		for (const FString& FailedCompanion : DiscoveryFailedCompanions)
		{
			if (const TSet<FString>* NonOwnerClaimants = NonOwnerClaimantsByCompanion.Find(FailedCompanion))
			{
				DiscoveryFailedPlugins.Append(*NonOwnerClaimants);
			}
		}
	}

	FailedCompanions = DiscoveryFailedCompanions;
	FailedPlugins = DiscoveryFailedPlugins;
}

void FModularTestExecutor::SetUnhostedPrerequisites(TSet<FString> Refused, TSet<FString> Failed)
{
	UnhostedRefusedPrerequisites = MoveTemp(Refused);
	UnhostedFailedPrerequisites = MoveTemp(Failed);

	SkippedCompanions.Append(UnhostedRefusedPrerequisites);
	FailedCompanions.Append(UnhostedFailedPrerequisites);
}

bool FModularTestExecutor::HasRunFailures() const
{
	return NumFailed > 0 || NumXPass > 0 || NumSuiteTeardownFailed > 0 || !DiscoveryFailedCompanions.IsEmpty();
}

void FModularTestExecutor::RegisterBucket(const FString& BucketKey, TSharedRef<FModularTestBucket> Bucket, const TArray<FString>& TestPaths, const TArray<UModularTest*>& Tests, const TArray<FString>& InnerSpecPaths, int32 SortPriority)
{
	check(TestPaths.Num() == Tests.Num());
	check(TestPaths.Num() == InnerSpecPaths.Num());
	for (int32 Index = 0; Index < TestPaths.Num(); ++Index)
	{
		TestPathToBucketKey.Add(TestPaths[Index], BucketKey);
		TestPathToTest.Add(TestPaths[Index], Tests[Index]);
		TestPathToSortPriority.Add(TestPaths[Index], SortPriority);
		if (!InnerSpecPaths[Index].IsEmpty())
		{
			FullPathToInnerSpecPath.Add(TestPaths[Index], InnerSpecPaths[Index]);
		}
	}
	Buckets.Add(BucketKey, MoveTemp(Bucket));
}

bool FModularTestExecutor::RegisterSuiteLifecycle(const FString& BucketKey, UModularSuiteLifecycleTest* SetupTest, const FString& SetupPath, int32 SetupPriority, UModularSuiteLifecycleTest* TeardownTest, const FString& TeardownPath, int32 TeardownPriority)
{
	if (TestPathToBucketKey.Contains(SetupPath) || TestPathToBucketKey.Contains(TeardownPath))
	{
		UE_LOGF(LogModularTest, Warning, "[Executor] Lifecycle path collision for bucket '%ls' - falling back to lazy suite lifecycle for this bucket.", *BucketKey);
		return false;
	}

	TestPathToBucketKey.Add(SetupPath, BucketKey);
	TestPathToTest.Add(SetupPath, SetupTest);
	TestPathToSortPriority.Add(SetupPath, SetupPriority);
	TestPathToLifecycle.Add(SetupPath, SetupTest);
	LifecycleTests.Add(TStrongObjectPtr<UModularTest>(SetupTest));

	TestPathToBucketKey.Add(TeardownPath, BucketKey);
	TestPathToTest.Add(TeardownPath, TeardownTest);
	TestPathToSortPriority.Add(TeardownPath, TeardownPriority);
	TestPathToLifecycle.Add(TeardownPath, TeardownTest);
	LifecycleTests.Add(TStrongObjectPtr<UModularTest>(TeardownTest));

	return true;
}

void FModularTestExecutor::SetTestDependenciesEnabled(bool bEnabled)
{
	bTestDependenciesEnabled = bEnabled;
}

bool FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(const FString& Companion, const TMap<FString, TSet<FString>>& CompanionDependencies, const TSet<FString>& InFailedCompanions, const TSet<FString>& InSkippedCompanions, FString& OutPrereq, bool& bOutPrereqFailed)
{
	const TSet<FString>* Prerequisites = CompanionDependencies.Find(Companion);
	if (!Prerequisites)
	{
		return false;
	}

	for (const FString& Prerequisite : *Prerequisites)
	{
		if (InFailedCompanions.Contains(Prerequisite))
		{
			OutPrereq = Prerequisite;
			bOutPrereqFailed = true;
			return true;
		}
	}

	for (const FString& Prerequisite : *Prerequisites)
	{
		if (InSkippedCompanions.Contains(Prerequisite))
		{
			OutPrereq = Prerequisite;
			bOutPrereqFailed = false;
			return true;
		}
	}

	return false;
}

void FModularTestExecutor::RecordFailedPlugin(const FString& PluginName, TSet<FString>& OutFailedPlugins)
{
	if (PluginName.IsEmpty())
	{
		return;
	}

	OutFailedPlugins.Add(PluginName);
}

bool FModularTestExecutor::ShouldSkipForFailedPluginDependency(const TSet<FString>* Deps, const TSet<FString>& InFailedPlugins, FString& OutFailedDep)
{
	if (!Deps)
	{
		return false;
	}

	for (const FString& FailedPlugin : InFailedPlugins)
	{
		if (Deps->Contains(FailedPlugin))
		{
			OutFailedDep = FailedPlugin;
			return true;
		}
	}

	return false;
}

void FModularTestExecutor::RecordPrereqSuiteFailure(const FString& Companion, const FString& PluginName, bool bTestDependenciesEnabled, TSet<FString>& OutFailedCompanions, TSet<FString>& OutFailedPlugins)
{
	if (!Companion.IsEmpty())
	{
		OutFailedCompanions.Add(Companion);
	}

	if (bTestDependenciesEnabled)
	{
		RecordFailedPlugin(PluginName, OutFailedPlugins);
	}
}

bool FModularTestExecutor::ShouldReportMidRunSkip(bool bSkipRequested, bool bHasUnexpectedErrors, bool bMetExpectedErrors)
{
	return bSkipRequested && !bHasUnexpectedErrors && bMetExpectedErrors;
}

bool FModularTestExecutor::ShouldSkipEntireBucket(const FModularTestBucket& Bucket, bool& bOutSkipFromFailure) const
{
	bOutSkipFromFailure = false;

	FString UnusedPrereq;
	bool bPrereqFailed = false;
	if (ShouldSkipForUnsatisfiedPrereq(Bucket.TestCompanion, FModularTestRegistry::Get().GetCompanionDependencies(), FailedCompanions, SkippedCompanions, UnusedPrereq, bPrereqFailed))
	{
		bOutSkipFromFailure = bPrereqFailed;
		return true;
	}

	if (!bTestDependenciesEnabled)
	{
		return false;
	}

	const TMap<FString, TSet<FString>>& DepMap = FModularTestRegistry::Get().GetPluginDependencies();
	for (const TStrongObjectPtr<UModularTest>& TestPtr : Bucket.Tests)
	{
		UModularTest* BucketTest = TestPtr.Get();
		if (!BucketTest)
		{
			continue;
		}

		FString UnusedFailedDep;
		const bool bThisTestSkips = ShouldSkipForFailedPluginDependency(DepMap.Find(BucketTest->GetPluginName()), FailedPlugins, UnusedFailedDep);

		if (!bThisTestSkips)
		{
			return false;
		}
	}

	// The dependency cascade is keyed off FailedPlugins, so a whole-bucket dep skip is failure-rooted by construction.
	bOutSkipFromFailure = true;
	return true;
}

int32 FModularTestExecutor::CountApplicableTests() const
{
	const EMTFTestContext ProcessContexts = UE::MTF::GetCurrentProcessContexts();

	int32 ApplicableCount = 0;
	for (const TPair<FString, TWeakObjectPtr<UModularTest>>& Pair : TestPathToTest)
	{
		UModularTest* Test = Pair.Value.Get();
		if (!Test)
		{
			continue;
		}

		const FString* BucketKeyPtr = TestPathToBucketKey.Find(Pair.Key);
		const TSharedRef<FModularTestBucket>* BucketPtr = BucketKeyPtr ? Buckets.Find(*BucketKeyPtr) : nullptr;
		UModularTestSuite* Suite = BucketPtr ? (*BucketPtr)->Suite.Get() : nullptr;

		// Mirror GetTests: a known suite that cannot run here excludes the entry; an absent suite falls through to dispatch.
		if (Suite && !UE::MTF::IsTestApplicable(Test->GetRequiredContext(), Suite->GetSupportedContexts(), ProcessContexts))
		{
			continue;
		}

		++ApplicableCount;
	}

	return ApplicableCount;
}

void FModularTestExecutor::GetTests(TArray<FAutomationTestInfo>& OutTests) const
{
	const EMTFTestContext ProcessContexts = UE::MTF::GetCurrentProcessContexts();

	int32 NumExcluded = 0;
	TSet<FString> ExcludedSuites;

	for (const TPair<FString, TWeakObjectPtr<UModularTest>>& Pair : TestPathToTest)
	{
		UModularTest* Test = Pair.Value.Get();
		if (!Test)
		{
			// Bucket holds TStrongObjectPtr; this firing means the bucket was removed or
			// its Tests array was mutated.
			ensureMsgf(false, TEXT("[Executor] Test '%s' GC'd while registered."), *Pair.Key);
			UE_LOGF(LogModularTest, Error, "[Executor] Test '%ls' was garbage-collected; dropping from GetTests.", *Pair.Key);
			continue;
		}

		const EMTFTestContext Required = Test->GetRequiredContext();

		const FString* BucketKeyPtr = TestPathToBucketKey.Find(Pair.Key);
		const TSharedRef<FModularTestBucket>* BucketPtr = BucketKeyPtr ? Buckets.Find(*BucketKeyPtr) : nullptr;
		UModularTestSuite* Suite = BucketPtr ? (*BucketPtr)->Suite.Get() : nullptr;

		// Drop an entry only when its suite is known and cannot run in this process; an absent suite falls through to dispatch.
		if (Suite)
		{
			if (!UE::MTF::IsTestApplicable(Required, Suite->GetSupportedContexts(), ProcessContexts))
			{
				++NumExcluded;
				ExcludedSuites.Add(Suite->GetClass()->GetName());
				continue;
			}
		}

		const EAutomationTestFlags SFFlags = UE::MTF::MakeFullFlags(Required);

		FAutomationTestInfo Info(Pair.Key, Pair.Key, Pair.Key, SFFlags, 1);
		Info.SetSortPriority(TestPathToSortPriority.FindRef(Pair.Key));
		OutTests.Add(MoveTemp(Info));
	}

	if (NumExcluded > 0)
	{
		TArray<FString> ExcludedSuiteNames = ExcludedSuites.Array();
		ExcludedSuiteNames.Sort();
		const FString ExcludedSuiteList = FString::Join(ExcludedSuiteNames, TEXT(", "));

		const FString Signature = FString::Printf(TEXT("%d|%s"), NumExcluded, *ExcludedSuiteList);
		if (Signature != LastExclusionSignature)
		{
			LastExclusionSignature = Signature;
			UE_LOGF(LogModularTest, Display, "[Executor] %d test(s) not applicable to %ls context; excluded from this run (suites: %ls).", NumExcluded, *UE::MTF::ToString(ProcessContexts), *ExcludedSuiteList);
		}
	}
}

// Builds a FControlFlow per dispatch that drives one test through its full lifecycle.
//
// Flow structure:
//   [TeardownPrevSuite]   Only if the previous bucket differs from this one (suite swap).
//   [SetupNewSuite]       Only on suite swap. Commits CurrentHotBucketKey inside the step.
//   SkipCheck             Sets bSkipped if suite or test asks to skip.
//   OnBeforeTest          Hooks error capture to this test + fires suite hook.
//   Setup / RunTest / EndTest / Teardown   Each: sync call then PollUntilComplete on its IsXComplete().
//                                Short-circuits on bSkipped or HasFatalFailure, except EndTest (the env
//                                per-test reset) which still runs after a fatal failure.
//   OnAfterTest           Fires suite hook + unhooks error capture.
//   OnFlowComplete        Calls FinishAndReport which builds result + fires OnComplete.
//
// Same-bucket dispatches skip the teardown/setup steps - the suite stays hot between tests
// in one bucket. Cleanup() cancels the flow and tears the suite down explicitly.
void FModularTestExecutor::ExecuteTest(const FString& FullTestPath, FOnExecutorTestComplete OnComplete)
{
	// Cancel any prior flow before touching Pending* so cancel-side delegates see old state.
	if (CurrentFlow.IsValid())
	{
		UE_LOGF(LogModularTest, Warning, "[Executor] Prior flow still active when ExecuteTest called; cancelling.");
		EmitCancelledEnd();
		CurrentFlow->CancelFlow();
	}

	ClearLivePhase();
	LiveCurrentTestPath = FullTestPath;

	// IAutomationControllerManager::CurrentTestPass is private with no public accessor; duplicate dispatch is the only signal available to the worker.
	if (DispatchedPathsThisPass.Contains(FullTestPath))
	{
		UE_LOGF(LogModularTest, Display, "[Executor] Pass boundary: re-dispatch of '%ls' - rebuilding cached Test/Suite UObjects.", *FullTestPath);

		CurrentTestScope.Reset();
		CurrentTest.Reset();
		CurrentSuite.Reset();

		TeardownCurrentHotBucket();
		RebuildBucketsForPassBoundary();
		FailedPlugins = DiscoveryFailedPlugins;
		FailedCompanions = DiscoveryFailedCompanions;
		FailedCompanions.Append(UnhostedFailedPrerequisites);
		SkippedCompanions = UnhostedRefusedPrerequisites;
		SetupFailedBucketsThisRun.Reset();
		DispatchedPathsThisPass.Reset();

		// Progress is per-pass against a per-pass total, so a new pass restarts it rather than climbing past the total.
		DispatchedPathsThisRun.Reset();
		CompletedPassCount += 1;
	}
	DispatchedPathsThisPass.Add(FullTestPath);

	DispatchedPathsThisRun.Add(FullTestPath);

	PendingOnComplete = MoveTemp(OnComplete);
	PendingTestPath = FullTestPath;
	TestStartTime = FPlatformTime::Seconds();
	if (!bRunStarted)
	{
		// A tally here means a dispatch bypassed the runner and is backing out the prior run's deferred close, knob release included.
		if (bTallyEmitted && !bRunAbandoned)
		{
			ReleaseOwnedRunOverrides();
		}

		bRunStarted = true;
		bTallyEmitted = false;
		bTallyFromControllerDisable = false;
		bRunStartTimeSet = true;
		RunStartTime = FPlatformTime::Seconds();
		SetupFailedBucketsThisRun.Reset();

		// Post-filter so the toast agrees with the eventual "Run complete" total; context-excluded entries never dispatch.
		// Suite setups and teardowns count as tests: they dispatch, run, take time and can fail like any other.
		RunApplicableTestCount = CountApplicableTests();

		UE_LOGF(LogModularTest, Display, "[Executor] Starting %d test(s)", RunApplicableTestCount);

		bRunDispatchQueued = false;
		const FText RunStartingText = FText::Format(LOCTEXT("RunStarting", "Starting {0} test(s)"), RunApplicableTestCount);
		if (RunNotification.IsValid())
		{
			RunNotification.SetProgressText(RunStartingText);
		}
		else
		{
			// A dispatch that bypassed RunTests (e.g. the Session Frontend after a mount) has no toast handed over.
			RunNotification = UE::MTF::FMTFProgressScope::Acquire(RunStartingText);
			if (RunNotification.IsOwner())
			{
				RunNotification.SetCancelHandler([]()
				{
					FModularTestRunner::CancelTests();
				});
			}
		}

		bFinalTeardownPending = false;

		bLiveRunCompletedEmitted = false;
		EmitLivePhaseEvent(EModularTestPhaseEventType::RunStarted, FString(), FString(), FString(), FString(), 0.0, EModularTestPhaseOutcome::Completed);

		// A second pass re-enters this block, so keep the one live ticker rather than stacking one per pass.
		if (!LiveTickerHandle.IsValid())
		{
			TWeakPtr<FModularTestExecutor> WeakSelf = AsWeak();
			LiveTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[WeakSelf](float DeltaTime) -> bool
				{
					TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin();
					if (!Self.IsValid())
					{
						return false;
					}

					// The status hook can enter the BP VM, so never run it inside a flow step already executing user code.
					if (Self->bFlowStepExecuting)
					{
						return true;
					}

					Self->TickLiveFeedback();
					return true;
				}), 1.0f);
		}
	}
	bSkipped = false;

	const FString* BucketKeyPtr = TestPathToBucketKey.Find(FullTestPath);
	if (!BucketKeyPtr)
	{
		FAutomationTestExecutionInfo ErrorInfo;
		ErrorInfo.AddError(FString::Printf(TEXT("No bucket found for test '%ls'"), *FullTestPath));
		FireAndReset(MoveTemp(ErrorInfo));
		return;
	}
	const FString BucketKey = *BucketKeyPtr;

	UModularTest* Test = TestPathToTest.FindRef(FullTestPath).Get();
	if (!Test)
	{
		FAutomationTestExecutionInfo ErrorInfo;
		ErrorInfo.AddError(FString::Printf(TEXT("Test not found for path '%ls'"), *FullTestPath));
		FireAndReset(MoveTemp(ErrorInfo));
		return;
	}

	{
		FModularTestBucket& GuardBucket = Buckets.FindChecked(BucketKey).Get();
		UModularTestSuite* GuardSuite = GuardBucket.Suite.Get();
		const EMTFTestContext Required = Test->GetRequiredContext();
		const EMTFTestContext SuiteSupported = GuardSuite
			? GuardSuite->GetSupportedContexts()
			: EMTFTestContext::None;
		const EMTFTestContext ProcessContexts = UE::MTF::GetCurrentProcessContexts();
		const EMTFTestContext Effective = SuiteSupported & ProcessContexts;

		if (!UE::MTF::IsTestApplicable(Required, SuiteSupported, ProcessContexts))
		{
			UE_LOGF(LogModularTest, Display,
				"SKIP: %ls - context-mismatch (requires %ls, suite %ls supports %ls)",
				*FullTestPath, *UE::MTF::ToString(Required),
				GuardSuite ? *GuardSuite->GetClass()->GetName() : TEXT("<none>"),
				*UE::MTF::ToString(Effective));

			FAutomationTestExecutionInfo SkipInfo;
			SkipInfo.AddEvent(FAutomationEvent(EAutomationEventType::Info,
				FString::Printf(TEXT("Skipped: requires %ls context, suite supports %ls"),
					*UE::MTF::ToString(Required), *UE::MTF::ToString(Effective))), 0, false);
			SkipInfo.bSuccessful = true;
			++NumSkipped;
			FireAndReset(MoveTemp(SkipInfo));
			return;
		}
	}

	if (!bErrorCaptureRegistered)
	{
		GLog->AddOutputDevice(ErrorCapture.Get());
		FErrorLogCapture::RegisterActive(ErrorCapture.Get());
		bErrorCaptureRegistered = true;
	}

	CurrentTestScope.Reset();
	CurrentTest.Reset(Test);
	CurrentTestScope = MakeUnique<UE::MTF::Private::FMTFCurrentTestScope>(Test);
	Test->ClearDiagnostics();
	const EAutomationTestFlags ShimFlags = UE::MTF::MakeFullFlags(Test->GetRequiredContext());
	Test->Shim = MakeUnique<FMTFAutomationShim>(FullTestPath, ShimFlags);

	UE_LOGF(LogAutomationTestStateTrace, Log, "Test is about to start. Name={%ls}", *FullTestPath);
	FAutomationTestFramework::Get().OnTestStartEvent.Broadcast(Test->Shim.Get());
	bStartBroadcast = true;

	if (TWeakObjectPtr<UModularSuiteLifecycleTest>* LifecycleEntry = TestPathToLifecycle.Find(FullTestPath))
	{
		if (UModularSuiteLifecycleTest* LifecycleTest = LifecycleEntry->Get())
		{
			ExecuteSuiteLifecycle(FullTestPath, LifecycleTest);
			return;
		}
	}

	FModularTestBucket& NewBucket = Buckets.FindChecked(BucketKey).Get();
	UModularTestSuite* NewSuite = NewBucket.Suite.Get();
	check(NewSuite);

	TStrongObjectPtr<UModularTest> StrongTest(Test);
	TWeakObjectPtr<UModularTestSuite> WeakNewSuite(NewSuite);
	CurrentSuite = WeakNewSuite;
	float PhaseTimeout = Test->GetPhaseTimeout();
	const FString BucketCompanion = NewBucket.TestCompanion;

	TSharedRef<FControlFlow> Flow = MakeShared<FControlFlow>();
	CurrentFlow = Flow;

	const bool bIsBucketSwap = (CurrentHotBucketKey != BucketKey);
	const bool bRecycleRequested = UE::MTF::IsEnvRecycleRequested(*NewSuite);
	const bool bRecycleWithinBucket = !bIsBucketSwap && !CurrentHotBucketKey.IsEmpty() && bRecycleRequested;

	// A recycle tears down and re-runs this bucket's SuiteSetup per test; once that setup has failed, keep the suite hot and skip rather than re-burn the doomed setup.
	const bool bSkipRecycledSetupForPriorFailure = bRecycleWithinBucket && SetupFailedBucketsThisRun.Contains(BucketKey);

	if ((bIsBucketSwap || bRecycleWithinBucket) && !bSkipRecycledSetupForPriorFailure)
	{
		// Clear the sticky setup-failure flag before the next setup runs.
		bSuiteSetupFailed = false;

		// Swap only: a recycle's SuiteSetup entry still carries the failure, so keep the reported flag.
		if (bIsBucketSwap)
		{
			bSetupFailureReportedViaLifecycleTest = false;
		}
		QueueSuiteTeardown(*Flow, CurrentHotBucketKey);

		// One companion per bucket, so a failed "Then" prerequisite skips it whole; the plugin-dep path is per-test.
		bool bAllWillSkip = false;
		if (bIsBucketSwap)
		{
			// Read-only pre-skip; the per-test SkipCheck records the forward-cascade when the gate fires.
			bool bUnusedSkipFromFailure = false;
			bAllWillSkip = ShouldSkipEntireBucket(NewBucket, bUnusedSkipFromFailure);
		}

		if (!bAllWillSkip)
		{
			QueueSuiteSetup(*Flow, WeakNewSuite, BucketKey);
		}
		else
		{
			UE_LOGF(LogModularTest, Display,
				"[SuiteSkip] %ls - all tests cascade-skipped; not running SetupTestSuite",
				*BucketKey);
			CurrentHotBucketKey.Empty();
		}
	}

	Flow->QueueFunction(TEXT("SkipCheck"))
		.BindLambda([this, StrongTest, WeakNewSuite, BucketCompanion, bSkipRecycledSetupForPriorFailure]()
		{
			UModularTest* Test = StrongTest.Get();
			if (!Test)
			{
				// A GC'd test object is an infrastructure anomaly, not a by-design skip.
				CurrentSkipReason = TEXT("test object destroyed before dispatch");
				bCurrentSkipFromFailure = true;
				bSkipped = true;
				return;
			}

			if (bSkipRecycledSetupForPriorFailure)
			{
				// Mirror the reset the skipped setup block does; without it the lazy report path re-reports this skip as a fail.
				bSuiteSetupFailed = false;

				bCurrentSkipFromFailure = true;
				CurrentSkipReason = TEXT("suite setup failed earlier this run");
				UE_LOGF(LogModularTest, Display, "SKIP: %ls - suite setup failed earlier this run", *Test->GetDisplayName().ToString());
				bSkipped = true;
				return;
			}

			FString Reason;
			UModularTestSuite* Suite = WeakNewSuite.Get();
			if (Suite && Suite->ShouldSkipTests())
			{
				bCurrentSkipFromFailure = Suite->IsSkipFromFailure();
				CurrentSkipReason = Suite->GetSkipReason();
				UE_LOGF(LogModularTest, Display, "SKIP: %ls - %ls",
					*Test->GetDisplayName().ToString(), *Suite->GetSkipReason());
				// A suite-level skip means the whole prerequisite did not run, so cascade to its dependents.
				// A setup failure is already in FailedCompanions, so don't also record it as a skip.
				if (!bSuiteSetupFailed)
				{
					SkippedCompanions.Add(BucketCompanion);
				}
				bSkipped = true;
				return;
			}
			if (Test->ShouldSkip(Reason))
			{
				bCurrentSkipFromFailure = false;
				CurrentSkipReason = Reason;
				UE_LOGF(LogModularTest, Display, "SKIP: %ls - %ls",
					*Test->GetDisplayName().ToString(), *Reason);
				bSkipped = true;
				return;
			}

			if (bTestDependenciesEnabled)
			{
				FString FailedDep;
				if (ShouldSkipForFailedPluginDependency(FModularTestRegistry::Get().GetPluginDependencies().Find(Test->GetPluginName()), FailedPlugins, FailedDep))
				{
					bCurrentSkipFromFailure = true;
					CurrentSkipReason = FString::Printf(TEXT("dependency '%ls' failed"), *FailedDep);
					UE_LOGF(LogModularTest, Display, "SKIP: %ls - dependency '%ls' failed", *Test->GetDisplayName().ToString(), *FailedDep);
					RecordFailedPlugin(Test->GetPluginName(), FailedPlugins);
					bSkipped = true;
					return;
				}
			}
			FString UnsatisfiedPrereqCompanion;
			bool bPrereqFailed = false;
			if (ShouldSkipForUnsatisfiedPrereq(BucketCompanion, FModularTestRegistry::Get().GetCompanionDependencies(), FailedCompanions, SkippedCompanions, UnsatisfiedPrereqCompanion, bPrereqFailed))
			{
				const TCHAR* PrereqState = bPrereqFailed ? TEXT("failed") : TEXT("did not run");
				bCurrentSkipFromFailure = bPrereqFailed;
				CurrentSkipReason = FString::Printf(TEXT("prerequisite '%ls' %ls"), *UnsatisfiedPrereqCompanion, PrereqState);
				UE_LOGF(LogModularTest, Display, "SKIP: %ls - prerequisite '%ls' %ls", *Test->GetDisplayName().ToString(), *UnsatisfiedPrereqCompanion, PrereqState);
				PrereqSkipCounts.FindOrAdd(UnsatisfiedPrereqCompanion)++;
				// This dependent did not run (it is skipping), so it cascades to its own dependents as a skip, not a failure.
				SkippedCompanions.Add(BucketCompanion);
				bSkipped = true;
				return;
			}
		});

	Flow->QueueFunction(TEXT("OnBeforeTest"))
		.BindLambda([this, StrongTest, WeakNewSuite]()
		{
			if (bSkipped)
			{
				return;
			}
			UModularTest* Test = StrongTest.Get();
			ErrorCapture->SetCurrentTest(Test);
			if (UModularTestSuite* Suite = WeakNewSuite.Get())
			{
				Suite->OnBeforeTest(Test);
			}
			if (UModularSpec* Spec = Cast<UModularSpec>(Test))
			{
				Spec->BoundSuite = WeakNewSuite;
			}
		});

	auto QueuePhase = [this, FlowCopy = Flow, StrongTest, WeakNewSuite, PhaseTimeout](
		const FString& Name,
		TFunction<void(UModularTest*, UModularTestSuite*)> Execute,
		TFunction<bool(UModularTest*)> IsComplete,
		bool bRunOnFatalFailure = false)
	{
		FlowCopy->QueueWait(Name)
			.BindLambda([this, Name, StrongTest, WeakNewSuite, PhaseTimeout, Execute = MoveTemp(Execute), IsComplete = MoveTemp(IsComplete), bRunOnFatalFailure](FControlFlowNodeRef FlowHandle)
			{
				UModularTest* Test = StrongTest.Get();
				if (bSkipped || !Test || (Test->HasFatalFailure() && !bRunOnFatalFailure))
				{
					FlowHandle->ContinueFlow();
					return;
				}

				// The body runs synchronously under Execute, so its budget is the Env deadline, not the poll window.
				double BodyBudgetSeconds = 0.0;
				if (Name == TEXT("RunTest"))
				{
					BodyBudgetSeconds = UMTFTimeoutSettings::Get()->TestTotalSeconds * UE::MTF::GetEffectiveTimeoutScale();
				}

				RecordLivePhase(Name, WeakNewSuite.Get(), BodyBudgetSeconds);

				{
					TGuardValue<bool> ReentrancyGuard(bFlowStepExecuting, true);
					Execute(Test, WeakNewSuite.Get());
				}

				RecordLivePhase(Name, WeakNewSuite.Get(), PhaseTimeout * static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()));

				PollUntilComplete(
					FlowHandle,
					[StrongTest, IsComplete]() { UModularTest* Test = StrongTest.Get(); return !Test || Test->HasFatalFailure() || IsComplete(Test); },
					PhaseTimeout,
					[StrongTest, Name]() { if (UModularTest* Test = StrongTest.Get()) { Test->AddError(FString::Printf(TEXT("%ls phase timed out"), *Name)); } });
			});
	};

	QueuePhase(TEXT("Setup"),
		[](UModularTest* Test, UModularTestSuite* Suite) { Test->Setup(Suite); },
		[](UModularTest* Test) { return Test->IsSetupComplete(); });

	QueuePhase(TEXT("RunTest"),
		[this](UModularTest* Test, UModularTestSuite* Suite)
		{
			UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
			if (Env != nullptr)
			{
				if (UE::MTF::AreTimeoutsSuppressed())
				{
					// Unstamped deadline = no per-test budget; wait sites still gate on AreTimeoutsSuppressed for FTimespan::MaxValue.
					Env->StartTest(0.0);
				}
				else
				{
					const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
					const double Scale = UE::MTF::GetEffectiveTimeoutScale();
					Env->StartTest(Settings->TestTotalSeconds * Scale);
				}
			}

			if (UModularSpec* Spec = Cast<UModularSpec>(Test))
			{
				const FString* InnerPath = FullPathToInnerSpecPath.Find(PendingTestPath);
				ensureMsgf(InnerPath != nullptr, TEXT("Spec dispatch missing InnerPath for '%ls'"), *PendingTestPath);
				Spec->RunPath(InnerPath != nullptr ? *InnerPath : FString());
			}
			else
			{
				Test->RunTest(Suite);
			}
		},
		[](UModularTest* Test) { return Test->IsTestComplete(); });

	// Framework-owned per-test reset; skipping it after a fatal failure leaks the failed test's state (pending join-in-progress, extra clients) into the next test.
	QueuePhase(TEXT("EndTest"),
		[](UModularTest* Test, UModularTestSuite* Suite)
		{
			UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
			if (Env != nullptr)
			{
				Env->EndTest();
			}
		},
		[](UModularTest* Test) { return true; },
		/*bRunOnFatalFailure=*/true);

	QueuePhase(TEXT("Teardown"),
		[](UModularTest* Test, UModularTestSuite* Suite) { Test->Teardown(Suite); },
		[](UModularTest* Test) { return Test->IsTeardownComplete(); });

	Flow->QueueFunction(TEXT("OnAfterTest"))
		.BindLambda([this, StrongTest, WeakNewSuite]()
		{
			if (!bSkipped)
			{
				if (UModularTestSuite* Suite = WeakNewSuite.Get())
				{
					Suite->OnAfterTest(StrongTest.Get());
				}
			}
			if (UModularSpec* Spec = Cast<UModularSpec>(StrongTest.Get()))
			{
				Spec->BoundSuite.Reset();
			}
			ErrorCapture->SetCurrentTest(nullptr);
		});

	// AddSP (not AddRaw) so the delegate silently no-ops if this executor is destroyed
	// before the flow completes - protects against future FControlFlow behavior changes
	// or race conditions in module-unload paths.
	Flow->OnFlowComplete().AddSP(this, &FModularTestExecutor::FinishAndReport);

	Flow->ExecuteFlow();
}

void FModularTestExecutor::Cleanup()
{
	// First statement: the teardown below pumps FTSTicker by hand, so a later removal lets the ticker re-enter against half-cleared state.
	FTSTicker::RemoveTicker(LiveTickerHandle);
	LiveTickerHandle.Reset();

	if (CurrentFlow.IsValid())
	{
		EmitCancelledEnd();
		CurrentFlow->CancelFlow();
		CurrentFlow.Reset();
	}

	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
	for (const TPair<FString, TWeakObjectPtr<UModularTest>>& Pair : TestPathToTest)
	{
		Framework.UnregisterAutomationTestTags(Pair.Key);
	}

	TeardownCurrentHotBucket();

	// A run RunTests queued that never reached its first dispatch still owes the UI its run boundary.
	const bool bCanceledBeforeFirstDispatch = bRunDispatchQueued;
	bRunDispatchQueued = false;

	if (RunNotification.IsValid())
	{
		// A run whose tally emitted at its natural end was not cancelled: its outcome is read after the synchronous
		// teardown above so a failure discovered there cannot hide behind a toast already closed green.
		if (bTallyEmitted && !bTallyFromControllerDisable)
		{
			CompleteRunNotification();
		}
		else
		{
			RunNotification.Complete(LOCTEXT("RunCanceled", "Run canceled"), /*bSuccess*/ false);
			RunNotification.Reset();
		}
	}

	if (bErrorCaptureRegistered)
	{
		GLog->RemoveOutputDevice(ErrorCapture.Get());
		FErrorLogCapture::UnregisterActive(ErrorCapture.Get());
		bErrorCaptureRegistered = false;
	}
	ErrorCapture->SetCurrentTest(nullptr);
	ErrorCapture->DiscardDeferredWindow();
	// Leave Test->Shim alive: Test outlives the executor in cancel paths, and post-dispatch
	// queries of Test->GetExecutionInfo() need a live shim. Shim is destroyed on Test GC.
	CurrentTestScope.Reset();
	CurrentTest.Reset();
	ClearLivePhase();

	// bTallyEmitted also closes a run destroyed after its summary but before the deferred final report ran; that
	// run finished its tests, so it reports its real outcome. A mid-run destruction or a tally forced by the
	// controller disabling reads cancelled. A run canceled before its first dispatch still has a start time:
	// registration seeds RunStartTime (SeedRunStartTime) before RunTests queues the dispatch.
	if ((bRunStarted || bTallyEmitted || bCanceledBeforeFirstDispatch) && !bLiveRunCompletedEmitted)
	{
		bLiveRunCompletedEmitted = true;

		const bool bNaturalEnd = bTallyEmitted && !bTallyFromControllerDisable;
		const bool bHasFailures = HasRunFailures();
		const EModularTestPhaseOutcome RunOutcome = bNaturalEnd ? (bHasFailures || DispatchedNothing() ? EModularTestPhaseOutcome::Failed : EModularTestPhaseOutcome::Completed) : EModularTestPhaseOutcome::Cancelled;

		EmitLivePhaseEvent(EModularTestPhaseEventType::RunCompleted, FString(), FString(), FString(), FString(), FPlatformTime::Seconds() - RunStartTime, RunOutcome);
	}

	// This run is closed, so a later dispatch on this executor must re-enter the run-start block instead of inheriting a cancelled run's ticker and toast.
	bRunStarted = false;
	bFinalTeardownPending = false;

	// Cleanup runs after the deferred teardown report on every ending - completion, cancel, destruction - so the run's knobs cover all its work.
	if (!bRunAbandoned)
	{
		ReleaseOwnedRunOverrides();
	}

	UnbindOnTestsComplete();
}

void FModularTestExecutor::BeginSuiteTeardown(UModularTestSuite* Suite, const FString& PluginName, const FString& BucketKey)
{
	LiveTeardownSuiteDisplayName = Suite->GetDisplayName().ToString();
	LiveTeardownPluginName = PluginName;
	LiveTeardownBucketKey = BucketKey;

	UE_LOGF(LogModularTest, Display, "[SuiteTeardown] Starting: %ls", *LiveTeardownSuiteDisplayName);
	RecordLivePhase(TEXT("SuiteTeardown"), Suite, Suite->GetPhaseTimeout() * static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()));
	EmitLivePhaseEvent(EModularTestPhaseEventType::PhaseStarted, TEXT("SuiteTeardown"), LiveTeardownPluginName, LiveTeardownBucketKey, LiveTeardownSuiteDisplayName, 0.0, EModularTestPhaseOutcome::Completed);
	Suite->TeardownTestSuite();
}

void FModularTestExecutor::TeardownCurrentHotBucket()
{
	if (CurrentHotBucketKey.IsEmpty())
	{
		return;
	}
	UModularTestSuite* Suite = Buckets.FindChecked(CurrentHotBucketKey).Get().Suite.Get();
	if (!Suite)
	{
		CurrentHotBucketKey.Empty();
		return;
	}

	const FString SuiteName = Suite->GetDisplayName().ToString();
	const FString Companion = Buckets.FindChecked(CurrentHotBucketKey).Get().TestCompanion;
	const FString PluginName = Buckets.FindChecked(CurrentHotBucketKey).Get().PluginName;
	const float SuiteTimeout = Suite->GetPhaseTimeout();
	TWeakObjectPtr<UModularTestSuite> WeakSuite(Suite);

	BeginSuiteTeardown(Suite, PluginName, CurrentHotBucketKey);

	// Wait for async teardown to actually complete. Pumping the core ticker here lets
	// deferred work (PluginHandler::DeferredGCDelegate, etc.) fire naturally - the engine
	// wires plugin-unload GC + leak detection through FTSTicker, so if we don't let it
	// tick we exit while those tickers are still pending.
	const double StartTime = FPlatformTime::Seconds();
	bool bTimedOut = false;
	while (true)
	{
		Suite = WeakSuite.Get();
		if (!Suite || Suite->IsTeardownTestSuiteComplete())
		{
			break;
		}
		if (!UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - StartTime > SuiteTimeout * UE::MTF::GetEffectiveTimeoutScale())
		{
			Suite->AddError(TEXT("Suite teardown timed out"));
			bTimedOut = true;
			break;
		}
		FTSTicker::GetCoreTicker().Tick(0.016f);
		FPlatformProcess::Sleep(0.001f);
	}

	if (bTimedOut)
	{
		UE_LOGF(LogModularTest, Warning, "[SuiteTeardown] Timed out: %ls", *SuiteName);
	}
	ReportSuiteTeardownErrors(WeakSuite.Get(), Companion, PluginName);
	CurrentHotBucketKey.Empty();
}

void FModularTestExecutor::RebuildBucketsForPassBoundary()
{
	TMap<UModularTest*, UModularTest*> OldToNew;
	OldToNew.Reserve(TestPathToTest.Num());

	for (TPair<FString, TSharedRef<FModularTestBucket>>& BucketPair : Buckets)
	{
		FModularTestBucket& Bucket = BucketPair.Value.Get();

		TArray<UModularTest*> OldTests;
		OldTests.Reserve(Bucket.Tests.Num());
		for (const TStrongObjectPtr<UModularTest>& Slot : Bucket.Tests)
		{
			OldTests.Add(Slot.Get());
		}

		FModularTestScheduler::RebuildBucket(Bucket);

		check(Bucket.Tests.Num() == OldTests.Num());
		for (int32 Index = 0; Index < OldTests.Num(); ++Index)
		{
			OldToNew.Add(OldTests[Index], Bucket.Tests[Index].Get());
		}
	}

	for (TPair<FString, TWeakObjectPtr<UModularTest>>& Pair : TestPathToTest)
	{
		UModularTest* OldTest = Pair.Value.Get();
		UModularTest* const* FreshTest = OldToNew.Find(OldTest);
		if (FreshTest && *FreshTest)
		{
			Pair.Value = TWeakObjectPtr<UModularTest>(*FreshTest);
		}
	}

	// Lifecycle tests are executor-owned; diagnostics clear per dispatch.
}

void FModularTestExecutor::QueueSuiteTeardown(FControlFlow& Flow, const FString& OldBucketKey)
{
	if (OldBucketKey.IsEmpty())
	{
		return;
	}

	// CurrentHotBucketKey is only set to keys that exist in Buckets (map is append-only).
	UModularTestSuite* OldSuite = Buckets.FindChecked(OldBucketKey).Get().Suite.Get();
	if (!OldSuite)
	{
		CurrentHotBucketKey.Empty();
		return;
	}

	const FString OldCompanion = Buckets.FindChecked(OldBucketKey).Get().TestCompanion;
	const FString OldPluginName = Buckets.FindChecked(OldBucketKey).Get().PluginName;
	TWeakObjectPtr<UModularTestSuite> WeakOldSuite(OldSuite);
	float SuiteTimeout = OldSuite->GetPhaseTimeout();
	Flow.QueueWait(TEXT("TeardownPrevSuite"))
		.BindLambda([this, WeakOldSuite, SuiteTimeout, OldPluginName, OldBucketKey](FControlFlowNodeRef FlowHandle)
		{
			if (UModularTestSuite* Suite = WeakOldSuite.Get())
			{
				TGuardValue<bool> ReentrancyGuard(bFlowStepExecuting, true);
				BeginSuiteTeardown(Suite, OldPluginName, OldBucketKey);
			}
			// Clear the hot key once teardown starts so a cancelled flow doesn't see it hot.
			CurrentHotBucketKey.Empty();
			PollUntilComplete(
				FlowHandle,
				[WeakOldSuite]() { UModularTestSuite* Suite = WeakOldSuite.Get(); return !Suite || Suite->IsTeardownTestSuiteComplete(); },
				SuiteTimeout,
				[WeakOldSuite]() { if (UModularTestSuite* Suite = WeakOldSuite.Get()) { Suite->AddError(TEXT("Suite teardown timed out")); } });
		});

	Flow.QueueFunction(TEXT("TeardownPrevSuiteComplete"))
		.BindLambda([this, WeakOldSuite, OldCompanion, OldPluginName]()
		{
			if (UModularTestSuite* Suite = WeakOldSuite.Get())
			{
				ReportSuiteTeardownErrors(Suite, OldCompanion, OldPluginName, !bTeardownCountSuppressed);
			}

			// Reap UObjects the suite leaked before the next suite starts.
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		});
}

void FModularTestExecutor::QueueSuiteSetup(FControlFlow& Flow, TWeakObjectPtr<UModularTestSuite> WeakSuite, const FString& BucketKey)
{
	UModularTestSuite* Suite = WeakSuite.Get();
	if (!Suite)
	{
		CurrentHotBucketKey = BucketKey;
		return;
	}

	Flow.QueueWait(TEXT("SetupNewSuite"))
		.BindLambda([this, WeakSuite, BucketKey](FControlFlowNodeRef FlowHandle)
		{
			bSuiteSetupGateSkipped = false;
			bLiveSuiteSetupTimedOut = false;

			// Reset here, not at swap time: a fallback teardown queued ahead still needs the prior fence.
			SuiteErrorEntriesReportedBySetup = 0;

			FString UnsatisfiedPrereq;
			bool bPrereqFailed = false;
			const FString SetupCompanion = Buckets.FindChecked(BucketKey).Get().TestCompanion;
			const FString SetupPluginName = Buckets.FindChecked(BucketKey).Get().PluginName;
			if (ShouldSkipForUnsatisfiedPrereq(SetupCompanion, FModularTestRegistry::Get().GetCompanionDependencies(), FailedCompanions, SkippedCompanions, UnsatisfiedPrereq, bPrereqFailed))
			{
				const TCHAR* PrereqState = bPrereqFailed ? TEXT("failed") : TEXT("did not run");
				UE_LOGF(LogModularTest, Display, "[SuiteSkip] %ls - prerequisite '%ls' %ls; not running SetupTestSuite", *SetupCompanion, *UnsatisfiedPrereq, PrereqState);
				bSuiteSetupGateSkipped = true;
				bSuiteSetupGateSkippedFromFailure = bPrereqFailed;
				FlowHandle->ContinueFlow();
				return;
			}

			if (UModularTestSuite* Suite = WeakSuite.Get())
			{
				UE_LOGF(LogModularTest, Display, "[SuiteSetup] Starting: %ls", *Suite->GetDisplayName().ToString());
				RecordLivePhase(TEXT("SuiteSetup"), Suite, 0.0);
				EmitLivePhaseEvent(EModularTestPhaseEventType::PhaseStarted, TEXT("SuiteSetup"), SetupPluginName, BucketKey, Suite->GetDisplayName().ToString(), 0.0, EModularTestPhaseOutcome::Completed);
				Suite->ClearDiagnostics();
				TGuardValue<bool> ReentrancyGuard(bFlowStepExecuting, true);
				Suite->SetupTestSuite();
			}
			// Commit the hot key once setup starts so a cancelled poll still tears down.
			CurrentHotBucketKey = BucketKey;

			// Query timeout AFTER SetupTestSuite so the backend cost multiplier reflects the live Env.
			UModularTestSuite* SuiteNow = WeakSuite.Get();
			const float SuiteTimeout = SuiteNow != nullptr ? SuiteNow->GetPhaseTimeout() : 0.0f;
			SetLivePhaseBudget(SuiteTimeout * static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()));

			const double ScaledSuiteTimeout = SuiteTimeout * UE::MTF::GetEffectiveTimeoutScale();
			const double CompanionWaitSeconds = UMTFTimeoutSettings::Get()->CompanionRetrySeconds * UE::MTF::GetEffectiveTimeoutScale();
			TSharedRef<double> PollStartSeconds = MakeShared<double>(FPlatformTime::Seconds());
			TSharedRef<double> CompanionWaitStartSeconds = MakeShared<double>(0.0);

			PollUntilComplete(
				FlowHandle,
				// Companions are waited on AFTER setup, never inside it: a worker can only resolve them once
				// preconditions that suite setup itself drives have been met.
				[WeakSuite, PollStartSeconds, CompanionWaitStartSeconds, CompanionWaitSeconds, ScaledSuiteTimeout]()
				{
					UModularTestSuite* Suite = WeakSuite.Get();
					if (Suite == nullptr)
					{
						return true;
					}

					if (*CompanionWaitStartSeconds == 0.0)
					{
						if (!Suite->IsSetupTestSuiteComplete())
						{
							return false;
						}

						// Only wait when the phase budget can absorb the whole wait, so this gate can never be what times a suite out.
						// Suppressed timeouts have no budget to protect, so the wait is neither cut short nor bounded there.
						if (!UE::MTF::AreTimeoutsSuppressed() && ScaledSuiteTimeout - (FPlatformTime::Seconds() - *PollStartSeconds) <= CompanionWaitSeconds)
						{
							return true;
						}

						*CompanionWaitStartSeconds = FPlatformTime::Seconds();
					}

					if (!Suite->AreWorkerCompanionsPending())
					{
						return true;
					}

					// Dispatching costs only the tests from a companion still mounting; holding the suite costs all of them.
					return !UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - *CompanionWaitStartSeconds >= CompanionWaitSeconds;
				},
				SuiteTimeout,
				[WeakSuite, WeakSelf = AsWeak()]()
				{
					if (TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin())
					{
						Self->bLiveSuiteSetupTimedOut = true;
					}

					if (UModularTestSuite* Suite = WeakSuite.Get())
					{
						Suite->AddError(TEXT("Suite setup timed out"));
					}
				});
		});

	Flow.QueueFunction(TEXT("SetupNewSuiteComplete"))
		.BindLambda([this, WeakSuite, BucketKey]()
		{
			UModularTestSuite* Suite = WeakSuite.Get();

			// Neither a gated skip nor a collected suite stamped a start, so the prior phase's stamp is not ours to measure from.
			const bool bSetupPhaseWasEntered = !bSuiteSetupGateSkipped && Suite != nullptr;
			const double SetupDurationSeconds = bSetupPhaseWasEntered ? FPlatformTime::Seconds() - LivePhaseStartSeconds : 0.0;

			// Only a suite that reached SetupTestSuite has errors worth reading.
			if (bSetupPhaseWasEntered)
			{
				const FString SuiteName = Suite->GetDisplayName().ToString();
				if (Suite->HasErrors())
				{
					UE_LOGF(LogModularTest, Error, "[SuiteSetup] FAIL: %ls", *SuiteName);
					for (const FAutomationExecutionEntry& Entry : Suite->GetExecutionInfo().GetEntries())
					{
						if (Entry.Event.Type == EAutomationEventType::Error)
						{
							UE_LOGF(LogModularTest, Error, "[MTF-SuiteLifecycle-FAIL] %ls.Setup: %ls",
								*SuiteName, *Entry.Event.Message);
						}
					}
					// Keyed off this flag, not Suite->HasErrors(), so a stray AddError isn't read as setup failure.
					bSuiteSetupFailed = true;
					SetupFailedBucketsThisRun.Add(BucketKey);
					Suite->SetShouldSkipTests(true, TEXT("Suite setup failed"), /*bFromFailure=*/true);
				}
				else if (Suite->ShouldSkipTests())
				{
					UE_LOGF(LogModularTest, Display, "[SuiteSetup] Skipped: %ls - %ls", *SuiteName, *Suite->GetSkipReason());
				}
				else
				{
					// A prior residency of this bucket may have failed setup and marked it; a clean setup clears that so its tests are not skipped as stale.
					SetupFailedBucketsThisRun.Remove(BucketKey);

					UWorld* TestWorld = Suite->GetTestWorld();
					const TCHAR* TypeStr = TestWorld ? LexToString(TestWorld->WorldType) : TEXT("None");
					UE_LOGF(LogModularTest, Display, "[SuiteSetup] Complete: %ls World=0x%p Type=%ls", *SuiteName, TestWorld, TypeStr);
				}
			}

			EmitLivePhaseEvent(
				EModularTestPhaseEventType::PhaseCompleted, TEXT("SuiteSetup"), Buckets.FindChecked(BucketKey).Get().PluginName, BucketKey,
				Suite != nullptr ? Suite->GetDisplayName().ToString() : FString(), SetupDurationSeconds,
				UE::MTF::MapSuiteSetupOutcome(bSuiteSetupGateSkipped, bLiveSuiteSetupTimedOut, Suite != nullptr && Suite->HasErrors(), Suite != nullptr && Suite->ShouldSkipTests()));
		});
}

void FModularTestExecutor::ReportSuiteTeardownErrors(UModularTestSuite* Suite, const FString& Companion, const FString& PluginName, bool bCountAsUnreportedTeardownFailure)
{
	// Reads the suite's own errors only; a teardown TEST_ASSERT routes to the active test, so use AddError to survive here.

	// Skip entries below the fence: already failed the SuiteSetup entry, don't double-fail the bucket.
	const TArray<FAutomationExecutionEntry>* SuiteEntries = Suite ? &Suite->GetExecutionInfo().GetEntries() : nullptr;

	bool bHasErrorsBeyondFence = false;
	if (SuiteEntries)
	{
		for (int32 EntryIndex = SuiteErrorEntriesReportedBySetup; EntryIndex < SuiteEntries->Num(); ++EntryIndex)
		{
			if ((*SuiteEntries)[EntryIndex].Event.Type == EAutomationEventType::Error)
			{
				bHasErrorsBeyondFence = true;
				break;
			}
		}
	}

	const double TeardownDurationSeconds = FPlatformTime::Seconds() - LivePhaseStartSeconds;

	if (!Suite || !bHasErrorsBeyondFence)
	{
		if (Suite)
		{
			UE_LOGF(LogModularTest, Display, "[SuiteTeardown] Complete: %ls", *Suite->GetDisplayName().ToString());
		}

		EmitLivePhaseEvent(EModularTestPhaseEventType::PhaseCompleted, TEXT("SuiteTeardown"), LiveTeardownPluginName, LiveTeardownBucketKey, LiveTeardownSuiteDisplayName, TeardownDurationSeconds, EModularTestPhaseOutcome::Completed);

		// The teardown is over; leaving it stamped would have the heartbeat report a finished phase across the GC that follows.
		ClearLivePhase();
		return;
	}

	const FString SuiteName = Suite->GetDisplayName().ToString();
	UE_LOGF(LogModularTest, Error, "[SuiteTeardown] FAIL: %ls", *SuiteName);
	for (int32 EntryIndex = SuiteErrorEntriesReportedBySetup; EntryIndex < SuiteEntries->Num(); ++EntryIndex)
	{
		const FAutomationExecutionEntry& Entry = (*SuiteEntries)[EntryIndex];
		if (Entry.Event.Type != EAutomationEventType::Error)
		{
			continue;
		}

		UE_LOGF(LogModularTest, Error, "[MTF-SuiteLifecycle-FAIL] %ls.Teardown: %ls",
			*SuiteName, *Entry.Event.Message);
		if (bCountAsUnreportedTeardownFailure)
		{
			SuiteTeardownFailureSummary.Add(FString::Printf(TEXT("%ls: %ls"), *SuiteName, *Entry.Event.Message));
		}
	}
	// Counted here only when no dispatched SuiteTeardown row owns the failure; that row reports it as a suite phase
	// instead. Both routes fail the run, and the summary keeps them in separate fields so neither is double-counted.
	if (bCountAsUnreportedTeardownFailure)
	{
		++NumSuiteTeardownFailed;
	}

	// Teardown failure cascades like a test failure: a prerequisite that leaks on teardown can poison dependents.
	RecordPrereqSuiteFailure(Companion, PluginName, bTestDependenciesEnabled, FailedCompanions, FailedPlugins);

	EmitLivePhaseEvent(EModularTestPhaseEventType::PhaseCompleted, TEXT("SuiteTeardown"), LiveTeardownPluginName, LiveTeardownBucketKey, LiveTeardownSuiteDisplayName, TeardownDurationSeconds, EModularTestPhaseOutcome::Failed);

	ClearLivePhase();
}

void FModularTestExecutor::FireAndReset(FAutomationTestExecutionInfo&& Info)
{
	FString PathCopy = MoveTemp(PendingTestPath);
	FOnExecutorTestComplete CompleteCopy = MoveTemp(PendingOnComplete);
	// Test->Shim stays alive - next ExecuteTest replaces it. Nulling here would race
	// with FErrorLogCapture's background-thread AddError.
	CurrentTestScope.Reset();
	CurrentTest.Reset();
	ErrorCapture->SetCurrentTest(nullptr);
	CurrentFlow.Reset();
	bTeardownCountSuppressed = false;

	// The 1 Hz ticker drops completions between fires; ahead of ClearLivePhase so the toast keeps phase-elapsed.
	bLiveStatusCacheValid = false;
	TickLiveFeedback();

	ClearLivePhase();
	LiveCurrentTestPath.Reset();
	CompleteCopy.ExecuteIfBound(PathCopy, Info);
}

void FModularTestExecutor::EmitEndAndReport(FAutomationTestExecutionInfo&& Info)
{
	UModularTest* Test = CurrentTest.Get();
	if (Test && Test->Shim && bStartBroadcast)
	{
		// Detach capture so late log errors stop targeting a finished test; the shim's reporting lock serializes any already in flight.
		ErrorCapture->SetCurrentTest(nullptr);
		Test->Shim->FinalizeForReporting(Info);
		FAutomationTestFramework::Get().OnTestEndEvent.Broadcast(Test->Shim.Get());
		UE_LOGF(LogAutomationTestStateTrace, Log, "Test has stopped execution. Name={%ls}", *Test->Shim->GetTestName());
		bStartBroadcast = false;
	}
	FireAndReset(MoveTemp(Info));
}

void FModularTestExecutor::EmitCancelledEnd()
{
	if (!bStartBroadcast)
	{
		return;
	}
	UModularTest* Test = CurrentTest.Get();
	if (Test && Test->Shim)
	{
		ErrorCapture->SetCurrentTest(nullptr);
		Test->Shim->DrainPendingCapturedRecords();
		const double Duration = FPlatformTime::Seconds() - TestStartTime;
		Test->Shim->FinalizeForReporting(false, Duration);
		FAutomationTestFramework::Get().OnTestEndEvent.Broadcast(Test->Shim.Get());
		UE_LOGF(LogAutomationTestStateTrace, Log, "Test has stopped execution. Name={%ls}", *Test->Shim->GetTestName());
	}
	bStartBroadcast = false;
}

void FModularTestExecutor::FinishAndReport()
{
	// OnAfterTest already detached on the natural path; re-detaching keeps the report build independent of flow-node ordering.
	ErrorCapture->SetCurrentTest(nullptr);

	FAutomationTestExecutionInfo Info;
	Info.Duration = FPlatformTime::Seconds() - TestStartTime;

	if (bSkipped)
	{
		UModularTest* SkipTest = CurrentTest.Get();
		const FString SkipTestName = SkipTest ? SkipTest->GetDisplayName().ToString() : FString(TEXT("<unknown>"));

		// Lazy setup-failure path: rewrite each suite error as a named Fail entry. If a SuiteSetup entry already reported it, fall through to skip so NumFailed isn't double-counted.
		UModularTestSuite* Suite = CurrentSuite.Get();
		if (bSuiteSetupFailed && !bSetupFailureReportedViaLifecycleTest && Suite)
		{
			const FString SuiteName = Suite->GetDisplayName().ToString();
			for (const FAutomationExecutionEntry& Entry : Suite->GetExecutionInfo().GetEntries())
			{
				if (Entry.Event.Type == EAutomationEventType::Error)
				{
					FAutomationEvent Rewritten = Entry.Event;
					Rewritten.Message = FString::Printf(TEXT("[Suite setup failure: %ls] %ls"),
						*SuiteName, *Entry.Event.Message);
					Info.AddEvent(Rewritten, 0, false);
				}
			}
			Info.bSuccessful = false;
			++NumFailed;
			if (const TSharedRef<FModularTestBucket>* HotBucket = Buckets.Find(CurrentHotBucketKey))
			{
				RecordPrereqSuiteFailure((*HotBucket)->TestCompanion, (*HotBucket)->PluginName, bTestDependenciesEnabled, FailedCompanions, FailedPlugins);
			}
			LogModularTestResult(SkipTestName, TEXT("fail"), Info.Duration);
			EmitEndAndReport(MoveTemp(Info));
			return;
		}

		++NumSkipped;
		Info.bSuccessful = true;
		const FString SkipMessage = CurrentSkipReason.IsEmpty() ? FString(TEXT("Skipped")) : FString::Printf(TEXT("Skipped: %ls"), *CurrentSkipReason);
		Info.AddEvent(FAutomationEvent(bCurrentSkipFromFailure ? EAutomationEventType::Warning : EAutomationEventType::Info, SkipMessage), 0, false);
		LogModularTestResult(SkipTestName, TEXT("skip"), Info.Duration);
		EmitEndAndReport(MoveTemp(Info));
		return;
	}

	UModularTest* Test = CurrentTest.Get();
	check(Test); // OnFlowComplete only fires on natural completion; CurrentTest is still live.

	Test->Shim->DrainPendingCapturedRecords();

	const FString TestName = Test->GetDisplayName().ToString();
	const bool bHadErrors = Test->HasErrors();
	const bool bHasUnexpected = Test->HasUnexpectedErrors();
	const bool bMetExpected = Test->HasMetExpectedErrors();
	const bool bIsXFail = Test->IsExpectedFailure();

	TArray<FAutomationExecutionEntry> TestEntries;
	Test->Shim->CopyEntriesForReport(TestEntries);

	// For tests that pass despite having error entries (XFAIL or matched expected errors),
	// downgrade errors to info so FAutomation's ReportsHaveErrors() doesn't trigger non-zero exit code.
	const bool bSuccessWithErrors = (bIsXFail && bHadErrors) || (!bIsXFail && bHadErrors && !bHasUnexpected && bMetExpected);
	for (const FAutomationExecutionEntry& Entry : TestEntries)
	{
		if (bSuccessWithErrors && Entry.Event.Type == EAutomationEventType::Error)
		{
			FAutomationEvent DowngradedEvent = Entry.Event;
			DowngradedEvent.Type = EAutomationEventType::Info;
			DowngradedEvent.Message = FString::Printf(TEXT("XFAIL: %ls"), *Entry.Event.Message);
			Info.AddEvent(DowngradedEvent, 0, false);
		}
		else
		{
			Info.AddEvent(Entry.Event, 0, false);
		}
	}

	if (ShouldReportMidRunSkip(Test->IsSkipRequested(), bHasUnexpected, bMetExpected))
	{
		++NumSkipped;
		Info.bSuccessful = true;
		const FString SkipMessage = Test->GetSkipReason().IsEmpty() ? FString(TEXT("Skipped")) : FString::Printf(TEXT("Skipped: %ls"), *Test->GetSkipReason());
		Info.AddEvent(FAutomationEvent(EAutomationEventType::Info, SkipMessage), 0, false);
		LogModularTestResult(TestName, TEXT("skip"), Info.Duration);
		EmitEndAndReport(MoveTemp(Info));
		return;
	}

	if (bIsXFail)
	{
		Info.bSuccessful = bHadErrors;
	}
	else
	{
		Info.bSuccessful = !bHasUnexpected && bMetExpected;
	}

	const TCHAR* Outcome = TEXT("pass");

	// Counter bump. XFAIL/XPASS/WARN emit a log line (FAutomation doesn't know their semantics);
	// plain pass/fail are silent here because FAutomation already emits "Test Completed. Result={...}".
	if (bIsXFail && bHadErrors)
	{
		UE_LOGF(LogModularTest, Display, "PASS: %ls (XFAIL)", *TestName);
		++NumXFail;
		Outcome = TEXT("xfail");
	}
	else if (bIsXFail && !bHadErrors)
	{
		const FString XPassMessage = FString::Printf(TEXT("XPASS: %ls passed but was marked as expected failure"), *TestName);
		UE_LOGF(LogModularTest, Error, "%ls", *XPassMessage);
		Info.AddEvent(FAutomationEvent(EAutomationEventType::Error, XPassMessage), 0, false);
		++NumXPass;
		Outcome = TEXT("xpass");
	}
	else if (bHasUnexpected || !bMetExpected)
	{
		++NumFailed;
		Outcome = TEXT("fail");
	}
	else if (Info.GetWarningTotal() > 0)
	{
		UE_LOGF(LogModularTest, Display, "WARN: %ls passed with %d warnings", *TestName, Info.GetWarningTotal());
		++NumWarn;
		Outcome = TEXT("warn");
	}
	else
	{
		++NumPassed;
	}

	const TSharedRef<FModularTestBucket>* HotBucket = Buckets.Find(CurrentHotBucketKey);
	const FString HotBucketCompanion = HotBucket ? (*HotBucket)->TestCompanion : FString();

	if (bTestDependenciesEnabled && !Info.bSuccessful)
	{
		RecordFailedPlugin(Test->GetPluginName(), FailedPlugins);
	}

	if (!Info.bSuccessful && HotBucket)
	{
		FailedCompanions.Add(HotBucketCompanion);
	}

	LogModularTestResult(TestName, Outcome, Info.Duration);
	EmitEndAndReport(MoveTemp(Info));
}

void FModularTestExecutor::ExecuteSuiteLifecycle(const FString& FullTestPath, UModularSuiteLifecycleTest* LifecycleTest)
{
	const FString BucketKey = LifecycleTest->GetBucketKey();
	FModularTestBucket& Bucket = Buckets.FindChecked(BucketKey).Get();
	UModularTestSuite* Suite = Bucket.Suite.Get();
	check(Suite);

	CurrentLifecycleTest = LifecycleTest;
	CurrentSuite = Suite;
	bSuiteSetupGateSkipped = false;
	bSuiteSetupGateSkippedFromFailure = false;
	bTeardownCountSuppressed = false;

	// Suite phases run with no current test on the capture; the window buffers their errors and
	// FinishAndReportSuiteLifecycle replays them only if the phase fails, so ambient noise cannot fail a green phase.
	ErrorCapture->BeginDeferredWindow(!Suite->ShouldFailOnIgnoreListedErrors());

	TSharedRef<FControlFlow> Flow = MakeShared<FControlFlow>();
	CurrentFlow = Flow;

	if (LifecycleTest->GetLifecyclePhase() == EModularSuiteLifecyclePhase::SuiteSetup)
	{
		const bool bIsBucketSwap = (CurrentHotBucketKey != BucketKey);

		if (bIsBucketSwap)
		{
			bSuiteSetupFailed = false;
			bSetupFailureReportedViaLifecycleTest = false;

			// Fallback: prior bucket's SuiteTeardown entry never dispatched; tear it down here, counter stays live.
			QueueSuiteTeardown(*Flow, CurrentHotBucketKey);

			bool bBucketSkipFromFailure = false;
			if (!ShouldSkipEntireBucket(Bucket, bBucketSkipFromFailure))
			{
				QueueSuiteSetup(*Flow, TWeakObjectPtr<UModularTestSuite>(Suite), BucketKey);
			}
			else
			{
				UE_LOGF(LogModularTest, Display, "[SuiteSkip] %ls - all tests cascade-skipped; not running SetupTestSuite", *BucketKey);
				bSuiteSetupGateSkipped = true;
				bSuiteSetupGateSkippedFromFailure = bBucketSkipFromFailure;
				CurrentHotBucketKey.Empty();
			}
		}
	}
	else
	{
		bLifecycleTeardownWasHot = (CurrentHotBucketKey == BucketKey);
		if (bLifecycleTeardownWasHot)
		{
			bTeardownCountSuppressed = true;
			QueueSuiteTeardown(*Flow, CurrentHotBucketKey);
		}
		else if (!CurrentHotBucketKey.IsEmpty())
		{
			UE_LOGF(LogModularTest, Warning, "[Executor] SuiteTeardown '%ls' dispatched while a different bucket ('%ls') is hot; skipping.", *FullTestPath, *CurrentHotBucketKey);
		}
	}

	Flow->OnFlowComplete().AddSP(this, &FModularTestExecutor::FinishAndReportSuiteLifecycle);
	Flow->ExecuteFlow();
}

// Replays the records the window buffered for a failed suite phase, skipping any that restate an
// entry already on the report (the phase's own failure summary and the backend reason it embeds).
static void AppendDeferredRecordsToInfo(FAutomationTestExecutionInfo& Info, const TArray<FMTFDeferredLogRecord>& DeferredRecords, int32 DroppedCount)
{
	for (const FMTFDeferredLogRecord& Record : DeferredRecords)
	{
		bool bAlreadyReported = false;

		for (const FAutomationExecutionEntry& Entry : Info.GetEntries())
		{
			if (Entry.Event.Message.IsEmpty())
			{
				continue;
			}

			if (Entry.Event.Message.Contains(Record.Message) || Record.Message.Contains(Entry.Event.Message))
			{
				bAlreadyReported = true;
				break;
			}
		}

		if (bAlreadyReported)
		{
			continue;
		}

		// Drop the self-tag for MTF's own category (redundant here); keep it for every other category so the report still says which subsystem raised it.
#if NO_LOGGING
		const bool bSkipsCategoryPrefix = Record.Category.IsNone();
#else
		const bool bSkipsCategoryPrefix = Record.Category.IsNone() || Record.Category == LogModularTest.GetCategoryName();
#endif
		const FString RecordText = bSkipsCategoryPrefix ? Record.Message : FString::Printf(TEXT("[%ls] %ls"), *Record.Category.ToString(), *Record.Message);

		Info.AddEvent(FAutomationEvent(EAutomationEventType::Error, RecordText), 0, false);
	}

	if (DroppedCount > 0)
	{
		Info.AddEvent(FAutomationEvent(EAutomationEventType::Error, FString::Printf(TEXT("(%d earlier error-level log entries during the suite phase not shown)"), DroppedCount)), 0, false);
	}
}

void FModularTestExecutor::AccumulateLifecycleOutcome(int32 PriorFailed)
{
	++NumLifecycleOutcomes;
	NumLifecycleFailed += NumFailed - PriorFailed;
}

void FModularTestExecutor::FinishAndReportSuiteLifecycle()
{
	// Every branch below moves one of the shared outcome buckets; diffing the failure bucket attributes the phase
	// without duplicating the branch logic, so a new failing branch cannot escape the lifecycle tally.
	const int32 PriorFailed = NumFailed;
	const int32 PriorSkipped = NumSkipped;

	FAutomationTestExecutionInfo Info;
	Info.Duration = FPlatformTime::Seconds() - TestStartTime;

	int32 DeferredDroppedCount = 0;
	TArray<FMTFDeferredLogRecord> DeferredRecords = ErrorCapture->DrainDeferredWindow(DeferredDroppedCount);

	UModularSuiteLifecycleTest* LifecycleTest = CurrentLifecycleTest.Get();
	UModularTestSuite* Suite = CurrentSuite.Get();
	CurrentLifecycleTest.Reset();

	if (!LifecycleTest || !Suite)
	{
		Info.AddError(TEXT("Suite lifecycle dispatch lost its test or suite object"));
		Info.bSuccessful = false;
		++NumFailed;
		AccumulateLifecycleOutcome(PriorFailed);
		EmitEndAndReport(MoveTemp(Info));
		return;
	}

	const FString SuiteName = Suite->GetDisplayName().ToString();

	// Entries captured during the suite phase attribute to this entry, not the suite object.
	const bool bCapturedErrors = LifecycleTest->HasErrors();
	for (const FAutomationExecutionEntry& Entry : LifecycleTest->GetExecutionInfo().GetEntries())
	{
		Info.AddEvent(Entry.Event, 0, false);
	}

	if (LifecycleTest->GetLifecyclePhase() == EModularSuiteLifecyclePhase::SuiteSetup)
	{
		if (bSuiteSetupGateSkipped)
		{
			Info.bSuccessful = true;
			Info.AddEvent(FAutomationEvent(bSuiteSetupGateSkippedFromFailure ? EAutomationEventType::Warning : EAutomationEventType::Info, FString::Printf(TEXT("Skipped: prerequisite for '%ls' unsatisfied"), *SuiteName)), 0, false);
			++NumSkipped;
		}
		else if (bSuiteSetupFailed || bCapturedErrors)
		{
			// Setup failed (AddError or captured assertion); the bucket's tests skip and dependents cascade.
			if (bSuiteSetupFailed)
			{
				for (const FAutomationExecutionEntry& Entry : Suite->GetExecutionInfo().GetEntries())
				{
					if (Entry.Event.Type == EAutomationEventType::Error)
					{
						Info.AddEvent(Entry.Event, 0, false);
					}
				}
			}
			else
			{
				Suite->SetShouldSkipTests(true, TEXT("Suite setup assertion failed"), /*bFromFailure=*/true);
				bSuiteSetupFailed = true;
			}

			AppendDeferredRecordsToInfo(Info, DeferredRecords, DeferredDroppedCount);

			Info.bSuccessful = false;
			++NumFailed;
			bSetupFailureReportedViaLifecycleTest = true;
			SetupFailedBucketsThisRun.Add(LifecycleTest->GetBucketKey());
			SuiteErrorEntriesReportedBySetup = Suite->GetExecutionInfo().GetEntries().Num();

			// CurrentHotBucketKey is the failing bucket here.
			if (const TSharedRef<FModularTestBucket>* HotBucket = Buckets.Find(CurrentHotBucketKey))
			{
				RecordPrereqSuiteFailure((*HotBucket)->TestCompanion, (*HotBucket)->PluginName, bTestDependenciesEnabled, FailedCompanions, FailedPlugins);
			}
		}
		else if (Suite->ShouldSkipTests())
		{
			Info.bSuccessful = true;
			Info.AddEvent(FAutomationEvent(Suite->IsSkipFromFailure() ? EAutomationEventType::Warning : EAutomationEventType::Info, FString::Printf(TEXT("Skipped: %ls"), *Suite->GetSkipReason())), 0, false);
			++NumSkipped;
		}
		else
		{
			SetupFailedBucketsThisRun.Remove(LifecycleTest->GetBucketKey());
			Info.bSuccessful = true;

			// Suite phases run with the capture detached, so no downgrade record can land on a lifecycle node.
			++NumPassed;
		}
	}
	else
	{
		if (!bLifecycleTeardownWasHot)
		{
			Info.bSuccessful = true;
			Info.AddEvent(FAutomationEvent(EAutomationEventType::Info, FString::Printf(TEXT("Skipped: suite '%ls' was not set up"), *SuiteName)), 0, false);
			++NumSkipped;
		}
		else
		{
			const TArray<FAutomationExecutionEntry>& SuiteEntries = Suite->GetExecutionInfo().GetEntries();

			bool bSuiteErrorsBeyondFence = false;
			for (int32 EntryIndex = SuiteErrorEntriesReportedBySetup; EntryIndex < SuiteEntries.Num(); ++EntryIndex)
			{
				if (SuiteEntries[EntryIndex].Event.Type == EAutomationEventType::Error)
				{
					Info.AddEvent(SuiteEntries[EntryIndex].Event, 0, false);
					bSuiteErrorsBeyondFence = true;
				}
			}

			if (bSuiteErrorsBeyondFence || bCapturedErrors)
			{
				AppendDeferredRecordsToInfo(Info, DeferredRecords, DeferredDroppedCount);

				Info.bSuccessful = false;
				++NumFailed;

				// A teardown assertion lands on this entry, not the suite, so cascade to dependents here.
				if (bCapturedErrors && !bSuiteErrorsBeyondFence)
				{
					if (const TSharedRef<FModularTestBucket>* TeardownBucket = Buckets.Find(LifecycleTest->GetBucketKey()))
					{
						RecordPrereqSuiteFailure((*TeardownBucket)->TestCompanion, (*TeardownBucket)->PluginName, bTestDependenciesEnabled, FailedCompanions, FailedPlugins);
					}
				}
			}
			else
			{
				Info.bSuccessful = true;
				++NumPassed;
			}
		}
		bLifecycleTeardownWasHot = false;
	}

	AccumulateLifecycleOutcome(PriorFailed);

	// A skipped phase reports bSuccessful, so the outcome reads the bucket that moved rather than the success flag.
	const TCHAR* PhaseOutcome = TEXT("pass");
	if (NumFailed > PriorFailed)
	{
		PhaseOutcome = TEXT("fail");
	}
	else if (NumSkipped > PriorSkipped)
	{
		PhaseOutcome = TEXT("skip");
	}

	const TCHAR* PhaseName = LifecycleTest->GetLifecyclePhase() == EModularSuiteLifecyclePhase::SuiteSetup ? TEXT("SuiteSetup") : TEXT("SuiteTeardown");
	LogModularSuitePhaseResult(SuiteName, PhaseName, PhaseOutcome, Info.Duration);

	EmitEndAndReport(MoveTemp(Info));
}

void FModularTestExecutor::HandleOnTestsComplete()
{
	if (bTallyEmitted)
	{
		return;
	}
	bTallyEmitted = true;
	bRunStarted = false;

	// A run that completes with zero dispatches never reaches the run-start block that normally clears this.
	bRunDispatchQueued = false;
	DispatchedPathsThisPass.Reset();
	LastExclusionSignature.Reset();

	// Emit summary inline so external shutdown (e.g. -ExecCmds Quit) cannot preempt OnEndFrame and lose it. Inline [MTF-SuiteLifecycle-FAIL] log already surfaces each teardown failure.
	const double SummaryElapsedSeconds = FPlatformTime::Seconds() - RunStartTime;
	// Suite phases are dispatched work that runs, takes time and can fail, so they count alongside tests.
	const int32 SummaryNumTotal = NumPassed + NumWarn + NumFailed + NumSkipped + NumXFail + NumXPass;

	// A teardown failure routes to the dispatched phase row when one owns it and to the fallback counter otherwise,
	// so the phase figure sums both routes to stay the same number however the run happened to dispatch.
	const int32 SummaryNumSuitePhaseFailed = NumLifecycleFailed + NumSuiteTeardownFailed;
	SuitePhaseFailedAtSummary = SummaryNumSuitePhaseFailed;

	// Field order is a scraped contract; append only. total/passed/failed/skipped include suite phases, and
	// suite-phases breaks that share out; suite-teardown-failed failures landed on no row, so total excludes them.
	UE_LOGF(LogModularTest, Display,
		"[ModularTestSummary] %d total, %d passed, %d failed, %d skipped, %d xfail, %d xpass, %d suite-teardown-failed, %d warn (%.1fs), %d suite-phases, %d suite-phase-failed, %d discovery-failed",
		SummaryNumTotal, NumPassed, NumFailed, NumSkipped, NumXFail, NumXPass, NumSuiteTeardownFailed, NumWarn, SummaryElapsedSeconds, NumLifecycleOutcomes, SummaryNumSuitePhaseFailed, DiscoveryFailedCompanions.Num());

	// Structured mirror of the aggregate summary for machine consumers.
	UE_LOGFMT(LogModularTest, Display,
		"MTF run summary (schema {SchemaVersion}): {Total} total, {Passed} passed, {Failed} failed, {Skipped} skipped, {XFail} xfail, {XPass} xpass, {SuiteTeardownFailed} suite-teardown-failed, {Warn} warn, {SuitePhases} suite-phases, {SuitePhaseFailed} suite-phase-failed in {ElapsedSeconds}s, {DiscoveryFailed} discovery-failed",
		("SchemaVersion", MTFResultsSchemaVersion),
		("Total", SummaryNumTotal),
		("Passed", NumPassed),
		("Failed", NumFailed),
		("Skipped", NumSkipped),
		("XFail", NumXFail),
		("XPass", NumXPass),
		("SuiteTeardownFailed", NumSuiteTeardownFailed),
		("Warn", NumWarn),
		("SuitePhases", NumLifecycleOutcomes),
		("SuitePhaseFailed", SummaryNumSuitePhaseFailed),
		("ElapsedSeconds", SummaryElapsedSeconds),
		("DiscoveryFailed", DiscoveryFailedCompanions.Num()));

	for (const TPair<FString, int32>& PrereqSkip : PrereqSkipCounts)
	{
		UE_LOGF(LogModularTest, Display, "[ModularTestSummary] %d skipped due to unsatisfied prerequisite '%ls'", PrereqSkip.Value, *PrereqSkip.Key);
		UE_LOGFMT(LogModularTest, Display, "MTF run summary prereq-skip: {Count} skipped due to unsatisfied prerequisite {Prerequisite}",
			("SchemaVersion", MTFResultsSchemaVersion),
			("Count", PrereqSkip.Value),
			("Prerequisite", PrereqSkip.Key));
	}

	// The final suite teardown still runs after this point; the toast stays open and closes at the run boundary.
	bFinalTeardownPending = true;

	// One-shot ticker; re-entering OnEndFrame here can UAF when a co-subscriber's Add reallocs the invocation list mid-broadcast on a busy client.
	TWeakPtr<FModularTestExecutor> WeakSelf = AsWeak();
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda(
			[WeakSelf](float DeltaTime) -> bool
			{
				if (TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin())
				{
					Self->FinalizeTeardownAndExit();
				}
				return false;
			}));
}

void FModularTestExecutor::FinalizeTeardownAndExit()
{
	if (CurrentHotBucketKey.IsEmpty())
	{
		EmitFinalReportAndExit();
		return;
	}

	UModularTestSuite* Suite = Buckets.FindChecked(CurrentHotBucketKey).Get().Suite.Get();
	if (!Suite)
	{
		CurrentHotBucketKey.Empty();
		EmitFinalReportAndExit();
		return;
	}

	const FString SuiteName = Suite->GetDisplayName().ToString();
	const FString PluginName = Buckets.FindChecked(CurrentHotBucketKey).Get().PluginName;
	const float SuiteTimeout = Suite->GetPhaseTimeout();
	TWeakObjectPtr<UModularTestSuite> WeakSuite(Suite);

	BeginSuiteTeardown(Suite, PluginName, CurrentHotBucketKey);

	TWeakPtr<FModularTestExecutor> WeakSelf = AsWeak();
	PollUntilComplete(
		[WeakSuite]()
		{
			UModularTestSuite* Suite = WeakSuite.Get();

			return !Suite || Suite->IsTeardownTestSuiteComplete();
		},
		SuiteTimeout,
		[WeakSuite, SuiteName]()
		{
			if (UModularTestSuite* Suite = WeakSuite.Get())
			{
				Suite->AddError(TEXT("Suite teardown timed out"));
			}
			UE_LOGF(LogModularTest, Warning, "[SuiteTeardown] Timed out: %ls", *SuiteName);
		},
		[WeakSelf, WeakSuite]()
		{
			TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			// End-of-run teardown: no dependents remain, so don't feed the cascade set.
			Self->ReportSuiteTeardownErrors(WeakSuite.Get(), FString(), FString());
			Self->CurrentHotBucketKey.Empty();

			Self->EmitFinalReportAndExit();
		});
}

void FModularTestExecutor::CompleteRunNotification()
{
	// Formatted at close so every outcome the success flag reads - late teardown failures and xpass included -
	// shows in the text, not just the color.
	const int32 SuitePhaseFailed = NumLifecycleFailed + NumSuiteTeardownFailed;
	const bool bRunSucceeded = !HasRunFailures();

	// RunTests hands over its toast before the first dispatch, so a run the controller ends without dispatching anything
	// reaches here too; a green all-zero tally would read as a pass.
	if (DispatchedNothing())
	{
		RunNotification.Complete(LOCTEXT("RunNoTests", "No tests were run"), /*bSuccess*/ false);
		RunNotification.Reset();
		return;
	}

	const FText XPassText = NumXPass > 0 ? FText::Format(LOCTEXT("RunCompleteXPassSegment", ", {0} xpass"), NumXPass) : FText::GetEmpty();
	const FText PhaseFailedText = SuitePhaseFailed > 0 ? FText::Format(LOCTEXT("RunCompletePhaseFailedSegment", ", {0} suite phases failed"), SuitePhaseFailed) : FText::GetEmpty();
	const FText DiscoveryFailedText = DiscoveryFailedCompanions.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("RunCompleteDiscoveryFailedSegment", ", {0} companions failed discovery"), DiscoveryFailedCompanions.Num());
	const FText ElapsedText = FText::FromString(FString::Printf(TEXT("%.1f"), FPlatformTime::Seconds() - RunStartTime));
	const FText CompletionText = FText::Format(LOCTEXT("RunComplete", "{0} passed, {1} warn, {2} failed, {3} skipped{4}{5}{7} ({6}s)"), NumPassed, NumWarn, NumFailed, NumSkipped, XPassText, PhaseFailedText, ElapsedText, DiscoveryFailedText);

	RunNotification.Complete(CompletionText, bRunSucceeded);
	RunNotification.Reset();
}

void FModularTestExecutor::EmitFinalReportAndExit()
{
	// A dispatch racing this deferred close re-enters the run-start block first and clears bTallyEmitted; the new
	// run then owns the live ticker, the toast and the RunCompleted boundary, so the stale close backs out whole.
	if (!bTallyEmitted || bRunAbandoned)
	{
		return;
	}

	// The deferred suite teardown above ran under the run's knobs, and the executor outlives the run for re-dispatch.
	ReleaseOwnedRunOverrides();

	FTSTicker::RemoveTicker(LiveTickerHandle);
	LiveTickerHandle.Reset();

	if (SuiteTeardownFailureSummary.Num() > 0)
	{
		UE_LOGF(LogModularTest, Error, "[MTF-SuiteLifecycle-FAIL-SUMMARY] %d suite teardown failure(s):", SuiteTeardownFailureSummary.Num());
		for (const FString& Line : SuiteTeardownFailureSummary)
		{
			UE_LOGF(LogModularTest, Error, "[MTF-SuiteLifecycle-FAIL-SUMMARY]   %ls", *Line);
		}
	}

	// This teardown runs after the aggregate summary printed, so a failure discovered here would otherwise be absent
	// from the scraped line entirely. The run outcome below already accounts for it.
	const int32 LateSuitePhaseFailed = (NumLifecycleFailed + NumSuiteTeardownFailed) - SuitePhaseFailedAtSummary;
	if (LateSuitePhaseFailed > 0)
	{
		UE_LOGF(LogModularTest, Error, "[ModularTestSummary] %d additional suite-phase-failed discovered during final teardown", LateSuitePhaseFailed);
		UE_LOGFMT(LogModularTest, Error, "MTF run summary correction: {LateSuitePhaseFailed} additional suite-phase failures discovered during final teardown",
			("SchemaVersion", MTFResultsSchemaVersion),
			("LateSuitePhaseFailed", LateSuitePhaseFailed));
	}

	const bool bHasFailures = HasRunFailures();

	// The run ends here, so the progress surface retires here: the final teardown above is the last work it covers.
	bFinalTeardownPending = false;

	// A dispatch racing the deferred close re-enters the run-start block first; that path clears bTallyEmitted,
	// so this close cannot retire the new run's fresh notification with the old run's outcome.
	if (RunNotification.IsValid() && bTallyEmitted)
	{
		// A tally the controller-disable fallback forced is an abort snapshot, so its counters cannot claim completion.
		if (bTallyFromControllerDisable)
		{
			RunNotification.Complete(LOCTEXT("RunCanceled", "Run canceled"), /*bSuccess*/ false);
			RunNotification.Reset();
		}
		else
		{
			CompleteRunNotification();
		}
	}

	if (!bLiveRunCompletedEmitted)
	{
		bLiveRunCompletedEmitted = true;

		const EModularTestPhaseOutcome RunOutcome = bTallyFromControllerDisable ? EModularTestPhaseOutcome::Cancelled : (bHasFailures || DispatchedNothing() ? EModularTestPhaseOutcome::Failed : EModularTestPhaseOutcome::Completed);

		EmitLivePhaseEvent(EModularTestPhaseEventType::RunCompleted, FString(), FString(), FString(), FString(), FPlatformTime::Seconds() - RunStartTime, RunOutcome);
	}

	const TCHAR* Cmdline = FCommandLine::Get();
	const bool bUnattendedOrCommandlet = FParse::Param(Cmdline, TEXT("Unattended")) || IsRunningCommandlet();

	FString IgnoredRunValue;
	const bool bBootRunInvocation = FParse::Value(Cmdline, TEXT("ModularTest.Run="), IgnoredRunValue)
		|| FParse::Param(Cmdline, TEXT("ModularTest.RunAll"));

	if (bUnattendedOrCommandlet && bBootRunInvocation)
	{
		if (bHasFailures && !GIsCriticalError)
		{
			UE_LOGF(LogModularTest, Display, "[Executor] Setting GIsCriticalError due to test failures (will cause non-zero exit code).");
			GIsCriticalError = true;
		}

		const uint8 ExitCode = GIsCriticalError ? 1 : 0;
		UE_LOGF(LogModularTest, Display, "[Executor] Requesting engine exit with code %u.", ExitCode);
		FPlatformMisc::RequestExitWithStatus(true, ExitCode);
	}
}

void FModularTestExecutor::OnRunDispatchQueued(UE::MTF::FMTFProgressScope&& RunProgressScope)
{
	RunNotification = MoveTemp(RunProgressScope);
	bRunDispatchQueued = true;
}

bool FModularTestExecutor::IsRunDispatchQueued() const
{
	return bRunDispatchQueued;
}

bool FModularTestExecutor::DispatchedNothing() const
{
	return CompletedPassCount == 0 && DispatchedPathsThisRun.IsEmpty();
}

void FModularTestExecutor::AbandonRun()
{
	const bool bNaturalEnd = bTallyEmitted && !bTallyFromControllerDisable;

	if (RunNotification.IsValid())
	{
		if (bNaturalEnd)
		{
			CompleteRunNotification();
		}
		else
		{
			RunNotification.Complete(LOCTEXT("RunCanceled", "Run canceled"), /*bSuccess*/ false);
			RunNotification.Reset();
		}
	}

	if ((bRunStarted || bRunDispatchQueued || bTallyEmitted) && !bLiveRunCompletedEmitted)
	{
		bLiveRunCompletedEmitted = true;
		const EModularTestPhaseOutcome RunOutcome = bNaturalEnd ? (HasRunFailures() || DispatchedNothing() ? EModularTestPhaseOutcome::Failed : EModularTestPhaseOutcome::Completed) : EModularTestPhaseOutcome::Cancelled;
		EmitLivePhaseEvent(EModularTestPhaseEventType::RunCompleted, FString(), FString(), FString(), FString(), FPlatformTime::Seconds() - RunStartTime, RunOutcome);
	}

	bRunDispatchQueued = false;
	bRunAbandoned = true;

	// The replacing registration releases a replaced run's leftovers itself, so the hold is no longer this executor's to release.
	bOwnsRunOverrides = false;

	FTSTicker::RemoveTicker(LiveTickerHandle);
	LiveTickerHandle.Reset();
}

void FModularTestExecutor::AdoptRunOverrides()
{
	bOwnsRunOverrides = true;
}

void FModularTestExecutor::ReleaseOwnedRunOverrides()
{
	if (bOwnsRunOverrides)
	{
		// Cleared before the call: releasing may synchronously run Python that re-enters the executor.
		bOwnsRunOverrides = false;
		UE::MTF::ReleaseAppliedRunOverrides();
	}
}

bool FModularTestExecutor::IsRunStarted() const
{
	return bRunStarted;
}

bool FModularTestExecutor::IsRunActive() const
{
	return bRunStarted && !bTallyEmitted;
}

void FModularTestExecutor::SeedRunStartTime(double Now)
{
	if (!bRunStartTimeSet)
	{
		bRunStartTimeSet = true;
		RunStartTime = Now;
	}
}

void FModularTestExecutor::CancelCurrentRun()
{
	Cleanup();
}

void FModularTestExecutor::ListLoadedTests() const
{
	TArray<FString> SortedPaths;
	SortedPaths.Reserve(TestPathToTest.Num());
	for (const TPair<FString, TWeakObjectPtr<UModularTest>>& Pair : TestPathToTest)
	{
		SortedPaths.Add(Pair.Key);
	}
	SortedPaths.Sort();

	UE_LOGF(LogModularTest, Display, "[ListLoadedTests] %d test(s) registered", SortedPaths.Num());

	for (const FString& Path : SortedPaths)
	{
		const FString* InnerSpecPath = FullPathToInnerSpecPath.Find(Path);
		if (InnerSpecPath != nullptr)
		{
			UE_LOGF(LogModularTest, Display, "[ListLoadedTests]   %ls (Spec inner: %ls)", *Path, **InnerSpecPath);
		}
		else
		{
			UE_LOGF(LogModularTest, Display, "[ListLoadedTests]   %ls", *Path);
		}
	}
}

void FModularTestExecutor::BindOnTestsComplete()
{
	if (OnTestsCompleteHandle.IsValid())
	{
		return;
	}
	IAutomationControllerModule& Module = FModuleManager::LoadModuleChecked<IAutomationControllerModule>("AutomationController");
	IAutomationControllerManagerRef Controller = Module.GetAutomationController();
	TWeakPtr<FModularTestExecutor> WeakSelf = SharedThis(this);
	OnTestsCompleteHandle = Controller->OnTestsComplete().AddLambda([WeakSelf]()
	{
		if (TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin())
		{
			Self->HandleOnTestsComplete();
		}
	});

	// Fallback path. OnTestsComplete won't fire if the controller disables itself mid-run (e.g. GameInstanceLostTimerSeconds trips); this drives teardown so the run can't hang forever.
	OnTestsAvailableHandle = Controller->OnTestsAvailable().AddLambda([WeakSelf](EAutomationControllerModuleState::Type NewState)
	{
		if (NewState != EAutomationControllerModuleState::Disabled)
		{
			return;
		}

		if (TSharedPtr<FModularTestExecutor> Self = WeakSelf.Pin())
		{
			// An emitted tally has nothing left to force, and a disable can land pre-dispatch (zero matched paths),
			// so this gates on the tally rather than the dispatch: a post-run disable must not arm a stale cancel.
			if (Self->bTallyEmitted)
			{
				return;
			}

			UE_LOGF(LogModularTest, Warning, "[Executor] FAutomation controller transitioned to Disabled mid-run; firing HandleOnTestsComplete fallback so the run can reach teardown.");

			// The tally this forces is an abort snapshot, not a natural end; the run close paths read the flag to report Cancelled.
			Self->bTallyFromControllerDisable = true;
			Self->HandleOnTestsComplete();
		}
	});
}

void FModularTestExecutor::UnbindOnTestsComplete()
{
	if (!OnTestsCompleteHandle.IsValid() && !OnTestsAvailableHandle.IsValid())
	{
		return;
	}

	IAutomationControllerModule* Module = FModuleManager::GetModulePtr<IAutomationControllerModule>("AutomationController");
	if (Module)
	{
		IAutomationControllerManagerRef Controller = Module->GetAutomationController();
		if (OnTestsCompleteHandle.IsValid())
		{
			Controller->OnTestsComplete().Remove(OnTestsCompleteHandle);
		}
		if (OnTestsAvailableHandle.IsValid())
		{
			Controller->OnTestsAvailable().Remove(OnTestsAvailableHandle);
		}
	}

	OnTestsCompleteHandle.Reset();
	OnTestsAvailableHandle.Reset();
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
