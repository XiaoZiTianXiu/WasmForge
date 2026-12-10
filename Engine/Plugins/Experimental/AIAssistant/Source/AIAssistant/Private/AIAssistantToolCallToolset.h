// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantConversationTypes.h"
#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

namespace UE::AIAssistant
{
	class FWebApplication;

	/**
	 * Lets the agent see and stop the tool calls it has left running.
	 *
	 * A call that outlasts its blocking window is answered as backgrounded and keeps
	 * going, so by the time it finishes the agent may be several rounds past it. These
	 * tools are how it asks after that work: what is still in flight, what a finished
	 * call produced, and how to stop either one.
	 *
	 * Every tool answers for the conversation of the call that invoked it, resolved from
	 * that call's own id. A tool invoked outside a scheduled call has no conversation to
	 * answer for and fails rather than picking one.
	 *
	 * One of these is shared by every application using the same registry, rather than one
	 * per application. The name it registers under is global, so two applications each
	 * bringing their own would be two claims on it - and applications do overlap: a
	 * reconnect builds the replacement before releasing the one it replaces. Sharing settles
	 * that claim, at the price of having to find the right application per call. The
	 * caller's own tool call id picks it: every attached application is asked, and an id
	 * that more than one of them knows is refused rather than guessed at, since answering
	 * for the wrong one would hand the agent another conversation's calls. What that one
	 * application has in flight is the whole of what these tools report and stop, because
	 * the records live on its own scheduler and go when it does.
	 *
	 * Hand-written rather than a UToolsetDefinition because of what it has to reach. Every
	 * answer comes from state that belongs to the application - the scheduler's records of
	 * what is in flight, and the outcomes it keeps for calls already answered - and, the
	 * deciding reason, from the call context. A tool here answers for the conversation that
	 * invoked it, and only this interface is handed that context synchronously; a UFUNCTION
	 * is given its declared arguments and nothing else.
	 *
	 * The two ways around that are both worse. The application can ask the frontend for its
	 * active conversation, but that is whichever one the user has selected rather than the
	 * one that called - the wrong conversation precisely when a backgrounded call is being
	 * managed from somewhere else. A UFUNCTION that returns an async result can read its own
	 * id off its carrier once it has returned, at the price of making every one of these
	 * synchronous queries asynchronous.
	 */
	class FToolCallToolset :
		public UE::ToolsetRegistry::FToolset,
		public TSharedFromThis<FToolCallToolset>
	{
	public:
		/**
		 * How long a conversation's backgrounded outcomes are held, in seconds, restarted each
		 * time another lands. Tool responses are not held: the frontend sends none until every
		 * open call in a round is answered, so it batches those itself.
		 */
		static constexpr float OutcomeDebounceSeconds = 5.0f;

		FToolCallToolset();

		virtual ~FToolCallToolset() override;

		/**
		 * Attach an application to this registry's shared toolset, creating and registering
		 * it if this is the first.
		 *
		 * @param Registry The registry to register in. Borrowed for this call only - nothing
		 *        here keeps a pointer to it, so a registry may be destroyed while an
		 *        application that used it is still alive.
		 * @param Application The application to answer for. Held weakly. Releasing the
		 *        returned pointer does not undo this; call Detach.
		 * @return The shared toolset, to hold until Detach. Null when registration failed,
		 *         which leaves the agent without these tools rather than answering for the
		 *         wrong application.
		 */
		static TSharedPtr<FToolCallToolset> AttachShared(
			UE::ToolsetRegistry::FToolsetRegistry& Registry,
			const TSharedRef<FWebApplication>& Application);

		/** Answer for this application's calls as well. Held weakly. */
		void Attach(const TSharedRef<FWebApplication>& Application);

		/** Stop answering for this application. Unattached ones are ignored. */
		void Detach(const FWebApplication& Application);

		/**
		 * Keep what a call produced, for GetResult to hand back by id.
		 *
		 * Kept here rather than on the application because this is what reads it, and
		 * because an application is the shorter-lived of the two: a reconnect replaces one
		 * while the conversation - and the message saying the result is kept under this id -
		 * carries on. Held on the toolset, the result survives that for the replacement to
		 * find.
		 *
		 * @param ConversationId The conversation that made the call. Scopes the lookup, so
		 *        one conversation cannot read another's results.
		 * @param ToolCallId The call, as the agent will ask for it.
		 * @param ToolName The tool that ran, for the answer to name.
		 * @param Result What it produced, or the error it failed with.
		 */
		void RecordOutcome(
			const FString& ConversationId,
			const FString& ToolCallId,
			const FString& ToolName,
			const TValueOrError<FString, FString>& Result);

		/**
		 * Hold a backgrounded call's outcome and restart its conversation's debounce timer.
		 * When the timer runs out, everything held for the conversation is sent as one
		 * message through the newest attached application, or through the next one to
		 * attach if none is.
		 *
		 * Held here rather than on the application for the reason results are: a reconnect
		 * can replace the application before the timer runs out, and the outcome would go
		 * with it.
		 *
		 * @param ConversationId The conversation the outcome reports to.
		 * @param Content The outcome message's content.
		 */
		void HoldOutcome(const FString& ConversationId, TArray<FMessageContent>&& Content);

		virtual FString GetToolsetName() const override;
		virtual FString GetToolsetVersion() const override;
		virtual FString GetToolsetDescription() const override;

		/**
		 * False, because every answer here is drawn from the application that dispatched the
		 * call, found through the id of the call that invoked it.
		 *
		 * This registers in the same registry the editor's MCP server offers to external
		 * clients, and those clients dispatch calls of their own with no tool call id on
		 * them. Every tool here would answer such a call by refusing it, so they are left
		 * out of what that server offers rather than listed as four tools that cannot work.
		 */
		virtual bool AnswersUnattributedCalls() const override;

		/**
		 * False once every attached application is gone.
		 *
		 * Nothing ever withdraws this toolset from the registry - not Detach, not the
		 * destructor - so the entry stays and the registry keeps its reference to it.
		 * Returning false is what makes that harmless: the registry leaves an invalid
		 * toolset out of the schema, answers "not found" for its tools, and lets a later
		 * RegisterToolset replace it rather than refusing it as a duplicate. Find() skips
		 * it too, so do not expect Find("ToolCalls") to prove anything about teardown.
		 */
		virtual bool IsValid() const override;

	protected:
		virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString& ToolName,
			const FString& JsonInput,
			UE::ToolsetRegistry::FToolCallContext Context) override;

