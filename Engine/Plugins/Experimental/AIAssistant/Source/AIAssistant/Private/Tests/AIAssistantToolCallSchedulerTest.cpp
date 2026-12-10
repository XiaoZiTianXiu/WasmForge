// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Tasks/Task.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantToolCallScheduler.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	namespace
	{
		const FName RoundOne = TEXT("message-1");
		const FName RoundTwo = TEXT("message-2");
		const FName ConversationOne = TEXT("conversation-1");
		const FName ConversationTwo = TEXT("conversation-2");
		const FString ToolResultJson = TEXT(R"({"result": "success"})");
		const FString ToolErrorMessage = TEXT("the tool exploded");
		const FString NoRecord = TEXT("<none>");

		FToolCallContent MakeCall(const FString& ToolCallId)
		{
			FToolCallContent Call;
			Call.Name = TEXT("Demo.DoTheThing");
			Call.ArgumentsRawJson = TEXT("{}");
			Call.ToolCallId = ToolCallId;
			Call.ResponseRequired = true;
			return Call;
		}

		// What the sink was asked to do, flattened so assertions read as plain values
		// instead of unpacking a TValueOrError at every call site.
		struct FRecordedAnswer
		{
			FName ToolCallId;
			FString State;
			TOptional<FString> Value;
			TOptional<FString> Error;
			// Whether the record carried a cancellation source when it was answered. The
			// only view of a call that was never dispatched, which the sink sees no other way.
			bool bHadCancellationSource = false;
		};

		FRecordedAnswer Flatten(FToolCallRecord Record)
		{
			FRecordedAnswer Recorded;
			Recorded.ToolCallId = Record.ToolCallId;
			Recorded.State = LexToString(Record.State);
			Recorded.bHadCancellationSource = Record.CancellationSource.IsSet();
			if (Record.Result.IsSet())
			{
				if (Record.Result->HasError())
				{
					Recorded.Error = MoveTemp(Record.Result->GetError());
				}
				else
				{
					Recorded.Value = MoveTemp(Record.Result->GetValue());
				}
			}
			return Recorded;
		}

		class FRecordingSink final : public IToolCallSink
		{
		public:
			virtual void Dispatch(FToolCallRecord Record) override
			{
				Dispatched.Add(Record.ToolCallId);
				if (Record.CancellationSource.IsSet())
				{
					DispatchedSources.Add(Record.ToolCallId, *Record.CancellationSource);
				}
				if (!SettleInline)
				{
					return;
				}
				SettleInline->NotifyToolSettled(
					Record.ToolCallId,
					TValueOrError<FString, FString>(MakeValue(ToolResultJson)));
			}

			virtual void Answer(FToolCallRecord Record) override
			{
				Answers.Add(Flatten(MoveTemp(Record)));
			}

			virtual void ReportOutcome(FToolCallRecord Record) override
			{
				Outcomes.Add(Flatten(MoveTemp(Record)));
			}

			int32 CountDispatches(FName ToolCallId) const
			{
				int32 Count = 0;
				for (const FName Dispatch : Dispatched)
				{
					if (Dispatch == ToolCallId)
					{
						++Count;
					}
				}
				return Count;
			}

			int32 CountAnswers(FName ToolCallId) const
			{
				int32 Count = 0;
				for (const FRecordedAnswer& Answer : Answers)
				{
					if (Answer.ToolCallId == ToolCallId)
					{
						++Count;
					}
				}
				return Count;
			}

			const FRecordedAnswer* FindAnswer(FName ToolCallId) const
			{
				return Answers.FindByPredicate(
					[ToolCallId](const FRecordedAnswer& Answer)
					{
						return Answer.ToolCallId == ToolCallId;
					});
			}

			// Whether the token this call was dispatched with has been tripped. Unset when
			// the call never dispatched, so a test can tell an untripped token from the
			// absence of one.
			TOptional<bool> TokenTripped(FName ToolCallId) const
			{
				const UE::ToolsetRegistry::FToolCancellationSource* Source =
					DispatchedSources.Find(ToolCallId);
				if (!Source)
				{
					return TOptional<bool>();
				}
				return (*Source)->IsCanceled();
			}

			TArray<FName> Dispatched;
			// Kept past Dispatch so a test can poll a token after the record is gone.
			TMap<FName, UE::ToolsetRegistry::FToolCancellationSource> DispatchedSources;
			TArray<FRecordedAnswer> Answers;
			TArray<FRecordedAnswer> Outcomes;
			/** Set to make every dispatched tool finish before Dispatch returns. */
			FToolCallScheduler* SettleInline = nullptr;
		};

		struct FToolCallSchedulerTestFixture
		{
			FRecordingSink Sink;
			FToolCallScheduler Scheduler{&Sink};

			void EnqueueRound(
				FName RoundId,
				FName ConversationId,
				const TArray<FString>& ToolCallIds)
			{
				TArray<FToolCallContent> Calls;
				for (const FString& ToolCallId : ToolCallIds)
				{
					Calls.Add(MakeCall(ToolCallId));
				}
				Scheduler.EnqueueRound(RoundId, ConversationId, MoveTemp(Calls));
			}

			void SettleSucceeded(FName ToolCallId)
			{
				Scheduler.NotifyToolSettled(
					ToolCallId, TValueOrError<FString, FString>(MakeValue(ToolResultJson)));
			}

			void SettleFailed(FName ToolCallId)
			{
				Scheduler.NotifyToolSettled(
					ToolCallId, TValueOrError<FString, FString>(MakeError(ToolErrorMessage)));
			}

			void SettleEveryToolInsideDispatch()
			{
				Sink.SettleInline = &Scheduler;
			}

			FString StateOf(FName ToolCallId) const
			{
				const TOptional<EToolCallState> State = Scheduler.GetState(ToolCallId);
				return State.IsSet() ? FString(LexToString(*State)) : NoRecord;
			}

			int32 ActiveCount(FName ConversationId) const
			{
				return Scheduler.GetActiveToolCallIds(ConversationId).Num();
			}
		};
	}

	BEGIN_DEFINE_SPEC(
		FAIAssistantToolCallSchedulerSpec,
		"AIAssistant.Assistant.ToolCallScheduler",
		AIAssistantTest::Flags)

		TUniquePtr<FToolCallSchedulerTestFixture> Fixture;

	END_DEFINE_SPEC(FAIAssistantToolCallSchedulerSpec)

	void FAIAssistantToolCallSchedulerSpec::Define()
	{
		BeforeEach([this]
		{
			Fixture = MakeUnique<FToolCallSchedulerTestFixture>();
			// Every test below reads as "one call at a time" unless it raises this.
			Fixture->Scheduler.SetMaxConcurrentCalls(1);
		});

		AfterEach([this]
		{
			Fixture->Scheduler.Drain();
			Fixture.Reset();
		});

		Describe(TEXT("EnqueueRound"), [this]
		{
			It(TEXT("dispatches the first call in the round"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 1);
				TestEqual(TEXT("State"), Fixture->StateOf(TEXT("call-a")), FString(TEXT("Running")));
			});

			It(TEXT("holds later calls pending while one is running"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 1);
				TestEqual(
					TEXT("SecondState"),
					Fixture->StateOf(TEXT("call-b")),
					FString(TEXT("Pending")));
			});

			It(TEXT("gives a dispatched call an untripped cancellation source"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});

				const TOptional<bool> Tripped = Fixture->Sink.TokenTripped(TEXT("call-a"));
				if (!TestTrue(TEXT("HasSource"), Tripped.IsSet()))
				{
					return;
				}
				TestFalse(TEXT("Tripped"), *Tripped);
			});

			It(TEXT("gives each dispatched call a source of its own"), [this]
			{
				Fixture->Scheduler.SetMaxConcurrentCalls(2);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				const TOptional<bool> Sibling = Fixture->Sink.TokenTripped(TEXT("call-b"));
				if (!TestTrue(TEXT("SiblingHasSource"), Sibling.IsSet()))
				{
					return;
				}
				TestFalse(TEXT("SiblingTripped"), *Sibling);
			});

			It(TEXT("drops a tool call that has no id"), [this]
			{
				AddExpectedMessage(
					TEXT("has no id and cannot be answered"), ELogVerbosity::Warning);
				FToolCallContent Anonymous = MakeCall(TEXT("call-a"));
				Anonymous.ToolCallId.Reset();
				TArray<FToolCallContent> Calls;
				Calls.Add(MoveTemp(Anonymous));

				Fixture->Scheduler.EnqueueRound(RoundOne, ConversationOne, MoveTemp(Calls));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 0);
			});

			It(TEXT("drops a tool call whose id is already known"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationOne, {TEXT("call-a")});

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 1);
			});

			It(TEXT("runs every call in the round when each tool settles inside Dispatch"), [this]
			{
				Fixture->SettleEveryToolInsideDispatch();
				Fixture->EnqueueRound(
					RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b"), TEXT("call-c")});

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 3);
				TestEqual(TEXT("AnswerCount"), Fixture->Sink.Answers.Num(), 3);
			});

			It(TEXT("dispatches each call once when a tool settles inside Dispatch"), [this]
			{
				Fixture->SettleEveryToolInsideDispatch();
				Fixture->EnqueueRound(
					RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b"), TEXT("call-c")});

				for (const FName ToolCallId : {FName(TEXT("call-a")), FName(TEXT("call-b")),
					FName(TEXT("call-c"))})
				{
					TestEqual(
						*FString::Printf(TEXT("DispatchCount_%s"), *ToolCallId.ToString()),
						Fixture->Sink.CountDispatches(ToolCallId),
						1);
					TestEqual(
						*FString::Printf(TEXT("AnswerCount_%s"), *ToolCallId.ToString()),
						Fixture->Sink.CountAnswers(ToolCallId),
						1);
				}
			});
		});

		Describe(TEXT("NotifyToolSettled"), [this]
		{
			It(TEXT("answers the call with the tool's result"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->SettleSucceeded(TEXT("call-a"));

				const FRecordedAnswer* Answer = Fixture->Sink.FindAnswer(TEXT("call-a"));
				if (!TestNotNull(TEXT("Answer"), Answer))
				{
					return;
				}
				TestEqual(TEXT("State"), Answer->State, FString(TEXT("Completed")));
				TestEqual(TEXT("Value"), Answer->Value.Get(FString()), ToolResultJson);
			});

			It(TEXT("dispatches the next call in the round"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->SettleSucceeded(TEXT("call-a"));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 2);
				TestEqual(
					TEXT("SecondDispatched"),
					Fixture->Sink.Dispatched[1].ToString(),
					FString(TEXT("call-b")));
			});

			It(TEXT("skips the round's later calls when one fails"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->SettleFailed(TEXT("call-a"));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 1);
				const FRecordedAnswer* Answer = Fixture->Sink.FindAnswer(TEXT("call-b"));
				if (!TestNotNull(TEXT("Answer"), Answer))
				{
					return;
				}
				TestEqual(TEXT("State"), Answer->State, FString(TEXT("Skipped")));
			});

			It(TEXT("leaves another round's calls dispatchable when one round fails"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationOne, {TEXT("call-b")});
				Fixture->SettleFailed(TEXT("call-a"));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 2);
				TestEqual(
					TEXT("SecondDispatched"),
					Fixture->Sink.Dispatched[1].ToString(),
					FString(TEXT("call-b")));
			});

			It(TEXT("ignores a call that never started"), [this]
			{
				AddExpectedMessage(TEXT("cannot move from"), ELogVerbosity::Warning);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->SettleSucceeded(TEXT("call-b"));

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-b")), 0);
				TestEqual(TEXT("State"), Fixture->StateOf(TEXT("call-b")), FString(TEXT("Pending")));
			});

			It(TEXT("ignores an unknown tool call id"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->SettleSucceeded(TEXT("call-nope"));

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.Answers.Num(), 0);
			});
		});

		Describe(TEXT("NotifyWindowExpired"), [this]
		{
			It(TEXT("answers the call as still running"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));

				const FRecordedAnswer* Answer = Fixture->Sink.FindAnswer(TEXT("call-a"));
				if (!TestNotNull(TEXT("Answer"), Answer))
				{
					return;
				}
				TestEqual(TEXT("State"), Answer->State, FString(TEXT("Backgrounded")));
			});

			It(TEXT("dispatches the round's next call while the tool keeps running"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 2);
			});

			It(TEXT("reports the outcome as context when the tool settles later"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));
				Fixture->SettleSucceeded(TEXT("call-a"));

				TestEqual(TEXT("OutcomeCount"), Fixture->Sink.Outcomes.Num(), 1);
				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});

			It(TEXT("ignores a second expiry for the same call"), [this]
			{
				AddExpectedMessage(TEXT("cannot move from"), ELogVerbosity::Warning);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});
		});

		Describe(TEXT("RequestCancel"), [this]
		{
			It(TEXT("cancels a pending call without dispatching it"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-b"));

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 1);
				const FRecordedAnswer* Answer = Fixture->Sink.FindAnswer(TEXT("call-b"));
				if (!TestNotNull(TEXT("Answer"), Answer))
				{
					return;
				}
				TestEqual(TEXT("State"), Answer->State, FString(TEXT("Canceled")));
			});

			It(TEXT("answers a running call and waits for it to acknowledge"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
				TestEqual(
					TEXT("State"),
					Fixture->StateOf(TEXT("call-a")),
					FString(TEXT("Canceling")));
			});

			It(TEXT("signals the running call's cancellation token"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				const TOptional<bool> Tripped = Fixture->Sink.TokenTripped(TEXT("call-a"));
				if (!TestTrue(TEXT("HasSource"), Tripped.IsSet()))
				{
					return;
				}
				TestTrue(TEXT("Tripped"), *Tripped);
			});

			It(TEXT("mints no cancellation source for a call that never ran"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-b"));

				// Read off the answered record, not the dispatch: the sink only ever sees a
				// source for a call it was handed, so asking it there would pass whichever
				// way enqueue behaved.
				const FRecordedAnswer* Answer = Fixture->Sink.FindAnswer(TEXT("call-b"));
				if (!TestNotNull(TEXT("Answer"), Answer))
				{
					return;
				}
				TestFalse(TEXT("HadSource"), Answer->bHadCancellationSource);
			});

			It(TEXT("leaves a sibling in the same round running"), [this]
			{
				Fixture->Scheduler.SetMaxConcurrentCalls(2);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				TestEqual(
					TEXT("SiblingState"),
					Fixture->StateOf(TEXT("call-b")),
					FString(TEXT("Running")));
				TestEqual(TEXT("SiblingAnswers"), Fixture->Sink.CountAnswers(TEXT("call-b")), 0);
			});

			It(TEXT("spares the round when a stopped tool reports the stop as an error"), [this]
			{
				// A tool that honors its token settles with an error like any other failure,
				// and a failed call skips its round's remaining calls. Cancelling one call is
				// meant to leave its siblings alone, so the tripped token is what tells the
				// two apart.
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));
				Fixture->SettleFailed(TEXT("call-a"));

				TestEqual(
					TEXT("SiblingState"),
					Fixture->StateOf(TEXT("call-b")),
					FString(TEXT("Running")));
			});

			It(TEXT("holds a stopped call's slot until its tool settles"), [this]
			{
				// Cancellation is cooperative, so the tool may still be editing. Starting the
				// next call beside it would leave two staging scopes open over the same
				// edits, and each attributes whatever changed while it was open.
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				TestEqual(
					TEXT("DispatchedWhileStopping"), Fixture->Sink.Dispatched.Num(), 1);

				Fixture->SettleSucceeded(TEXT("call-a"));

				TestEqual(
					TEXT("DispatchedOnceItSettled"), Fixture->Sink.Dispatched.Num(), 2);
			});

			It(TEXT("leaves another conversation's call untouched"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationTwo, {TEXT("call-b")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				TestEqual(TEXT("OtherAnswers"), Fixture->Sink.CountAnswers(TEXT("call-b")), 0);
			});

			It(TEXT("completes a canceling call when the tool settles anyway"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));
				Fixture->SettleSucceeded(TEXT("call-a"));

				TestEqual(TEXT("OutcomeCount"), Fixture->Sink.Outcomes.Num(), 1);
				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});

			It(TEXT("finishes a canceling call when the tool acknowledges"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));
				Fixture->Scheduler.NotifyCancelAcknowledged(TEXT("call-a"));

				TestEqual(TEXT("ActiveCalls"), Fixture->ActiveCount(ConversationOne), 0);
			});

			It(TEXT("ignores an unknown tool call id"), [this]
			{
				Fixture->Scheduler.RequestCancel(TEXT("call-nope"));

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.Answers.Num(), 0);
			});
		});

		Describe(TEXT("RequestStopGeneration"), [this]
		{
			It(TEXT("cancels every call the generation is still waiting on"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.Answers.Num(), 2);
				TestEqual(
					TEXT("PendingCallState"),
					Fixture->StateOf(TEXT("call-b")),
					FString(TEXT("Canceled")));
			});

			It(TEXT("leaves a backgrounded call running"), [this]
			{
				// The conversation was answered for it when its window expired and has
				// moved on, so it is not part of the generation being stopped - it may
				// have been running since an earlier turn. The agent stops those itself.
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				TestEqual(
					TEXT("State"),
					Fixture->StateOf(TEXT("call-a")),
					FString(TEXT("Backgrounded")));
				const TOptional<bool> Tripped = Fixture->Sink.TokenTripped(TEXT("call-a"));
				if (!TestTrue(TEXT("HasToken"), Tripped.IsSet()))
				{
					return;
				}
				TestFalse(TEXT("Untripped"), *Tripped);
			});

			It(TEXT("hands the slot on when a backgrounded call is stopped"), [this]
			{
				// A backgrounded call gave its slot up when its window expired, so stopping
				// it must not take one back. Otherwise every later call in the conversation
				// queues behind a tool that may never honour its token.
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));
				Fixture->Scheduler.RequestCancel(TEXT("call-a"));

				// Asserted, not assumed: a backgrounded call holds no slot either way, so
				// without this the next call would dispatch even if the stop had been
				// ignored, and the exclusion this test is about would go unexercised.
				const TOptional<EToolCallState> State =
					Fixture->Scheduler.GetState(TEXT("call-a"));
				if (!TestTrue(TEXT("StillHeld"), State.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("Stopping"), *State, EToolCallState::Canceling);

				Fixture->EnqueueRound(RoundTwo, ConversationOne, {TEXT("call-b")});

				TestEqual(
					TEXT("NextCallDispatched"),
					Fixture->Sink.CountDispatches(TEXT("call-b")), 1);
			});

			It(TEXT("leaves another conversation's calls untouched"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationTwo, {TEXT("call-b")});
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				TestEqual(TEXT("OtherAnswers"), Fixture->Sink.CountAnswers(TEXT("call-b")), 0);
			});

			It(TEXT("signals every running call's cancellation token"), [this]
			{
				Fixture->Scheduler.SetMaxConcurrentCalls(2);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				const TOptional<bool> First = Fixture->Sink.TokenTripped(TEXT("call-a"));
				const TOptional<bool> Second = Fixture->Sink.TokenTripped(TEXT("call-b"));
				if (!TestTrue(TEXT("BothDispatched"), First.IsSet() && Second.IsSet()))
				{
					return;
				}
				TestTrue(TEXT("FirstTripped"), *First);
				TestTrue(TEXT("SecondTripped"), *Second);
			});

			It(TEXT("leaves another conversation's cancellation token untripped"), [this]
			{
				// Both must be running before the stop. At one call at a time call-b would
				// still be pending, so it would have no token for the cancel to leave alone.
				Fixture->Scheduler.SetMaxConcurrentCalls(2);
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationTwo, {TEXT("call-b")});
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				const TOptional<bool> Other = Fixture->Sink.TokenTripped(TEXT("call-b"));
				if (!TestTrue(TEXT("OtherDispatched"), Other.IsSet()))
				{
					return;
				}
				TestFalse(TEXT("OtherTripped"), *Other);
			});

			It(TEXT("does not answer a call that already reached a terminal state"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->SettleSucceeded(TEXT("call-a"));
				Fixture->Scheduler.RequestStopGeneration(ConversationOne);

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});
		});

		Describe(TEXT("Drain"), [this]
		{
			It(TEXT("answers a call that was never answered"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.Drain();

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});

			It(TEXT("does not answer a backgrounded call a second time"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));
				Fixture->Scheduler.Drain();

				TestEqual(TEXT("AnswerCount"), Fixture->Sink.CountAnswers(TEXT("call-a")), 1);
			});

			It(TEXT("empties the active call list"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				Fixture->Scheduler.Drain();

				TestEqual(TEXT("ActiveCalls"), Fixture->ActiveCount(ConversationOne), 0);
			});

			It(TEXT("warns for a call left unanswered when Drain is skipped"), [this]
			{
				AddExpectedMessage(
					TEXT("was still unanswered when its scheduler was destroyed"),
					ELogVerbosity::Warning);

				FToolCallSchedulerTestFixture Undrained;
				Undrained.EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
			});
		});

		Describe(TEXT("GetActiveToolCallIds"), [this]
		{
			It(TEXT("includes a backgrounded call that is still running"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->Scheduler.NotifyWindowExpired(TEXT("call-a"));

				TestEqual(TEXT("ActiveCalls"), Fixture->ActiveCount(ConversationOne), 1);
			});

			It(TEXT("excludes calls from another conversation"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a")});
				Fixture->EnqueueRound(RoundTwo, ConversationTwo, {TEXT("call-b")});

				const TArray<FName> Active =
					Fixture->Scheduler.GetActiveToolCallIds(ConversationOne);
				TestEqual(TEXT("ActiveCalls"), Active.Num(), 1);
				TestEqual(TEXT("ActiveId"), Active[0].ToString(), FString(TEXT("call-a")));
			});
		});

		Describe(TEXT("SetMaxConcurrentCalls"), [this]
		{
			It(TEXT("dispatches up to the configured number of calls at once"), [this]
			{
				Fixture->Scheduler.SetMaxConcurrentCalls(2);
				Fixture->EnqueueRound(
					RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b"), TEXT("call-c")});

				TestEqual(TEXT("DispatchedCount"), Fixture->Sink.Dispatched.Num(), 2);
			});

			It(TEXT("dispatches a newly allowed call when the limit is raised"), [this]
			{
				Fixture->EnqueueRound(RoundOne, ConversationOne, {TEXT("call-a"), TEXT("call-b")});
				TestEqual(TEXT("DispatchedBefore"), Fixture->Sink.Dispatched.Num(), 1);

				Fixture->Scheduler.SetMaxConcurrentCalls(2);

				TestEqual(TEXT("DispatchedAfter"), Fixture->Sink.Dispatched.Num(), 2);
			});
		});
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
