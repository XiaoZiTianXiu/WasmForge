// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantToolCallToolset.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "ToolsetRegistry/ToolAccessMode.h"

#include "AIAssistantLog.h"
#include "AIAssistantToolCallScheduler.h"
#include "AIAssistantWebApplication.h"

namespace UE::AIAssistant
{
	namespace
	{
		const FString ListRunningToolName = TEXT("ListRunning");
		const FString GetResultToolName = TEXT("GetResult");
		const FString CancelAllToolName = TEXT("CancelAll");
		const FString CancelToolName = TEXT("Cancel");

		const FString ToolCallIdArgument = TEXT("toolCallId");

		/**
		 * The shared toolset for each registry, by registry. Weak on purpose, so nothing
		 * here survives into static destruction with anything left to call.
		 *
		 * Keyed by registry rather than being a single instance because a test registry is
		 * a world of its own, and a toolset registered in one must not answer in another.
		 *
		 * A hint, not an authority. The registry holds a reference to what it registered,
		 * but so does every attached application, so an entry can outlive the registry
		 * keying it - and an address can be reused. AttachShared confirms any entry it
		 * finds against the registry before reusing it.
		 */
		TMap<UE::ToolsetRegistry::FToolsetRegistry*, TWeakPtr<FToolCallToolset>>&
			SharedToolsets()
		{
			static TMap<UE::ToolsetRegistry::FToolsetRegistry*, TWeakPtr<FToolCallToolset>>
				Toolsets;
			return Toolsets;
		}

		TFuture<TValueOrError<FString, FString>> Answer(TValueOrError<FString, FString>&& Result)
		{
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MoveTemp(Result)).GetFuture();
		}

		TFuture<TValueOrError<FString, FString>> AnswerWith(const TSharedRef<FJsonObject>& Object)
		{
			FString Json;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
			FJsonSerializer::Serialize(Object, Writer);
			return Answer(MakeValue(Json));
		}

		/**
		 * The state of one of a conversation's unfinished calls, or unset when it has none
		 * with this id - which covers a call that finished and one that was never its own.
		 */
		TOptional<EToolCallState> FindUnfinished(
			const TArray<FToolCallScheduler::FActiveToolCall>& Active, const FString& ToolCallId)
		{
			const FToolCallScheduler::FActiveToolCall* Call = Active.FindByPredicate(
				[&ToolCallId](const FToolCallScheduler::FActiveToolCall& Candidate)
				{
					return Candidate.ToolCallId.ToString() == ToolCallId;
				});
			return Call ? TOptional<EToolCallState>(Call->State) : TOptional<EToolCallState>();
		}