		virtual UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override;

	private:
		/** What one settled call produced, for GetResult to answer with. */
		struct FToolCallOutcome
		{
			FString ToolName;
			// False when the tool reported an error, which Result then carries instead.
			bool bSucceeded = false;
			FString Result;
		};

		/**
		 * The result kept for one call, or null when none is.
		 *
		 * @param ConversationId The conversation asking. A call another one made reads as
		 *        absent, so one conversation cannot read another's results.
		 * @param ToolCallId The call to look up.
		 * @return A pointer into the outcome store, valid until the next RecordOutcome.
		 */
		const FToolCallOutcome* FindOutcome(
			const FString& ConversationId, const FString& ToolCallId) const;

		/** A conversation's held outcomes, and the debounce timer that sends them. */
		struct FHeldOutcomes
		{
			TArray<FMessageContent> Content;
			// Unset while nothing is attached to send through.
			FTSTicker::FDelegateHandle DebounceTicker;
		};

		/** Start the conversation's debounce timer, or start it over. */
		void RestartOutcomeDebounce(const FString& ConversationId, FHeldOutcomes& Held);

		/** Restart the timer of every conversation whose outcomes are waiting on none. */
		void RestartIdleOutcomeDebounces();

		/** Send what the conversation holds, unless no application is attached to send it. */
		void SendHeldOutcomes(const FString& ConversationId);

		/**
		 * The applications this answers for, oldest first. Weak, so an application that goes
		 * without detaching - which only a leak would do - drops out rather than being kept
		 * alive by its own toolset.
		 */
		TArray<TWeakPtr<FWebApplication>> Applications;

		/**
		 * Results kept for calls answered without them, by conversation and then call.
		 *
		 * Conversation first because that is the access check: a conversation reads only
		 * what is filed under itself. Two applications sharing this is the point - a
		 * reconnect's replacement reopens the same conversation and finds the results the
		 * application it replaced recorded. Where their lifetimes do not overlap at all,
		 * AttachShared carries this map over to the toolset that takes a spent one's place,
		 * so that holds across a teardown as well. Only a spent one's - a toolset with
		 * applications still attached is still answering for these, and keeps them.
		 *
		 * Only ever added to. Reading does not drop an entry, because the agent may ask
		 * twice, so a session that backgrounds many large results holds all of them for as
		 * long as the registry lives.
		 */
		TMap<FString, TMap<FString, FToolCallOutcome>> Outcomes;

		/**
		 * Backgrounded outcomes waiting to be sent, by conversation. Carried over to a
		 * replacement toolset along with Outcomes, so a teardown with no overlap keeps them
		 * too.
		 */
		TMap<FString, FHeldOutcomes> HeldOutcomes;
	};
}
