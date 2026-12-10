// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantToolCallScheduler.h"

#include "Containers/Set.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"

#include "AIAssistantLog.h"

namespace UE::AIAssistant
{
	namespace
	{
		// The transition table. Anything absent here is rejected.
		bool IsLegalTransition(EToolCallState From, EToolCallState To)
		{
			switch (From)
			{
				case EToolCallState::Pending:
					return To == EToolCallState::Running
						|| To == EToolCallState::Canceled
						|| To == EToolCallState::Skipped;
				case EToolCallState::Running:
					return To == EToolCallState::Backgrounded
						|| To == EToolCallState::Completed
						|| To == EToolCallState::Canceling;
				case EToolCallState::Backgrounded:
					return To == EToolCallState::Completed
						|| To == EToolCallState::Canceling;
				case EToolCallState::Canceling:
					return To == EToolCallState::Completed
						|| To == EToolCallState::Canceled;
				default:
					return false;
			}
		}

		// A cancelled call does not poison its round: cancelling one call is meant to
		// leave its siblings alone.
		bool HasFailed(const FToolCallRecord& Record)
		{
			if (Record.State == EToolCallState::Skipped)
			{
				return true;
			}
			// A tool that honors its token reports the stop as an error like any other, so
			// the state it settles in cannot tell the two apart. The tripped token can.
			if (Record.CancellationSource.IsSet()
				&& (*Record.CancellationSource)->IsCanceled())
			{
				return false;
			}
			return Record.State == EToolCallState::Completed
				&& Record.Result.IsSet()
				&& Record.Result->HasError();
		}

		// Indexed by EToolCallState. Skipped must remain the last enumerator so the
		// static_assert makes a new state a compile error rather than a silent gap in the log.
		constexpr const TCHAR* GToolCallStateNames[] = {
			TEXT("Pending"),
			TEXT("Running"),
			TEXT("Backgrounded"),
			TEXT("Canceling"),
			TEXT("Completed"),
			TEXT("Canceled"),
			TEXT("Skipped"),
		};
		static_assert(
			UE_ARRAY_COUNT(GToolCallStateNames) == static_cast<int32>(EToolCallState::Skipped) + 1,
			"GToolCallStateNames must have one entry per EToolCallState value, in declaration order.");
	}

	bool IsTerminalToolCallState(EToolCallState State)
	{
		return State == EToolCallState::Completed
			|| State == EToolCallState::Canceled
			|| State == EToolCallState::Skipped;
	}

	const TCHAR* LexToString(EToolCallState State)
	{
		return GToolCallStateNames[static_cast<int32>(State)];
	}

	FToolCallScheduler::FToolCallScheduler(TNotNull<IToolCallSink*> InSink) :
		Sink(InSink)
	{
	}

	FToolCallScheduler::~FToolCallScheduler()
	{
		for (const TPair<FName, FToolCallRecord>& Pair : Records)
		{
			UE_CLOGF(!Pair.Value.bAnswered, LogAIAssistant, Warning,
				"Tool call '%ls' was still unanswered when its scheduler was destroyed; "
				"the owner should Drain() first",
				*Pair.Key.ToString());
		}
	}

	void FToolCallScheduler::EnqueueRound(
		FName RoundId, FName ConversationId, TArray<FToolCallContent>&& Calls)
	{
		DispatchOrder.Reserve(DispatchOrder.Num() + Calls.Num());
		Records.Reserve(Records.Num() + Calls.Num());

		for (FToolCallContent& Call : Calls)
		{
			if (!Call.ToolCallId.IsSet())
			{
				UE_LOGF(LogAIAssistant, Warning,
					"Tool call '%ls' has no id and cannot be answered; not scheduling it",
					*Call.Name);
				continue;
			}
			const FName ToolCallId(*Call.ToolCallId);
			if (Records.Contains(ToolCallId))
			{
				UE_LOGF(LogAIAssistant, Verbose,
					"Tool call '%ls' is already scheduled; ignoring the duplicate",
					**Call.ToolCallId);
				continue;
			}

			// Calls was moved in, so its strings are harvested rather than copied.
			FToolCallRecord Record;
			Record.ToolCallId = ToolCallId;
			Record.ConversationId = ConversationId;
			Record.RoundId = RoundId;
			Record.ToolName = MoveTemp(Call.Name);
			Record.ArgumentsRawJson = MoveTemp(Call.ArgumentsRawJson);
			DispatchOrder.Add(ToolCallId);
			Records.Add(ToolCallId, MoveTemp(Record));
		}
		Pump();
	}

