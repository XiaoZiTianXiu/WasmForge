// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Misc/CoreDelegates.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#include "ToolsetRegistry/DelegateHandle.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"

#include "AIAssistantConversationTypes.h"

#include "AIAssistantInstance.generated.h"

#define UE_API AIASSISTANTEDITOR_API

namespace UE::AIAssistant
{
	class FAIAssistantInstanceAccessor;
	class FAIAssistantInstanceState;
	class FWebApplication;
}

/**
 * Fires on the game thread for every conversation update the active assistant
 * panel produces (start, messages updated, complete, stopped).
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FAIAssistantOnConversationUpdated,
	const FString&, ConversationId,
	EAIAssistantConversationUpdateType, UpdateType);

/**
 * Entry point for driving the AI Assistant from external callers (Python eval
 * scripts, automation tooling, Blueprints).
 *
 * Use the static `Get()` accessor to obtain the singleton. Member UFUNCTIONs
 * drive sends and conversation fetches; the BlueprintAssignable
 * `OnConversationUpdated` delegate fires per generation round.
 *
 * The AI Assistant has a single active conversation at a time. Conversations
 * are created two ways: explicitly via `CreateConversation()` (which accepts
 * creation options and resolves with the new conversation's canonical ID), or
 * implicitly by passing an empty ConversationId to a send. Pass a
 * previously-returned ID to continue a conversation. Every send returns the
 * canonical ID the message was bound to.
 *
 * Python:
 *   inst = unreal.AIAssistantInstance.get()
 *   inst.on_conversation_updated.add_callable(
 *       lambda event: print(f"{event.update_type}: {event.conversation_id}"))
 *   reply = await inst.send_text_message_and_get_reply("", "Hello", "")
 */
UCLASS(MinimalAPI)
class UAIAssistantInstance : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Returns the singleton instance, ensuring the AI Assistant panel is open
	 * and the underlying FWebApplication is bound. Re-binds automatically if
	 * the panel is closed and reopened.
	 *
	 * @return The singleton UAIAssistantInstance. Never null; the singleton is
	 *         created on first call and kept alive via TStrongObjectPtr.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAIAssistantInstance* Get();

	/** Fires per generation round. See FAIAssistantOnConversationUpdated. */
	UPROPERTY(BlueprintAssignable, Category = "AIAssistant")
	FAIAssistantOnConversationUpdated OnConversationUpdated;

	/**
	 * Create a new conversation and resolve with its canonical id. Pass that id
	 * as InConversationId on subsequent sends to address the conversation.
	 * Concurrent calls are queued and processed one at a time.
	 *
	 * @param SystemPrompt Optional system prompt applied to the new conversation.
	 * @param DevOptionsJson Optional dev-options JSON object string (e.g.
	 *        model/context overrides) applied to the new conversation.
	 * @return Async result resolving with the new conversation's canonical id
	 *         string, or an error string on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAsyncFunctionResultString* CreateConversation(
		const FString& SystemPrompt,
		const FString& DevOptionsJson);

	/**
	 * Send a text message and resolve with the canonical conversation ID it was
	 * added to. Pass an empty InConversationId to start a new conversation;
	 * the returned ID is the freshly-minted one in that case.
	 *
	 * @param InConversationId Existing conversation ID to continue; empty to
	 *        start a new conversation.
	 * @param Message The user-visible prompt text to send.
	 * @param HiddenContext Additional context appended to the message but not
	 *        displayed to the user.
	 * @return Async result resolving with the canonical conversation ID the
	 *         message was bound to, or an error string on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAsyncFunctionResultString* SendTextMessage(
		const FString& InConversationId,
		const FString& Message,
		const FString& HiddenContext);

	/**
	 * Send a text message and resolve with the assistant's reply text once
	 * generation completes. Pass an empty InConversationId to start a new
	 * conversation. Tool-call rounds are transparent: the result fires only
	 * when an agent text message appears after the last user message.
	 *
	 * No timeout: if the agent never produces a follow-up text message and the
	 * panel stays open, the result remains pending until generation is stopped
	 * (whereupon it resolves with an error). Callers that need a bounded wait
	 * should impose their own timeout.
	 *
	 * @param InConversationId Existing conversation ID to continue; empty to
	 *        start a new conversation.
	 * @param Message The user-visible prompt text to send.
	 * @param HiddenContext Additional context appended to the message but not
	 *        displayed to the user.
	 * @return Async result resolving with the agent's reply text, or an error
	 *         string on failure or stopped generation.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAsyncFunctionResultString* SendTextMessageAndGetReply(
		const FString& InConversationId,
		const FString& Message,
		const FString& HiddenContext);

	/**
	 * Send an ordered list of content items (text and/or image) and resolve
	 * with the assistant's reply text once generation completes. Multi-modal
	 * analogue of SendTextMessageAndGetReply. The text-only path is unchanged.
	 *
	 * @param InConversationId Existing conversation ID to continue; empty to
	 *        start a new conversation.
	 * @param Content Ordered list of content items (text and/or image) to send.
	 * @param HiddenContext Additional context appended to the message but not
	 *        displayed to the user.
	 * @return Async result resolving with the agent's reply text, or an error
	 *         string on failure or stopped generation.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAsyncFunctionResultString* SendMessageAndGetReply(
		const FString& InConversationId,
		const TArray<FAIAssistantContentItem>& Content,
		const FString& HiddenContext);

	/**
	 * Resolve with the named conversation serialized as raw JSON.
	 *
	 * @param InConversationId Conversation to fetch; empty for the currently
	 *        active conversation.
	 * @return Async result resolving with the conversation as a JSON string,
	 *         or an error string on failure.
	 *
	 * Unlike the other calls, this never opens or focuses the assistant panel;
	 * it fails with the unavailable error when the panel isn't open.
	 */
	UFUNCTION(BlueprintCallable, Category = "AIAssistant")
	static UE_API UAsyncFunctionResultString* GetConversationJson(
		const FString& InConversationId);

