// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#include "AIAssistantConversationTypes.h"

class UAIAssistantInstance;
class UAsyncFunctionResultString;

namespace UE::AIAssistant
{
	struct FConversationUpdateEvent;
	struct FPendingConversationCreate;
	class FSendAndReplySession;
	class FWebApplication;

	struct FSendTextMessageReply : public FJsonSerializable
	{
		FString ConversationId;
		FString Reply;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("conversationId", ConversationId);
			JSON_SERIALIZE("reply", Reply);
		END_JSON_SERIALIZER
	};

	/**
	 * Internal state for UAIAssistantInstance. Tracks in-flight reply sessions
	 * and forwards FWebApplication::OnConversationUpdated events to the owning
	 * UAIAssistantInstance's BlueprintAssignable multicast.
	 */
	class FAIAssistantInstanceState : public TSharedFromThis<FAIAssistantInstanceState>
	{
	public:
		/**
		 * @param InOwner UAIAssistantInstance whose OnConversationUpdated
		 *        delegate should mirror events from the bound WebApplication.
		 *        May be nullptr; can be repointed later via SetOwner.
		 */
		explicit FAIAssistantInstanceState(UAIAssistantInstance* InOwner);

		/**
		 * Resolves every in-flight FSendAndReplySession and every pending
		 * CreateConversation request with a shutdown error (via
		 * HandleWebApplicationShutdown). Safe to invoke when nothing is in flight.
		 */
		~FAIAssistantInstanceState();

		FAIAssistantInstanceState(const FAIAssistantInstanceState&) = delete;
		FAIAssistantInstanceState& operator=(const FAIAssistantInstanceState&) = delete;
		FAIAssistantInstanceState(FAIAssistantInstanceState&&) = delete;
		FAIAssistantInstanceState& operator=(FAIAssistantInstanceState&&) = delete;

		/**
		 * Bind the forwarding lambda to InWebApplication.OnConversationUpdated.
		 * May be called multiple times across rebinds to distinct WebApplications;
		 * each call adds a new subscription that lives as long as its target
		 * WebApplication. Must be called after the object is held by a TSharedPtr
		 * (i.e. post-MakeShared).
		 */
		void Subscribe(FWebApplication& InWebApplication);

		/**
		 * Resolve every in-flight FSendAndReplySession and every pending
		 * CreateConversation request with a shutdown error. Called when the
		 * bound WebApplication signals OnShutdown, when the state is rebound to
		 * a different WebApplication, and from the destructor; safe to invoke
		 * when there is nothing in flight.
		 */
		void HandleWebApplicationShutdown();

		/**
		 * Send a user message. Returned async result resolves with the canonical
		 * conversation ID the message was bound to, or with an error string on
		 * failure.
		 *
		 * @param InConversationId Existing conversation ID; empty to start a new one.
		 * @param Message Visible prompt text.
		 * @param HiddenContext Additional context not displayed to the user.
		 */
		TStrongObjectPtr<UAsyncFunctionResultString> SendTextMessage(
			const FString& InConversationId,
			const FString& Message,
			const FString& HiddenContext);

		/**
		 * Create a new conversation and resolve with its canonical id. Pass the
		 * id as the conversation id on subsequent sends to address the new
		 * conversation. Concurrent calls are queued and processed one at a time.
		 *
		 * @param SystemPrompt Optional system prompt for the new conversation.
		 * @param DevOptionsJson Optional dev-options JSON object string.
		 */
		TStrongObjectPtr<UAsyncFunctionResultString> CreateConversation(
			const FString& SystemPrompt,
			const FString& DevOptionsJson);

		/**
		 * Send a user message and resolve with the assistant's reply text once
		 * generation completes. Tool-call rounds are transparent. Resolves with
		 * an error if generation is stopped or the WebApplication shuts down
		 * before the reply arrives.
		 *
		 * @param InConversationId Existing conversation ID; empty to start a new one.
		 * @param Message Visible prompt text.
		 * @param HiddenContext Additional context not displayed to the user.
		 */
		TStrongObjectPtr<UAsyncFunctionResultString> SendTextMessageAndGetReply(
			const FString& InConversationId,
			const FString& Message,
			const FString& HiddenContext);

		/**
		 * Send an ordered list of content items (text and/or image) and resolve
		 * with the assistant's reply text. Multi-modal analogue of
		 * SendTextMessageAndGetReply.
		 *
		 * @param InConversationId Existing conversation ID; empty to start a new one.
		 * @param Content Ordered list of content items (text and/or image).
		 * @param HiddenContext Additional context not displayed to the user.
		 */
		TStrongObjectPtr<UAsyncFunctionResultString> SendMessageAndGetReply(
			const FString& InConversationId,
			const TArray<FAIAssistantContentItem>& Content,
			const FString& HiddenContext);

		/**
		 * Fetch a conversation serialized as raw JSON. Empty InConversationId
		 * resolves to the active conversation.

		 * @param InConversationId Existing conversation ID.
		 */
		TStrongObjectPtr<UAsyncFunctionResultString> GetConversationJson(
			const FString& InConversationId);

		/**
		 * Repoint the owner. Used by tests that construct the state with a
		 * null owner and attach the listener afterward.
		 */
		void SetOwner(UAIAssistantInstance* InOwner);

	private:
		/**
		 * Multicast subscription entry point. Forwards the event to every
		 * in-flight session via Session->HandleUpdate, then broadcasts the
		 * translated (ConversationId, UpdateType) pair on the Owner's
		 * delegate.
		 */
		void OnConversationUpdated(
			FWebApplication& InWebApplication, const FConversationUpdateEvent& Event);

		/**
		 * Erase Session from InFlightSessions. Called by FSendAndReplySession
		 * when it resolves (success or non-shutdown error). The shutdown drain
		 * path moves InFlightSessions out first, so reentry from CancelWithShutdown
		 * is a no-op.
		 */
		void OnSessionFinished(FSendAndReplySession& Session);

		/**
		 * Start the frontend call for the head of PendingCreates. No-op when the
		 * queue is empty or the head is already in flight, so enqueue and
		 * resolution paths may call it unconditionally. On frontend failure the
		 * head is rejected and the next request started; on success the head
		 * waits for OnConversationUpdated to deliver a novel conversation id.
		 */
		void StartNextPendingCreate();

		TWeakObjectPtr<UAIAssistantInstance> Owner;
		TWeakPtr<FWebApplication> CurrentWebApplication;
		// Owns sessions; HandleWebApplicationShutdown drains them with a shutdown error.
		TArray<TSharedRef<FSendAndReplySession>> InFlightSessions;
		// FIFO of CreateConversation requests; only the head is in flight. Game
		// thread only, like the rest of this state. Drained with an error on
		// shutdown.
		TArray<TSharedPtr<FPendingConversationCreate>> PendingCreates;
		// Every conversation id observed in a MessagesUpdated event. A pending
		// create only resolves on an id NOT in this set: the new conversation's id
		// is novel by definition, so updates from previously observed conversations
		// (e.g. another agent's in-flight generation) cannot steal the promise.
		TSet<FString> KnownConversationIds;

		friend class FSendAndReplySession;
	};
}
