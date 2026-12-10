// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantMessages.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

#include "AIAssistantConversationTypes.h"
#include "AIAssistantWebApi.h"

namespace UE::AIAssistant
{
	FAddMessageToConversationOptions CreateUserMessage(
		const FString& VisiblePrompt, const FString& HiddenContext)
	{
		FAddMessageToConversationOptions Options;
		auto& Message = Options.Message;
		Message.MessageRole = EMessageRole::User;
		auto& MessageContent = Message.MessageContent;
		for (const auto& PromptAndVisible : {
				TPair<const FString&, bool>(VisiblePrompt, true),
				TPair<const FString&, bool>(HiddenContext, false),
			})
		{
			const auto& Prompt = PromptAndVisible.Key;
			bool bVisible = PromptAndVisible.Value;
			if (Prompt.IsEmpty()) continue;

			auto& MessageContentItem = MessageContent.Emplace_GetRef();
			MessageContentItem.bVisibleToUser = bVisible;
			MessageContentItem.ContentType = EMessageContentType::Text;
			MessageContentItem.Content.Emplace<FTextMessageContent>();
			MessageContentItem.Content.Get<FTextMessageContent>().Text = Prompt;
		}
		return MoveTemp(Options);
	}

	FAddMessageToConversationOptions CreateUserMessage(
		const TArray<FAIAssistantContentItem>& Content, const FString& HiddenContext)
	{
		FAddMessageToConversationOptions Options;
		auto& Message = Options.Message;
		Message.MessageRole = EMessageRole::User;
		auto& MessageContent = Message.MessageContent;

		for (const FAIAssistantContentItem& Item : Content)   // visible items, authored order
		{
			// Skip empty text items, matching the text-only CreateUserMessage overload.
			if (Item.Type == EAIAssistantContentItemType::Text && Item.Text.IsEmpty())
			{
				continue;
			}
			auto& Block = MessageContent.Emplace_GetRef();
			Block.bVisibleToUser = true;
			if (Item.Type == EAIAssistantContentItemType::Image)
			{
				Block.ContentType = EMessageContentType::Image;
				Block.Content.Emplace<FImageMessageContent>();
				FImageMessageContent& Img = Block.Content.Get<FImageMessageContent>();
				Img.MimeType = Item.MimeType;
				Img.Data = Item.Data;
			}
			else
			{
				Block.ContentType = EMessageContentType::Text;
				Block.Content.Emplace<FTextMessageContent>();
				Block.Content.Get<FTextMessageContent>().Text = Item.Text;
			}
		}
		if (!HiddenContext.IsEmpty())   // trailing hidden text block
		{
			auto& Block = MessageContent.Emplace_GetRef();
			Block.bVisibleToUser = false;
			Block.ContentType = EMessageContentType::Text;
			Block.Content.Emplace<FTextMessageContent>();
			Block.Content.Get<FTextMessageContent>().Text = HiddenContext;
		}
		return MoveTemp(Options);
	}
}