	void FToolCallScheduler::NotifyToolSettled(
		FName ToolCallId, TValueOrError<FString, FString> Result)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record)
		{
			UE_LOGF(LogAIAssistant, Verbose,
				"Tool call '%ls' settled but is no longer scheduled; ignoring it",
				*ToolCallId.ToString());
			return;
		}

		const bool bAlreadyAnswered = Record->bAnswered;
		if (!Transition(*Record, EToolCallState::Completed))
		{
			return;
		}
		Record->Result = MoveTemp(Result);
		if (bAlreadyAnswered)
		{
			Sink->ReportOutcome(*Record);
		}
		else
		{
			Answer(*Record);
		}
		Pump();
	}

	void FToolCallScheduler::NotifyWindowExpired(FName ToolCallId)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record)
		{
			return;
		}
		if (!Transition(*Record, EToolCallState::Backgrounded))
		{
			return;
		}
		// Set before the answer, which re-enters the sink: the slot is free from the moment
		// the window takes over the answering, not from whenever that answer lands.
		Record->bWindowExpired = true;
		Answer(*Record);
		Pump();
	}

	void FToolCallScheduler::NotifyCancelAcknowledged(FName ToolCallId)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record)
		{
			return;
		}
		// The table also allows Pending -> Canceled, for CancelRecord, which answers the
		// call on the way. Reaching that edge from here would retire a call unanswered.
		if (Record->State != EToolCallState::Canceling)
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Tool call '%ls' was not asked to stop, so it cannot acknowledge one in "
				"state %ls; ignoring the event",
				*ToolCallId.ToString(), LexToString(Record->State));
			return;
		}
		if (!Transition(*Record, EToolCallState::Canceled))
		{
			return;
		}
		Pump();
	}

	void FToolCallScheduler::RequestCancel(FName ToolCallId)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record)
		{
			UE_LOGF(LogAIAssistant, Verbose,
				"Cancel requested for unscheduled tool call '%ls'; ignoring it",
				*ToolCallId.ToString());
			return;
		}
		CancelRecord(*Record);
		Pump();
	}

	void FToolCallScheduler::RequestStopGeneration(FName ConversationId)
	{
		const TArray<FName> Active = GetActiveToolCallIds(ConversationId);
		for (const FName ToolCallId : Active)
		{
			// Re-found each time: the sink can be re-entrant, so a record pointer must
			// not be held across the previous cancellation.
			FToolCallRecord* Record = Records.Find(ToolCallId);
			if (!Record)
			{
				continue;
			}
			// A backgrounded call is not part of the generation being stopped. It was
			// answered when its window expired, the conversation moved on, and it may have
			// been running since an earlier turn - stopping a follow-up question should not
			// kill a build started two turns ago. The agent stops those itself.
			//
			// One already stopping is left alone too; asking twice is an illegal edge.
			if (Record->State == EToolCallState::Backgrounded
				|| Record->State == EToolCallState::Canceling)
			{
				continue;
			}
			CancelRecord(*Record);
		}
		Pump();
	}

	void FToolCallScheduler::CancelRecord(FToolCallRecord& Record)
	{
		// Nothing is running yet for a pending call, so there is no acknowledgement to wait for.
		const EToolCallState Target = Record.State == EToolCallState::Pending
			? EToolCallState::Canceled
			: EToolCallState::Canceling;
		if (!Transition(Record, Target))
		{
			return;
		}
		// Asked before the answer is posted, so the request is already visible to anything
		// the answer re-enters.
		if (Record.CancellationSource.IsSet())
		{
			(*Record.CancellationSource)->Cancel();
		}
		if (!Record.bAnswered)
		{
			Answer(Record);
		}
	}

	void FToolCallScheduler::Drain()
	{
		TArray<FName> Scheduled;
		Records.GenerateKeyArray(Scheduled);
		for (const FName ToolCallId : Scheduled)
		{
			FToolCallRecord* Record = Records.Find(ToolCallId);
			if (!Record || IsTerminalToolCallState(Record->State))
			{
				continue;
			}
			// The one place a state is forced. Teardown goes straight to terminal rather than
			// through CancelRecord, so no cancellation token is tripped: a tool that outlives
			// the page runs to completion and posts its own result, which is what the
			// page-reset branch of FWebApplication::Answer leaves it to do.
			Record->State = EToolCallState::Canceled;
			if (!Record->bAnswered)
			{
				Answer(*Record);
			}
		}
		Records.Empty();
		DispatchOrder.Empty();
	}

	TOptional<EToolCallState> FToolCallScheduler::GetState(FName ToolCallId) const
	{
		const FToolCallRecord* Record = Records.Find(ToolCallId);
		return Record ? TOptional<EToolCallState>(Record->State) : TOptional<EToolCallState>();
	}

	TArray<FName> FToolCallScheduler::GetActiveToolCallIds(FName ConversationId) const
	{
		TArray<FName> Active;
		for (const FName ToolCallId : DispatchOrder)
		{
			const FToolCallRecord* Record = Records.Find(ToolCallId);
			if (Record
				&& Record->ConversationId == ConversationId
				&& !IsTerminalToolCallState(Record->State))
			{
				Active.Add(ToolCallId);
			}
		}
		return Active;
	}

	TOptional<FName> FToolCallScheduler::GetConversationId(FName ToolCallId) const
	{
		const FToolCallRecord* Record = Records.Find(ToolCallId);
		return Record ? TOptional<FName>(Record->ConversationId) : TOptional<FName>();
	}

	TArray<FToolCallScheduler::FActiveToolCall> FToolCallScheduler::GetActiveCalls(
		FName ConversationId) const
	{
		TArray<FActiveToolCall> Active;
		for (const FName ToolCallId : DispatchOrder)
		{
			const FToolCallRecord* Record = Records.Find(ToolCallId);
			if (Record
				&& Record->ConversationId == ConversationId
				&& !IsTerminalToolCallState(Record->State))
			{
				Active.Add({ToolCallId, Record->RoundId, Record->ToolName, Record->State});
			}
		}
		return Active;
	}

	void FToolCallScheduler::SetMaxConcurrentCalls(int32 InMaxConcurrentCalls)
	{
		MaxConcurrentCalls = FMath::Max(1, InMaxConcurrentCalls);
		Pump();
	}

	bool FToolCallScheduler::Transition(FToolCallRecord& Record, EToolCallState To)
	{
		if (!IsLegalTransition(Record.State, To))
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Tool call '%ls' cannot move from %ls to %ls; ignoring the event",
				*Record.ToolCallId.ToString(), LexToString(Record.State), LexToString(To));
			return false;
		}
		Record.State = To;
		return true;
	}

	void FToolCallScheduler::Answer(FToolCallRecord& Record)
	{
		checkf(!Record.bAnswered,
			TEXT("Tool call '%s' was answered twice"), *Record.ToolCallId.ToString());
		Record.bAnswered = true;
		Sink->Answer(Record);
	}

	void FToolCallScheduler::Pump()
	{
		PumpOnce();
		EvictFinishedRounds();
	}

	TSet<FName> FToolCallScheduler::GatherFailedRounds() const
	{
		TSet<FName> Failed;
		for (const TPair<FName, FToolCallRecord>& Pair : Records)
		{
			if (HasFailed(Pair.Value))
			{
				Failed.Add(Pair.Value.RoundId);
			}
		}
		return Failed;
	}

	void FToolCallScheduler::PumpOnce()
	{
		// Scanned first and acted on second, because both the skip answer and the
		// dispatch reach the sink, which may settle a tool inline and re-enter here.
		const TSet<FName> FailedRounds = GatherFailedRounds();
		TArray<FName> ToSkip;
		TArray<FName> ToDispatch;
		int32 RemainingSlots = MaxConcurrentCalls - CountOccupiedSlots();

		for (const FName ToolCallId : DispatchOrder)
		{
			const FToolCallRecord* Record = Records.Find(ToolCallId);
			if (!Record || Record->State != EToolCallState::Pending)
			{
				continue;
			}
			if (FailedRounds.Contains(Record->RoundId))
			{
				ToSkip.Add(ToolCallId);
			}
			else if (RemainingSlots > 0)
			{
				ToDispatch.Add(ToolCallId);
				--RemainingSlots;
			}
		}

		for (const FName ToolCallId : ToSkip)
		{
			SkipCall(ToolCallId);
		}
		for (const FName ToolCallId : ToDispatch)
		{
			DispatchCall(ToolCallId);
		}
	}

	void FToolCallScheduler::SkipCall(FName ToolCallId)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record || Record->State != EToolCallState::Pending)
		{
			return;
		}
		if (Transition(*Record, EToolCallState::Skipped))
		{
			Answer(*Record);
		}
	}

	void FToolCallScheduler::DispatchCall(FName ToolCallId)
	{
		FToolCallRecord* Record = Records.Find(ToolCallId);
		if (!Record || Record->State != EToolCallState::Pending)
		{
			return;
		}
		if (Transition(*Record, EToolCallState::Running))
		{
			// Minted here rather than at enqueue so that holding a source means the call
			// has a tool to ask, and so a never-dispatched call allocates nothing.
			Record->CancellationSource = MakeShared<UE::Tasks::FCancellationToken>();
			Sink->Dispatch(*Record);
		}
	}

	int32 FToolCallScheduler::CountOccupiedSlots() const
	{
		int32 Count = 0;
		for (const TPair<FName, FToolCallRecord>& Pair : Records)
		{
			if (Pair.Value.State == EToolCallState::Running
				|| (Pair.Value.State == EToolCallState::Canceling
					&& !Pair.Value.bWindowExpired))
			{
				++Count;
			}
		}
		return Count;
	}

	void FToolCallScheduler::EvictFinishedRounds()
	{
		TSet<FName> UnfinishedRounds;
		for (const TPair<FName, FToolCallRecord>& Pair : Records)
		{
			if (!IsTerminalToolCallState(Pair.Value.State))
			{
				UnfinishedRounds.Add(Pair.Value.RoundId);
			}
		}

		for (TMap<FName, FToolCallRecord>::TIterator It = Records.CreateIterator(); It; ++It)
		{
			if (UnfinishedRounds.Contains(It->Value.RoundId))
			{
				continue;
			}
			ensureMsgf(It->Value.bAnswered,
				TEXT("Tool call '%s' finished without being answered"),
				*It->Value.ToolCallId.ToString());
			It.RemoveCurrent();
		}

		DispatchOrder.RemoveAll(
			[this](FName ToolCallId)
			{
				return !Records.Contains(ToolCallId);
			});
	}
}