		/** The one argument GetResult and Cancel take, or an error naming what was wrong. */
		TValueOrError<FString, FString> ReadToolCallId(const FString& JsonInput)
		{
			TSharedPtr<FJsonObject> Arguments;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonInput);
			if (!FJsonSerializer::Deserialize(Reader, Arguments) || !Arguments.IsValid())
			{
				return MakeError(FString(TEXT("Arguments are not a JSON object.")));
			}
			FString ToolCallId;
			if (!Arguments->TryGetStringField(ToolCallIdArgument, ToolCallId)
				|| ToolCallId.IsEmpty())
			{
				return MakeError(FString::Printf(
					TEXT("'%s' is required and must be a non-empty string."),
					*ToolCallIdArgument));
			}
			return MakeValue(ToolCallId);
		}

		/**
		 * One tool's entry in the toolset schema.
		 *
		 * Carries the same fields a reflected toolset's entry does - name, description,
		 * inputSchema, outputSchema and the access mode annotation. The service validates
		 * the whole environment schema and rejects the request if any of them is missing,
		 * which takes every toolset down, not just this one.
		 */
		TSharedRef<FJsonValue> DescribeTool(
			const FString& FullName,
			const FString& Description,
			EToolAccessMode AccessMode,
			bool bTakesToolCallId)
		{
			const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonValue>> Required;
			if (bTakesToolCallId)
			{
				const TSharedRef<FJsonObject> IdProperty = MakeShared<FJsonObject>();
				IdProperty->SetStringField(TEXT("type"), TEXT("string"));
				IdProperty->SetStringField(
					TEXT("description"),
					TEXT("The id of the tool call, as reported by ListRunning or by the "
						"message saying a backgrounded call finished."));
				Properties->SetObjectField(ToolCallIdArgument, IdProperty);
				Required.Add(MakeShared<FJsonValueString>(ToolCallIdArgument));
			}

			const TSharedRef<FJsonObject> InputSchema = MakeShared<FJsonObject>();
			InputSchema->SetStringField(TEXT("type"), TEXT("object"));
			InputSchema->SetObjectField(TEXT("properties"), Properties);
			InputSchema->SetArrayField(TEXT("required"), Required);

			// Every tool here answers with a JSON object; the fields differ per tool, which
			// an object schema with no declared properties says exactly.
			const TSharedRef<FJsonObject> OutputSchema = MakeShared<FJsonObject>();
			OutputSchema->SetStringField(TEXT("type"), TEXT("object"));

			const TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
			Annotations->SetStringField(
				TEXT("accessMode"), UE::ToolsetRegistry::ToAccessModeString(AccessMode));

			const TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), FullName);
			Tool->SetStringField(TEXT("description"), Description);
			Tool->SetObjectField(TEXT("inputSchema"), InputSchema);
			Tool->SetObjectField(TEXT("outputSchema"), OutputSchema);
			Tool->SetObjectField(TEXT("annotations"), Annotations);
			return MakeShared<FJsonValueObject>(Tool);
		}
	}

	FToolCallToolset::FToolCallToolset() = default;

	FToolCallToolset::~FToolCallToolset() = default;

	TSharedPtr<FToolCallToolset> FToolCallToolset::AttachShared(
		UE::ToolsetRegistry::FToolsetRegistry& Registry,
		const TSharedRef<FWebApplication>& Application)
	{
		// Entries for registries that have gone, so the map does not grow across a session
		// that builds one registry after another.
		for (TMap<UE::ToolsetRegistry::FToolsetRegistry*, TWeakPtr<FToolCallToolset>>::
				TIterator It = SharedToolsets().CreateIterator(); It; ++It)
		{
			if (!It->Value.IsValid())
			{
				It.RemoveCurrent();
			}
		}

		// The spent toolset this one takes over from, when there is one. By the time it is
		// spent the registry holds the only reference left to it - every application has let
		// go - so the cached weak pointer below pins rather than expires only because an
		// invalid handler stays registered until something replaces it. Pinned here for the
		// whole call, since registering the replacement is what drops that last reference,
		// and its results are read across after that.
		TSharedPtr<FToolCallToolset> Spent;
		// The entry found for this registry, kept for the registration below to fall back
		// on. Find() leaves out a disabled toolset as well as an invalid one, so a confirmed
		// identity is not the only way this can still turn out to be ours.
		TSharedPtr<FToolCallToolset> Cached;
		if (const TWeakPtr<FToolCallToolset>* Existing = SharedToolsets().Find(&Registry))
		{
			// The registry is asked to confirm it, rather than the entry being trusted on
			// its own. This map is keyed by a registry's address, and an address outlives
			// the registry at it: an application holds a reference to the toolset, so the
			// toolset - and this entry - can survive the registry that registered it. A
			// later registry allocated at the same address would otherwise be handed a
			// toolset it never registered, and its agent would silently have no ToolCalls
			// tools at all. Identity, not just presence: only this exact toolset will do.
			Cached = Existing->Pin();
			if (Cached && Registry.Find(Cached->GetToolsetName()).Get() == Cached.Get())
			{
				Cached->Attach(Application);
				return Cached;
			}
			// Having no applications left is what makes a toolset's results this one's to
			// take. The check above fails for two different reasons, and only one of them
			// is that: the other is a toolset still in use through a registry whose address
			// this one reuses, whose results belong to the applications still holding it
			// and to the conversations they answer for, not here.
			if (Cached && !Cached->IsValid())
			{
				Spent = Cached;
			}
		}

		const TSharedPtr<FToolCallToolset> Shared = MakeShared<FToolCallToolset>();
		// Attached before registering: an unattached toolset reads as invalid, and the
		// registry refuses to register one of those.
		Shared->Attach(Application);
		if (!Registry.RegisterToolset(Shared))
		{
			// Refused means a valid toolset already holds the name. When that is the one
			// cached for this registry, it is ours after all: Find() passed over it for
			// being disabled - a project allow-list leaves it registered but filtered -
			// rather than for being gone. Reusing it is what keeps a reconnect from losing
			// these tools for the rest of the replacement's life, and the identity check
			// above stays strict for the case it exists for, since a registry newly
			// allocated at a reused address holds no entry and so never refuses.
			if (Cached && Cached->IsValid())
			{
				Cached->Attach(Application);
				return Cached;
			}
			// The cached entry is left exactly as it was found, results and all. Taking them
			// first would destroy them with this toolset, which is about to go without ever
			// having stood in for the one holding them.
			return nullptr;
		}
		if (Spent)
		{
			// Carried over rather than left behind. Every application detaching makes a
			// toolset invalid, which is how a teardown with no overlap - the assistant tab
			// being closed and reopened - reaches here. The conversation outlives that, and
			// so do the messages telling the agent its results are kept under these ids;
			// without this they would all read as absent.
			Shared->Outcomes = MoveTemp(Spent->Outcomes);
			// The spent toolset's timers would fire into nothing once it goes.
			for (TPair<FString, FHeldOutcomes>& Held : Spent->HeldOutcomes)
			{
				FTSTicker::RemoveTicker(Held.Value.DebounceTicker);
				Held.Value.DebounceTicker.Reset();
			}
			Shared->HeldOutcomes = MoveTemp(Spent->HeldOutcomes);
			Shared->RestartIdleOutcomeDebounces();
		}
		// Overwrites the entry this replaces, so there is nothing to remove above.
		SharedToolsets().Add(&Registry, Shared);
		return Shared;
	}

	void FToolCallToolset::Attach(const TSharedRef<FWebApplication>& Application)
	{
		Applications.RemoveAll(
			[&Application](const TWeakPtr<FWebApplication>& Attached)
			{
				return !Attached.IsValid() || Attached.Pin() == Application;
			});
		Applications.Add(Application.ToWeakPtr());
		RestartIdleOutcomeDebounces();
	}

	void FToolCallToolset::RecordOutcome(
		const FString& ConversationId,
		const FString& ToolCallId,
		const FString& ToolName,
		const TValueOrError<FString, FString>& Result)
	{
		FToolCallOutcome& Outcome = Outcomes.FindOrAdd(ConversationId).FindOrAdd(ToolCallId);
		Outcome.ToolName = ToolName;
		Outcome.bSucceeded = !Result.HasError();
		Outcome.Result = Result.HasError() ? Result.GetError() : Result.GetValue();
	}

	void FToolCallToolset::HoldOutcome(
		const FString& ConversationId, TArray<FMessageContent>&& Content)
	{
		FHeldOutcomes& Held = HeldOutcomes.FindOrAdd(ConversationId);
		Held.Content.Append(MoveTemp(Content));
		RestartOutcomeDebounce(ConversationId, Held);
	}

	void FToolCallToolset::RestartOutcomeDebounce(
		const FString& ConversationId, FHeldOutcomes& Held)
	{
		FTSTicker::RemoveTicker(Held.DebounceTicker);
		Held.DebounceTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda(
				[WeakThis = AsWeak(), ConversationId](float) -> bool
				{
					const TSharedPtr<FToolCallToolset> This = WeakThis.Pin();
					if (This)
					{
						This->SendHeldOutcomes(ConversationId);
					}
					return false;
				}),
			OutcomeDebounceSeconds);
	}

	void FToolCallToolset::RestartIdleOutcomeDebounces()
	{
		for (TPair<FString, FHeldOutcomes>& Held : HeldOutcomes)
		{
			if (!Held.Value.DebounceTicker.IsValid())
			{
				RestartOutcomeDebounce(Held.Key, Held.Value);
			}
		}
	}

	void FToolCallToolset::SendHeldOutcomes(const FString& ConversationId)
	{
		FHeldOutcomes* Held = HeldOutcomes.Find(ConversationId);
		if (!Held)
		{
			return;
		}
		// This ticker is the one firing, and it removes itself by returning false.
		Held->DebounceTicker.Reset();

		// The newest, because a reconnect attaches the replacement before it releases the
		// application it replaces.
		TSharedPtr<FWebApplication> Application;
		for (int32 Index = Applications.Num() - 1; Index >= 0 && !Application; --Index)
		{
			Application = Applications[Index].Pin();
		}
		if (!Application)
		{
			// Kept for the next application to attach, which restarts the timer.
			return;
		}

		TArray<FMessageContent> Content = MoveTemp(Held->Content);
		HeldOutcomes.Remove(ConversationId);
		Application->SendBackgroundedOutcomes(ConversationId, MoveTemp(Content));
	}

	const FToolCallToolset::FToolCallOutcome* FToolCallToolset::FindOutcome(
		const FString& ConversationId, const FString& ToolCallId) const
	{
		const TMap<FString, FToolCallOutcome>* Conversation = Outcomes.Find(ConversationId);
		return Conversation ? Conversation->Find(ToolCallId) : nullptr;
	}

	void FToolCallToolset::Detach(const FWebApplication& Application)
	{
		Applications.RemoveAll(
			[&Application](const TWeakPtr<FWebApplication>& Attached)
			{
				const TSharedPtr<FWebApplication> Pinned = Attached.Pin();
				return !Pinned || &*Pinned == &Application;
			});
		// Nothing is withdrawn from the registry here. With no applications left IsValid()
		// is false, which is enough: the registry hides an invalid toolset from the schema
		// and answers "not found" for its tools, and RegisterToolset replaces it rather
		// than refusing a duplicate. Reaching into the registry instead would mean holding
		// a raw pointer to it and dereferencing that from an application's destructor,
		// which is only safe for as long as nothing outlives the registry.
		//
		// So the registry outlives this module holding a toolset whose vtable and deleter
		// are in it - AIAssistant depends on ToolsetRegistry and so shuts down first, and
		// the registry is destroyed with its own module. That is safe because the module
		// manager abandons modules at shutdown rather than freeing them: UnloadModule skips
		// InternalFreeLibrary when bIsShutdown, expressly so that a destructor or virtual
		// can still be called from another module. Classic hot reload, which does free the
		// library, is the one path that would break this.
	}

	FString FToolCallToolset::GetToolsetName() const
	{
		return TEXT("ToolCalls");
	}

	FString FToolCallToolset::GetToolsetVersion() const
	{
		return TEXT("1.0");
	}

	FString FToolCallToolset::GetToolsetDescription() const
	{
		return TEXT(
			"Inspect and stop the tool calls this conversation has left running. A call "
			"that outlasts its blocking window keeps going after it has been answered, so "
			"use these to see what is still in flight, to read what a finished call "
			"produced, and to stop work that is no longer wanted.");
	}

	bool FToolCallToolset::AnswersUnattributedCalls() const
	{
		return false;
	}

	bool FToolCallToolset::IsValid() const
	{
		return Applications.ContainsByPredicate(
			[](const TWeakPtr<FWebApplication>& Attached) { return Attached.IsValid(); });
	}

	TFuture<TValueOrError<FString, FString>> FToolCallToolset::ExecuteToolInternal(
		const FString& ToolName,
		const FString& JsonInput,
		UE::ToolsetRegistry::FToolCallContext Context)
	{
		// Answered for the caller's conversation, which only the caller's own id can name.
		// That id also picks the application out of the ones attached here, since the only
		// one that can resolve it is the one holding its record. A tool run outside a
		// scheduled call resolves nowhere, and guessing would let it list or stop work that
		// is not its own.
		// Every attached application is asked, and an id that more than one of them knows
		// is refused rather than answered for the first to claim it.
		//
		// Tool call ids are globally unique, so that should never happen and this loop
		// should always find exactly one. It is written to refuse rather than guess
		// because the cost of being wrong is asymmetric: answering for the wrong
		// application hands the agent another conversation's calls to read and stop.
		TSharedPtr<FWebApplication> Application;
		TOptional<FString> ConversationId;
		for (const TWeakPtr<FWebApplication>& Attached : Applications)
		{
			const TSharedPtr<FWebApplication> Candidate = Attached.Pin();
			if (!Candidate)
			{
				continue;
			}
			const TOptional<FString> CandidateConversation =
				Candidate->FindToolCallConversation(Context.ToolCallId);
			if (!CandidateConversation.IsSet())
			{
				continue;
			}
			if (Application)
			{
				return Answer(MakeError(FString(TEXT(
					"This tool call's id names work in more than one assistant session, so "
					"the conversation it belongs to cannot be told apart."))));
			}
			Application = Candidate;
			ConversationId = CandidateConversation;
		}
		if (!Application)
		{
			return Answer(MakeError(FString(TEXT(
				"These tools only run as part of a conversation's tool call."))));
		}

		if (ToolName == ListRunningToolName)
		{
			TArray<TSharedPtr<FJsonValue>> Entries;
			for (const FToolCallScheduler::FActiveToolCall& Call :
				Application->GetActiveToolCalls(*ConversationId))
			{
				// The caller is in flight by definition; reporting it invites the agent to
				// stop the call it is waiting on.
				if (Call.ToolCallId.ToString() == Context.ToolCallId)
				{
					continue;
				}
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("id"), Call.ToolCallId.ToString());
				Entry->SetStringField(TEXT("name"), Call.ToolName);
				Entry->SetStringField(TEXT("state"), LexToString(Call.State));
				Entries.Add(MakeShared<FJsonValueObject>(Entry));
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("toolCalls"), Entries);
			return AnswerWith(Result);
		}

		if (ToolName == GetResultToolName)
		{
			const TValueOrError<FString, FString> ToolCallId = ReadToolCallId(JsonInput);
			if (ToolCallId.HasError())
			{
				return Answer(MakeError(ToolCallId.GetError()));
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(ToolCallIdArgument, ToolCallId.GetValue());
			const FToolCallOutcome* Outcome = FindOutcome(*ConversationId, ToolCallId.GetValue());
			if (Outcome)
			{
				Result->SetBoolField(TEXT("finished"), true);
				Result->SetBoolField(TEXT("succeeded"), Outcome->bSucceeded);
				Result->SetStringField(TEXT("name"), Outcome->ToolName);
				Result->SetStringField(TEXT("result"), Outcome->Result);
				return AnswerWith(Result);
			}
			// Unfinished only for a call the conversation still holds. Reporting an id it
			// never made as unfinished would leave the agent waiting on work that does not
			// exist, with nothing in the answer to tell it so.
			if (FindUnfinished(
				Application->GetActiveToolCalls(*ConversationId), ToolCallId.GetValue())
					.IsSet())
			{
				Result->SetBoolField(TEXT("finished"), false);
				Result->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
				return AnswerWith(Result);
			}
			// Still running, with the record that would say so gone: a page reset drains the
			// scheduler and the tool outlives it. Reported as unfinished, because it is -
			// saying nothing is kept would send the agent away from a result still coming.
			// Pointed at this tool rather than at the conversation, because the conversation
			// is not promised one: a call already answered as aborted, by the user's stop or
			// the agent's, posts nothing more when its tool lands. Its result is kept here.
			if (Application->HasRunningToolCall(*ConversationId, ToolCallId.GetValue()))
			{
				Result->SetBoolField(TEXT("finished"), false);
				Result->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
				Result->SetStringField(TEXT("detail"),
					TEXT("Still running. The assistant page reloaded after this call started, "
						"so it can no longer be stopped. Ask again by id for its result: a "
						"message usually reports it too, but not for a call that was "
						"already stopped."));
				return AnswerWith(Result);
			}
			// Finished, but with nothing kept for it: a call answered in the conversation
			// carries its result there, and one stopped or skipped while still queued never
			// produced one. Said to have finished rather than refused, which would read as
			// the agent having named a call that was never its own.
			const TOptional<FString> Owner =
				Application->FindToolCallConversation(ToolCallId.GetValue());
			if (Owner.IsSet() && *Owner == *ConversationId)
			{
				Result->SetBoolField(TEXT("finished"), true);
				Result->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
				Result->SetStringField(TEXT("detail"),
					TEXT("No result is kept for this call. One answered in the conversation "
						"carries its result there; one that ended before its tool ran "
						"produced none."));
				return AnswerWith(Result);
			}
			// Not "you did not make this call": once a round's calls have all finished the
			// scheduler drops their records, so an ordinary call from an earlier round
			// reaches here too. All that can honestly be said is that nothing is kept.
			return Answer(MakeError(FString::Printf(
				TEXT("No result is kept for tool call '%s'. An id this conversation never "
					"made reads the same as one whose result was already delivered here, so "
					"look back through the conversation rather than waiting on it."),
				*ToolCallId.GetValue())));
		}

		if (ToolName == CancelAllToolName)
		{
			const TArray<FToolCallScheduler::FActiveToolCall> ActiveCalls =
				Application->GetActiveToolCalls(*ConversationId);
			// The round the caller arrived in, so a sibling the agent asked for in the same
			// breath can be told from work that was already under way.
			const FToolCallScheduler::FActiveToolCall* Caller = ActiveCalls.FindByPredicate(
				[&Context](const FToolCallScheduler::FActiveToolCall& Call)
				{
					return Call.ToolCallId.ToString() == Context.ToolCallId;
				});
			const FName CallerRoundId = Caller ? Caller->RoundId : FName();

			TArray<TSharedPtr<FJsonValue>> Canceled;
			TArray<FString> ToAsk;
			for (const FToolCallScheduler::FActiveToolCall& Call : ActiveCalls)
			{
				// Cancelling the caller would abort the call posting this very answer.
				if (Call.ToolCallId.ToString() == Context.ToolCallId)
				{
					continue;
				}
				// A round-mate is a request the agent made alongside this one, never work it
				// meant to stop with it, whatever state it has reached. Its state is no
				// guide: with one slot a round of [StartBuild, CancelAll] only gets here
				// because StartBuild outlasted its window and gave the slot up, so reading
				// "backgrounded" as "earlier work" would have CancelAll kill the build
				// requested in the same breath. The agent stops one of these by naming it,
				// with Cancel.
				if (Call.RoundId == CallerRoundId)
				{
					continue;
				}
				Canceled.Add(MakeShared<FJsonValueString>(Call.ToolCallId.ToString()));
				// Reported as canceled either way, since it is; but a call already stopping
				// is not asked twice, which the scheduler reports as an illegal transition.
				if (Call.State != EToolCallState::Canceling)
				{
					ToAsk.Add(Call.ToolCallId.ToString());
				}
			}
			// Collected first: asking re-enters the scheduler, which may retire records and
			// leave the array being walked behind.
			for (const FString& ToolCallId : ToAsk)
			{
				Application->RequestCancelToolCall(ToolCallId);
			}
			UE_LOGF(LogAIAssistant, Verbose,
				"Agent asked to stop %d tool call(s) in conversation '%ls'",
				Canceled.Num(), **ConversationId);
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("canceled"), Canceled);
			return AnswerWith(Result);
		}

		if (ToolName == CancelToolName)
		{
			const TValueOrError<FString, FString> ToolCallId = ReadToolCallId(JsonInput);
			if (ToolCallId.HasError())
			{
				return Answer(MakeError(ToolCallId.GetError()));
			}
			if (ToolCallId.GetValue() == Context.ToolCallId)
			{
				return Answer(MakeError(FString(TEXT(
					"A tool call cannot stop itself."))));
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			// Both lookups are scoped to the caller's conversation, so an id belonging to
			// another one is never found here and is refused below rather than stopped.
			const TOptional<EToolCallState> State = FindUnfinished(
				Application->GetActiveToolCalls(*ConversationId), ToolCallId.GetValue());
			if (State.IsSet())
			{
				// Asked once. A call already stopping has no second stop to make, and asking
				// the scheduler again is an illegal transition it reports as a warning - one
				// the agent could raise at will by stopping the same call twice.
				if (*State != EToolCallState::Canceling)
				{
					Application->RequestCancelToolCall(ToolCallId.GetValue());
				}
				Result->SetBoolField(TEXT("canceled"), true);
				return AnswerWith(Result);
			}
			// Nothing left to stop. A call this conversation made and finished is said to
			// have finished, so the agent goes and reads its result instead of asking again;
			// an id from anywhere else is not this conversation's to describe. Both lookups
			// are needed: a call that ended before its tool ran has no outcome, and one
			// whose round has been evicted has no record.
			// Running with no record to stop it through: a page reset took the record, and
			// the cancellation source with it, while the tool carried on. Said plainly, so
			// the agent stops asking rather than reading this as a call it never made.
			if (Application->HasRunningToolCall(*ConversationId, ToolCallId.GetValue()))
			{
				Result->SetBoolField(TEXT("canceled"), false);
				Result->SetStringField(TEXT("reason"),
					TEXT("The tool is still running, but the assistant page reloaded after "
						"this call started and it can no longer be stopped. Read its "
						"result with GetResult once it finishes; a message usually reports "
						"it too, but not for a call that was already stopped."));
				return AnswerWith(Result);
			}
			const TOptional<FString> Owner =
				Application->FindToolCallConversation(ToolCallId.GetValue());
			const bool bThisConversationMadeIt =
				FindOutcome(*ConversationId, ToolCallId.GetValue()) != nullptr
				|| (Owner.IsSet() && *Owner == *ConversationId);
			if (!bThisConversationMadeIt)
			{
				return Answer(MakeError(FString::Printf(
					TEXT("Tool call '%s' is not running in this conversation."),
					*ToolCallId.GetValue())));
			}
			Result->SetBoolField(TEXT("canceled"), false);
			Result->SetStringField(
				TEXT("reason"), TEXT("The tool call has already finished."));
			return AnswerWith(Result);
		}

		return Answer(MakeError(FString::Printf(TEXT("Unknown tool '%s'."), *ToolName)));
	}

	UE::ToolsetRegistry::FToolsetJsonSchema FToolCallToolset::GetJsonSchemaInternal() const
	{
		const FString Prefix = GetToolsetName() + TEXT(".");
		TArray<TSharedPtr<FJsonValue>> Tools;
		Tools.Add(DescribeTool(
			Prefix + ListRunningToolName,
			TEXT("List this conversation's tool calls that have not finished, each with "
				"its id, tool name and state. The call asking is left out."),
			EToolAccessMode::Read,
			/*bTakesToolCallId=*/false));
		Tools.Add(DescribeTool(
			Prefix + GetResultToolName,
			TEXT("Read what a backgrounded or stopped tool call produced. Reports finished "
				"as false, and a null result, while the call is still running; reports "
				"finished with a null result and a reason when the call produced nothing "
				"to keep; and fails for an id nothing is kept under - so a result that "
				"never arrives is never "
				"just a wait. A call answered in the conversation carries its result there "
				"instead; read it back from the conversation, not from here."),
			EToolAccessMode::Read,
			/*bTakesToolCallId=*/true));
		Tools.Add(DescribeTool(
			Prefix + CancelAllToolName,
			TEXT("Ask this conversation's running tool calls to stop. Leaves out the call "
				"asking and everything else requested alongside it in the same round, so "
				"pairing this with work you want kept is safe; stop one of those by id "
				"with Cancel instead. The answer names every call that was asked. "
				"Stopping is cooperative, so a tool that does not check may run to "
				"completion anyway."),
			EToolAccessMode::Write,
			/*bTakesToolCallId=*/false));
		Tools.Add(DescribeTool(
			Prefix + CancelToolName,
			TEXT("Ask one unfinished tool call in this conversation to stop. Stopping is "
				"cooperative, so a tool that does not check may run to completion anyway. A "
				"call that finished recently enough to still be held reports canceled as "
				"false with a reason; read its result with GetResult instead. An id that "
				"cannot be placed any more - one answered in the conversation some rounds "
				"ago, as much as one this conversation never made - is refused, so look "
				"back through the conversation rather than asking again."),
			EToolAccessMode::Write,
			/*bTakesToolCallId=*/true));

		const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("name"), GetToolsetName());
		// The service rejects the whole environment schema if any toolset lacks a version.
		Schema->SetStringField(TEXT("version"), GetToolsetVersion());
		Schema->SetStringField(TEXT("description"), GetToolsetDescription());
		Schema->SetArrayField(TEXT("tools"), Tools);
		return UE::ToolsetRegistry::FToolsetJsonSchema(Schema);
	}
}
