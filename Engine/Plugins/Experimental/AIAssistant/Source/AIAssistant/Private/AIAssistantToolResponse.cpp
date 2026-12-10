// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantToolResponse.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::AIAssistant
{
	FAddMessageToConversationOptions CreateToolResponseMessage(
		const FString& ToolName,
		const FString& ToolCallId,
		const FString& ConversationId,
		const TValueOrError<FString, FString>& ToolResult)
	{
		// Create a user message to add tool responses to.
		FAddMessageToConversationOptions Options;
		Options.ConversationId.Emplace(MakeConversationId(ConversationId));
		auto& ResponseMessage = Options.Message;
		ResponseMessage.MessageRole = EMessageRole::User;
		auto& MessageContent = Options.Message.MessageContent.Emplace_GetRef();
		MessageContent.bVisibleToUser = false;
		MessageContent.ContentType = EMessageContentType::ToolResponse;
		MessageContent.Content.Emplace<FToolResponseContent>();
		auto& ToolResponse = MessageContent.Content.Get<FToolResponseContent>();
		ToolResponse.Name = ToolName;
		ToolResponse.ToolCallId = ToolCallId;
		ToolResponse.Success.Emplace(ToolResult.HasValue());
		if (*ToolResponse.Success)
		{
			ToolResponse.ResponseRawJson = ToolResult.GetValue();
		}
		else
		{
			// The Backend currently expects a response to be present, even
			// when an error occurs. This should be removed when that is fixed.
			ToolResponse.ResponseRawJson = TEXT("{}");
			ToolResponse.ErrorMessage = ToolResult.GetError();
		}
		return Options;
	}

	FAddMessageToConversationOptions CreateBackgroundedToolResponseMessage(
		const FString& ToolName, const FString& ToolCallId, const FString& ConversationId,
		const bool bResultCanBeFetched)
	{
		const TSharedRef<FJsonObject> ResponseJson = MakeShared<FJsonObject>();
		ResponseJson->SetStringField(TEXT("status"), TEXT("running"));
		// The id is the handle, named rather than any particular tool: which tools can act
		// on it depends on what is registered, and a name repeated here would be a second
		// copy of one owned elsewhere. When nothing can be asked by id, the agent is not
		// told to ask.
		ResponseJson->SetStringField(TEXT("detail"), bResultCanBeFetched
			? FString::Printf(
				TEXT("'%s' is taking a while and is still running in the background, with ")
				TEXT("id %s. Continue with other work. Its result is kept under that id, ")
				TEXT("and a later message usually reports it - but not always, so ask by ")
				TEXT("id rather than waiting indefinitely. Do not call it again for this ")
				TEXT("request."),
				*ToolName, *ToolCallId)
			: FString::Printf(
				TEXT("'%s' is taking a while and is still running in the background, with ")
				TEXT("id %s. Continue with other work; a later message will report what it ")
				TEXT("produced. Do not call it again for this request."),
				*ToolName, *ToolCallId));

		FString Response;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Response);
		FJsonSerializer::Serialize(ResponseJson, Writer);

		return CreateToolResponseMessage(
			ToolName, ToolCallId, ConversationId,
			TValueOrError<FString, FString>(MakeValue(Response)));
	}

	FAddMessageToConversationOptions CreateBackgroundedToolOutcomeMessage(
		const FString& ToolName, const FString& ToolCallId,
		const FString& ConversationId,
		const TValueOrError<FString, FString>& ToolResult,
		const bool bResultCanBeFetched)
	{
		FAddMessageToConversationOptions Options;
		Options.ConversationId.Emplace(MakeConversationId(ConversationId));
		Options.Message.MessageRole = EMessageRole::User;
		FMessageContent& MessageContent = Options.Message.MessageContent.Emplace_GetRef();
		MessageContent.bVisibleToUser = false;
		MessageContent.ContentType = EMessageContentType::Text;
		MessageContent.Content.Emplace<FTextMessageContent>();

		// Says that the call finished and how it went, but not what it produced: a tool's
		// result can be large and the agent may not need it, so it stays in the editor under
		// the call's id rather than being pushed into every conversation that backgrounds
		// one. The id is named rather than the tool that reads it, because which tools can
		// act on an id depends on what is registered.
		//
		// Unless nothing can read it back, in which case the result goes in the message
		// after all. Keeping it out is a saving only while it is still reachable; with no
		// tool to ask, holding it back would lose it - including the error a failed call
		// reported, which is the one the agent most needs.
		FString& Text = MessageContent.Content.Get<FTextMessageContent>().Text;
		if (bResultCanBeFetched)
		{
			Text = FString::Printf(
				TEXT("The backgrounded tool call '%s' (id %s) has finished. It %s. Its "
					"result is kept in the editor under that id."),
				*ToolName, *ToolCallId,
				ToolResult.HasValue() ? TEXT("succeeded") : TEXT("failed"));
			return Options;
		}
		Text = FString::Printf(
			TEXT("The backgrounded tool call '%s' (id %s) has finished. It %s"),
			*ToolName, *ToolCallId,
			ToolResult.HasValue()
				? *FString::Printf(TEXT("succeeded with result: %s"), *ToolResult.GetValue())
				: *FString::Printf(TEXT("failed with error: %s"), *ToolResult.GetError()));
		return Options;
	}
}