protected:
	UE_API virtual void BeginDestroy() override;

private:
	friend class UE::AIAssistant::FAIAssistantInstanceAccessor;

	/**
	 * Register a cleanup callback against UnbindDelegate that runs Unbind()
	 * before engine teardown.
	 */
	void Bind(FSimpleMulticastDelegate& UnbindDelegate = FCoreDelegates::OnPreExit);

	/**
	 * Drain in-flight sessions, detach from the bound WebApplication's
	 * OnShutdown, and release the UnbindDelegate subscription.
	 */
	void Unbind();

	/**
	 * Subscribe the internal state to WebApplication's OnConversationUpdated
	 * and OnShutdown. If a previous WebApplication is bound, drain any sessions
	 * tied to it before rebinding.
	 */
	void BindToWebApplication(
		TSharedRef<UE::AIAssistant::FWebApplication> WebApplication);

	/**
	 * AddUObject target for the bound WebApplication's OnShutdown. Drains the
	 * state's in-flight sessions and forgets the WebApplication.
	 */
	void HandleBoundWebApplicationShutdown();

	UE::AIAssistant::FAIAssistantInstanceState& GetState() const;

	// Lazily construct and Bind() the process-wide singleton, returning it.
	// The singleton's GC root is released at engine pre-exit (see definition).
	static UAIAssistantInstance* EnsureSingleton();

	// Run UsingActiveState against the singleton's state, ensuring the state
	// is bound to the currently active WebApplication. Returns an immediate
	// error result if the panel is unavailable. bInvokePanel=false uses the
	// panel only if it is already open, without opening or focusing it.
	static UAsyncFunctionResultString* WithActiveState(
		TFunctionRef<TStrongObjectPtr<UAsyncFunctionResultString>(
			UE::AIAssistant::FAIAssistantInstanceState&)> UsingActiveState,
		bool bInvokePanel = true);

	TSharedPtr<UE::AIAssistant::FAIAssistantInstanceState> State;
	TWeakPtr<UE::AIAssistant::FWebApplication> BoundWebApplication;
	UE::ToolsetRegistry::FDelegateHandleRaii WebApplicationShutdownSubscription;
	UE::ToolsetRegistry::FDelegateHandleRaii OnPreExitSubscription;
};

#undef UE_API
