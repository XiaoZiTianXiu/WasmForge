// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerAsyncEvaluation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Sequencer::Tests
{
/** A capture buffer standing in for the one a tool host installs on the call's context. */
TStrongObjectPtr<UTransBuffer> MakeCaptureBuffer()
{
	TStrongObjectPtr<UTransBuffer> Buffer(NewObject<UTransBuffer>(GetTransientPackage()));
	Buffer->Initialize(1 * 1024 * 1024);
	return Buffer;
}

bool IsCapturingInto(const TStrongObjectPtr<UTransBuffer>& Buffer)
{
	return GEditor && GEditor->Trans == static_cast<UTransactor*>(Buffer.Get());
}

struct FEvaluationState
{
	TStrongObjectPtr<UAsyncFunctionResultVoid> Completed{NewObject<UAsyncFunctionResultVoid>()};
	TStrongObjectPtr<UAsyncFunctionResultVoid> Canceled{NewObject<UAsyncFunctionResultVoid>()};
	TStrongObjectPtr<UAsyncFunctionResultVoid> Expired{NewObject<UAsyncFunctionResultVoid>()};
	TStrongObjectPtr<UTransBuffer> CompletedBuffer = MakeCaptureBuffer();
	TStrongObjectPtr<UTransBuffer> CanceledBuffer = MakeCaptureBuffer();
	int32 CompletionCount = 0;
	int32 CancellationCount = 0;
	int32 ExpirationCount = 0;
	bool bCompletedInsideStep = false;
	bool bStepClosedBeforeCompletion = false;
	bool bAbortedInsideStep = false;
	uint64 CompletionFrame = 0;
	uint64 StartFrame = GFrameCounter;
	double Deadline = FPlatformTime::Seconds() + 5.0;
};

class FCheckEvaluation final : public IAutomationLatentCommand
{
public:
	FCheckEvaluation(FAutomationTestBase* InTest, TSharedRef<FEvaluationState> InState)
		: Test(InTest), State(MoveTemp(InState))
	{
	}

	virtual bool Update() override
	{
		if (FPlatformTime::Seconds() >= State->Deadline)
		{
			Test->AddError(TEXT("Native evaluation callbacks did not finish within five seconds."));
			return true;
		}
		if (!State->Completed->bIsComplete || !State->Canceled->bIsComplete || !State->Expired->bIsComplete
			|| GFrameCounter <= State->CompletionFrame + 2)
		{
			return false;
		}
		Test->TestEqual(TEXT("Completion callback runs once"), State->CompletionCount, 1);
		Test->TestEqual(TEXT("Canceled operation aborts once"), State->CancellationCount, 1);
		Test->TestEqual(TEXT("Expired operation aborts once"), State->ExpirationCount, 1);
		Test->TestTrue(TEXT("Completion follows a later world tick"), State->CompletionFrame > State->StartFrame);
		Test->TestTrue(TEXT("Completed operation has no error"), State->Completed->Error.IsEmpty());
		Test->TestTrue(TEXT("Cancellation returns an error"), State->Canceled->Error.Contains(TEXT("canceled")));
		Test->TestTrue(TEXT("Expiration returns an error"), State->Expired->Error.Contains(TEXT("timeout")));
		Test->TestTrue(TEXT("Completion edits run inside the call's capture step"), State->bCompletedInsideStep);
		Test->TestTrue(TEXT("The capture step ends before the result completes"), State->bStepClosedBeforeCompletion);
		Test->TestTrue(TEXT("Abort cleanup runs inside the call's capture step"), State->bAbortedInsideStep);
		Test->TestFalse(TEXT("No capture step is left open after completion"), IsCapturingInto(State->CompletedBuffer));
		Test->TestFalse(TEXT("No capture step is left open after an abort"), IsCapturingInto(State->CanceledBuffer));
		return true;
	}

private:
	FAutomationTestBase* Test;
	TSharedRef<FEvaluationState> State;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequencerAsyncEvaluationTests,
	"AI.Sequencer.AsyncEvaluation.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSequencerAsyncEvaluationTests::RunTest(const FString& Parameters)
{
	using namespace UE::Sequencer;
	if (!TestNotNull(TEXT("The editor is available"), GEditor))
	{
		return false;
	}

	TSharedRef<Tests::FEvaluationState> State = MakeShared<Tests::FEvaluationState>();

	UE::AsyncFunctionResult::FAsyncFunctionResultContext CompletedContext;
	CompletedContext.CaptureBuffer = State->CompletedBuffer.Get();
	State->Completed->SetToolCallContext(MoveTemp(CompletedContext));
	AfterWorldTick(State->Completed.Get(), [State]() -> FAsyncCompletion
	{
		++State->CompletionCount;
		State->CompletionFrame = GFrameCounter;
		State->bCompletedInsideStep = Tests::IsCapturingInto(State->CompletedBuffer);
		return [State]()
		{
			State->bStepClosedBeforeCompletion = !Tests::IsCapturingInto(State->CompletedBuffer);
			State->Completed->SetCompleted();
		};
	});

	UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
	UE::AsyncFunctionResult::FAsyncFunctionResultContext CanceledContext;
	CanceledContext.CancellationToken = Source;
	CanceledContext.CaptureBuffer = State->CanceledBuffer.Get();
	State->Canceled->SetToolCallContext(MoveTemp(CanceledContext));
	AfterWorldTick(State->Canceled.Get(), [State]() -> FAsyncCompletion
	{
		return [State]()
		{
			State->Canceled->SetCompleted();
		};
	}, [State]()
	{
		++State->CancellationCount;
		State->bAbortedInsideStep = Tests::IsCapturingInto(State->CanceledBuffer);
	});
	Source->Cancel();

	AfterWorldTick(State->Expired.Get(), [State]() -> FAsyncCompletion
	{
		return [State]()
		{
			State->Expired->SetCompleted();
		};
	}, [State]()
	{
		++State->ExpirationCount;
	}, 1e-9);
	TestFalse(TEXT("Normal evaluation is initially pending"), State->Completed->bIsComplete);

	// Invalid timeouts fail synchronously, still giving the abort callback its cleanup.
	for (const double InvalidTimeout : { 0.0, -1.0 })
	{
		TStrongObjectPtr<UAsyncFunctionResultVoid> Rejected(NewObject<UAsyncFunctionResultVoid>());
		TSharedRef<int32> RejectedCompletions = MakeShared<int32>(0);
		TSharedRef<int32> RejectedAborts = MakeShared<int32>(0);
		UAsyncFunctionResultVoid* RejectedResult = Rejected.Get();
		AfterWorldTick(RejectedResult, [RejectedCompletions, RejectedResult]() -> FAsyncCompletion
		{
			++*RejectedCompletions;
			return [RejectedResult]()
			{
				RejectedResult->SetCompleted();
			};
		}, [RejectedAborts]()
		{
			++*RejectedAborts;
		}, InvalidTimeout);
		TestTrue(TEXT("An invalid timeout completes the result immediately"), Rejected->bIsComplete);
		TestTrue(TEXT("An invalid timeout reports the timeout requirement"), Rejected->Error.Contains(TEXT("positive timeout")));
		TestEqual(TEXT("An invalid timeout never runs the completion callback"), *RejectedCompletions, 0);
		TestEqual(TEXT("An invalid timeout runs the abort callback once"), *RejectedAborts, 1);
	}

	TStrongObjectPtr<UAsyncFunctionResultVoid> Convenience(NewObject<UAsyncFunctionResultVoid>());
	CompleteAfterWorldTick(Convenience.Get(), 0.0);
	TestTrue(TEXT("CompleteAfterWorldTick applies the same timeout validation"), Convenience->Error.Contains(TEXT("positive timeout")));

	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<Tests::FCheckEvaluation>(this, State));
	return true;
}

namespace UE::Sequencer::Tests
{
struct FSlowTickState
{
	TStrongObjectPtr<UAsyncFunctionResultVoid> Result{NewObject<UAsyncFunctionResultVoid>()};
	FDelegateHandle WorldTickHandle;
	bool bStalledTick = false;
	/** Whether the awaited world tick began before the evaluation deadline, which is what the scenario needs. */
	bool bTickBeganBeforeDeadline = false;
	bool bCompletedRan = false;
	uint64 StartFrame = GFrameCounter;
	double EvaluationDeadline = 0.0;
	double Deadline = FPlatformTime::Seconds() + 10.0;
};

class FCheckSlowTick final : public IAutomationLatentCommand
{
public:
	FCheckSlowTick(FAutomationTestBase* InTest, TSharedRef<FSlowTickState> InState)
		: Test(InTest), State(MoveTemp(InState))
	{
	}

	virtual bool Update() override
	{
		const bool bTimedOut = FPlatformTime::Seconds() >= State->Deadline;
		if (!bTimedOut && !State->Result->bIsComplete)
		{
			return false;
		}
		FWorldDelegates::OnWorldTickStart.Remove(State->WorldTickHandle);
		Test->TestFalse(TEXT("The wait finishes within ten seconds"), bTimedOut);
		Test->TestTrue(TEXT("The awaited world tick ran"), State->bStalledTick);
		if (!State->bTickBeganBeforeDeadline)
		{
			// The editor was too slow to start the next frame before the deadline, so the wait correctly timed out
			// before any world tick began; the rule under test was not exercised.
			Test->AddWarning(TEXT("The next world tick started after the evaluation deadline; the slow-tick case was not exercised."));
			return true;
		}
		Test->TestTrue(TEXT("A world tick that outlasts the timeout still runs the completion"), State->bCompletedRan);
		Test->TestTrue(TEXT("A world tick that outlasts the timeout completes without an error"), State->Result->Error.IsEmpty());
		return true;
	}

private:
	FAutomationTestBase* Test;
	TSharedRef<FSlowTickState> State;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequencerAsyncEvaluationSlowTickTests,
	"AI.Sequencer.AsyncEvaluation.SlowWorldTick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSequencerAsyncEvaluationSlowTickTests::RunTest(const FString& Parameters)
{
	using namespace UE::Sequencer;
	TSharedRef<Tests::FSlowTickState> State = MakeShared<Tests::FSlowTickState>();
	// The awaited world tick, the first in a frame after this call, runs until the deadline has definitely passed,
	// as a heavy first evaluation or a compile stall would, so the deadline expires inside that tick whatever the
	// machine speed.
	constexpr double TimeoutSeconds = 2.0;
	State->EvaluationDeadline = FPlatformTime::Seconds() + TimeoutSeconds;
	State->WorldTickHandle = FWorldDelegates::OnWorldTickStart.AddLambda([State](UWorld*, ELevelTick, float)
	{
		if (!State->bStalledTick && GFrameCounter > State->StartFrame)
		{
			State->bStalledTick = true;
			State->bTickBeganBeforeDeadline = FPlatformTime::Seconds() < State->EvaluationDeadline;
			while (FPlatformTime::Seconds() <= State->EvaluationDeadline + 0.05)
			{
				FPlatformProcess::Sleep(0.01f);
			}
		}
	});
	AfterWorldTick(State->Result.Get(), [State]() -> FAsyncCompletion
	{
		State->bCompletedRan = true;
		return [State]()
		{
			State->Result->SetCompleted();
		};
	}, {}, TimeoutSeconds);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<Tests::FCheckSlowTick>(this, State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequencerAsyncEvaluationModuleShutdownTests,
	"AI.Sequencer.AsyncEvaluation.ModuleShutdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSequencerAsyncEvaluationModuleShutdownTests::RunTest(const FString& Parameters)
{
	using namespace UE::Sequencer;
	TStrongObjectPtr<UAsyncFunctionResultVoid> Result(NewObject<UAsyncFunctionResultVoid>());
	TSharedRef<int32> Completions = MakeShared<int32>(0);
	TSharedRef<int32> Aborts = MakeShared<int32>(0);
	UAsyncFunctionResultVoid* PendingResult = Result.Get();
	AfterWorldTick(PendingResult, [Completions, PendingResult]() -> FAsyncCompletion
	{
		++*Completions;
		return [PendingResult]()
		{
			PendingResult->SetCompleted();
		};
	}, [Aborts]()
	{
		++*Aborts;
	});
	TestFalse(TEXT("The wait is pending before shutdown"), Result->bIsComplete);

	AbortPendingEvaluations();
	TestTrue(TEXT("Module shutdown fails a pending wait"), Result->bIsComplete && Result->Error.Contains(TEXT("module shut down")));
	TestEqual(TEXT("Module shutdown runs the abort cleanup once"), *Aborts, 1);
	TestEqual(TEXT("Module shutdown never runs the completion"), *Completions, 0);

	AbortPendingEvaluations();
	TestEqual(TEXT("A finished wait is no longer pending"), *Aborts, 1);
	return true;
}

#endif
