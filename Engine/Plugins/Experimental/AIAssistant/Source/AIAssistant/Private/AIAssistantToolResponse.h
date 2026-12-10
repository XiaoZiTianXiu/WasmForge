// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AIAssistantMessages.h"

namespace UE::AIAssistant
{
	/**
	 * Answer a still-running tool call so the agent continues.
	 *
	 * Reported as a success: the call was dispatched and is progressing, which is
	 * not a failure.
	 *
	 * @param ToolName Tool the call was made on, as the agent named it.
	 * @param ToolCallId Call being answered.
	 * @param ConversationId Conversation the call was made in.
	 * @param bResultCanBeFetched Whether a tool the agent is offered can read a kept result
	 *        back by id. Offered, not merely registered: a project allow-list can leave the
	 *        toolset registered with every tool in it filtered out. False makes the message
	 *        stop telling the agent to ask for it.
	 */
	FAddMessageToConversationOptions CreateBackgroundedToolResponseMessage(
		const FString& ToolName, const FString& ToolCallId, const FString& ConversationId,
		bool bResultCanBeFetched);

	/**
	 * Report the outcome of a tool call that was already answered as backgrounded.
	 *
	 * A hidden user message rather than a tool response, because a tool call is
	 * answered exactly once and this call's answer has been sent.
	 *
	 * @param bResultCanBeFetched Whether a tool the agent is offered can read the kept
	 *        result back by id. Offered, not merely registered: a project allow-list can
	 *        leave the toolset registered with every tool in it filtered out. False carries
	 *        the result in the message instead, which is the only way it reaches the agent
	 *        at all when nothing can be asked for it.
	 */
	FAddMessageToConversationOptions CreateBackgroundedToolOutcomeMessage(
		const FString& ToolName, const FString& ToolCallId,
		const FString& ConversationId,
		const TValueOrError<FString, FString>& ToolResult,
		bool bResultCanBeFetched);
}
