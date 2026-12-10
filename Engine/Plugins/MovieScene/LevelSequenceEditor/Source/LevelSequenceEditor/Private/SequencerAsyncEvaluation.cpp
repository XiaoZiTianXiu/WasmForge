// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerAsyncEvaluation.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/CoreDelegates.h"
#include "Containers/Array.h"
#include "Misc/ScopeExit.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Sequencer
{
namespace Private
{
/** Runs Work inside the result's capture step, ending the step before returning. */
template<typename WorkT>
auto RunInCaptureStep(UAsyncFunctionResult* Result, WorkT&& Work)
{
	const bool bCaptureStep = Result->GetToolCallContext() && Result->BeginCaptureStep();
	ON_SCOPE_EXIT
	{
		if (bCaptureStep)
		{
			Result->EndCaptureStep();
		}
	};
	return Work();
}

/** Runs the abort callback inside the capture step, then fails the result once the step has ended. */
void AbortResult(UAsyncFunctionResult* Result, TUniqueFunction<void()>& OnAborted, const FString& Reason)
{
	RunInCaptureStep(Result, [&OnAborted]()
	{
		if (OnAborted)
		{
			OnAborted();
		}
	});
	if (!Result->bIsComplete)
	{
		Result->SetError(Reason);
	}
}

class FDeferredEvaluation;

/** Waits that still have delegates registered, so the module can abort them before its code goes away. */
TArray<TWeakPtr<FDeferredEvaluation>>& GetPendingEvaluations()
{
	static TArray<TWeakPtr<FDeferredEvaluation>> PendingEvaluations;
	return PendingEvaluations;
}

class FDeferredEvaluation : public TSharedFromThis<FDeferredEvaluation>
{
public:
	FDeferredEvaluation(
		UAsyncFunctionResult* InResult,
		TUniqueFunction<FAsyncCompletion()>&& InCompleted,
		TUniqueFunction<void()>&& InAborted,
		double TimeoutSeconds)
		: Result(InResult)
		, OnCompleted(MoveTemp(InCompleted))
		, OnAborted(MoveTemp(InAborted))
		, StartFrame(GFrameCounter)
		, Deadline(FPlatformTime::Seconds() + TimeoutSeconds)
	{
	}

	void Start()
	{
		TSharedRef<FDeferredEvaluation> Self = AsShared();
		PostTickHandle = FSlateApplication::Get().OnPostTick().AddLambda([Self](float DeltaSeconds)
		{
			Self->PostTick();
		});
		BeginFrameHandle = FCoreDelegates::OnBeginFrame.AddLambda([Self]()
		{
			Self->CheckPending();
		});
		ExitHandle = FCoreDelegates::OnEnginePreExit.AddLambda([Self]()
		{
			Self->Abort(TEXT("The editor is shutting down before evaluation completed."));
		});
		GetPendingEvaluations().Add(Self);
	}

	void Abort(const FString& Reason)
	{
		// Removing the delegates releases their references to this object.
		TSharedRef<FDeferredEvaluation> KeepAlive = AsShared();
		if (bFinished)
		{
			return;
		}
		bFinished = true;
		RemoveCallbacks();
		AbortResult(Result.Get(), OnAborted, Reason);
	}

private:
	void RemoveCallbacks()
	{
		GetPendingEvaluations().RemoveAll([this](const TWeakPtr<FDeferredEvaluation>& Pending)
		{
			const TSharedPtr<FDeferredEvaluation> PinnedPending = Pending.Pin();
			return !PinnedPending || PinnedPending.Get() == this;
		});
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().OnPostTick().Remove(PostTickHandle);
		}
		FCoreDelegates::OnBeginFrame.Remove(BeginFrameHandle);
		FCoreDelegates::OnEnginePreExit.Remove(ExitHandle);
	}

	/** Aborts on cancellation, or on the deadline unless the awaited world tick has already completed. */
	bool CheckPending(bool bWorldTickCompleted = false)
	{
		if (bFinished)
		{
			return false;
		}
		if (Result->bIsComplete || Result->IsCanceled())
		{
			Abort(TEXT("Sequencer evaluation was canceled."));
			return false;
		}
		if (!bWorldTickCompleted && FPlatformTime::Seconds() >= Deadline)
		{
			Abort(TEXT("The editor did not complete a world tick before the evaluation timeout."));
			return false;
		}
		return true;
	}

	void PostTick()
	{
		TSharedRef<FDeferredEvaluation> KeepAlive = AsShared();
		// A later frame's Slate post-tick follows a complete world tick after the mutation, however long that
		// tick took, so the deadline no longer applies once it has run.
		const bool bWorldTickCompleted = GFrameCounter > StartFrame;
		if (!CheckPending(bWorldTickCompleted) || !bWorldTickCompleted)
		{
			return;
		}
		bFinished = true;
		RemoveCallbacks();
		FAsyncCompletion Completion = RunInCaptureStep(Result.Get(), [this]()
		{
			return OnCompleted();
		});
		if (ensureMsgf(Completion, TEXT("AfterWorldTick callbacks must return a completion.")))
		{
			Completion();
		}
		else if (!Result->bIsComplete)
		{
			Result->SetError(TEXT("Sequencer evaluation finished without producing a result."));
		}
	}

	TStrongObjectPtr<UAsyncFunctionResult> Result;
	TUniqueFunction<FAsyncCompletion()> OnCompleted;
	TUniqueFunction<void()> OnAborted;
	uint64 StartFrame;
	double Deadline;
	bool bFinished = false;
	FDelegateHandle PostTickHandle;
	FDelegateHandle BeginFrameHandle;
	FDelegateHandle ExitHandle;
};
}

void AfterWorldTick(
	UAsyncFunctionResult* Result,
	TUniqueFunction<FAsyncCompletion()>&& OnCompleted,
	TUniqueFunction<void()>&& OnAborted,
	double TimeoutSeconds)
{
	check(IsInGameThread());
	check(Result);
	if (!FSlateApplication::IsInitialized() || !FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds <= 0.0)
	{
		Private::AbortResult(Result, OnAborted, TEXT("Waiting for evaluation requires a running Slate application and a positive timeout."));
		return;
	}
	MakeShared<Private::FDeferredEvaluation>(Result, MoveTemp(OnCompleted), MoveTemp(OnAborted), TimeoutSeconds)->Start();
}

void AbortPendingEvaluations()
{
	check(IsInGameThread());
	const TArray<TWeakPtr<Private::FDeferredEvaluation>> Pending = Private::GetPendingEvaluations();
	for (const TWeakPtr<Private::FDeferredEvaluation>& WeakEvaluation : Pending)
	{
		if (const TSharedPtr<Private::FDeferredEvaluation> Evaluation = WeakEvaluation.Pin())
		{
			Evaluation->Abort(TEXT("The Level Sequence Editor module shut down before evaluation completed."));
		}
	}
}

void CompleteAfterWorldTick(UAsyncFunctionResultVoid* Result, double TimeoutSeconds)
{
	AfterWorldTick(Result, [Result]() -> FAsyncCompletion
	{
		return [Result]()
		{
			Result->SetCompleted();
		};
	}, {}, TimeoutSeconds);
}
}
