// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantConversationTypes.h"

namespace UE::AIAssistant
{
	AIASSISTANT_API FAddMessageToConversationOptions CreateUserMessage(const FString& VisiblePrompt, const FString& HiddenContext);
	AIASSISTANT_API FAddMessageToConversationOptions CreateUserMessage(const TArray<FAIAssistantContentItem>& Content, const FString& HiddenContext);

	/**
	 * Answer a tool call with its result.
	 *
	 * ConversationId addresses the response. The frontend adds a message with no
	 * conversation to whichever conversation the user has selected, so a response
	 * that omits it reaches the wrong conversation once the user switches.
	 */
	AIASSISTANT_API FAddMessageToConversationOptions CreateToolResponseMessage(
		const FString& ToolName, const FString& ToolCallId,
		const FString& ConversationId,
		const TValueOrError<FString, FString>& ToolResult);
}
