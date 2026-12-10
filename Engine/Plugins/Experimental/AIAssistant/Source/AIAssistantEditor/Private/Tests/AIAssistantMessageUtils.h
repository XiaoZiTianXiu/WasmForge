// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AIAssistantConversationTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant::EditorTests
{
	FMessage MakeTextMessage(int Index, EMessageRole MessageRole, const FString& Text);
	
	FConversationId MakeConversationId(int Index);

	FMessageId MakeMessageId(int Index);

	FMessage MakeMessage(int Index, EMessageRole MessageRole);

	FMessage MakeAgentTextMessage(int Index, const FString& Text);

	FString MakeToolCallId(int MessageIndex, int ToolCallIndex);

	FToolCallContent MakeToolCallContent(
		FString Name,
		FString ArgumentsRawJson,
		TOptional<TTuple<int, int>> MessageAndToolCallIndex);

	FMessage MakeAgentToolCallMessage(int Index, const TArray<FToolCallContent>& ToolCalls);

	FMessage MakeUserTextMessage(int Index, const FString& Text);

	FToolResponseContent MakeToolResponseContent(
		FString ToolCallId,
		FString Name,
		FString ResponseRawJson,
		TOptional<bool> Success,
		TOptional<FString> ErrorMessage);

	FMessage MakeUserToolResponseMessage(
		int Index, const TArray<FToolResponseContent>& ToolResponses);

	// Build the JSON payload sent by the frontend for a conversation update event.
	// The enum overload is preferred for known update types; the string overload
	// is for tests that deliberately send an unrecognized type string.
	FString MakeConversationUpdateEventJson(const TCHAR* ConversationId);
	FString MakeConversationUpdateEventJson(
		const TCHAR* ConversationId,
		EAIAssistantConversationUpdateType UpdateType);

	FString MakeConversationUpdateEventJson(
		const TCHAR* ConversationId,
		const TCHAR* UpdateTypeString);
}

#endif  // DEV_AUTOMATION_TESTS
