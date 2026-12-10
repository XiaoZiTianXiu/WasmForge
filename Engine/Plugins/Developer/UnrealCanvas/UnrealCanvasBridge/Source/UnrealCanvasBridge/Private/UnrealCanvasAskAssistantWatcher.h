// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AIAssistantConversationTypes.h"
#include "UnrealCanvasAskAssistantWatcher.generated.h"

/**
 * Tracks which in-editor AI Assistant (EDA) conversations are currently
 * generating, by subscribing to UAIAssistantInstance::OnConversationUpdated
 * (Started → busy; Complete/Stopped → idle).
 *
 * The AskAssistant MCP tool checks this before sending: injecting a message
 * into a conversation that's mid-generation corrupts the agent's
 * tool_use/tool_result sequence (Anthropic 400 "tool_use ids without
 * tool_result" / "duplicate tool_response"), so while the assistant is busy
 * the tool REFUSES the send and returns an error, leaving the in-flight turn
 * to finish. Process-lifetime singleton, bound lazily on first use.
 */
UCLASS()
class UUnrealCanvasAskAssistantWatcher : public UObject
{
	GENERATED_BODY()

public:
	/** Lazily create + bind the singleton and return it (rooted for the process). */
	static UUnrealCanvasAskAssistantWatcher* Get();

	/** True when the conversation is mid-generation. Empty id → false. */
	bool IsGenerating(const FString& ConversationId) const;

	/** True when ANY conversation is generating. The EDA is single-active-
	 *  operation, so this is "is the assistant busy" for the send-guard and the
	 *  GetAssistantStatus tool. */
	bool IsBusy() const;

private:
	UFUNCTION()
	void HandleConversationUpdated(const FString& ConversationId, EAIAssistantConversationUpdateType UpdateType);

	TSet<FString> GeneratingIds;
};
