// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConversationChoiceNode.h"
#include "ConversationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConversationChoiceNode)

bool UConversationChoiceNode::GenerateChoice(const FConversationContext& Context, FClientConversationOptionEntry& ChoiceEntry) const
{
	FillChoice(Context, ChoiceEntry);
	return true;
}

void UConversationChoiceNode::FillChoice_Implementation(const FConversationContext& Context, FClientConversationOptionEntry& ChoiceEntry) const
{
	ChoiceEntry.ChoiceText = DefaultChoiceDisplayText;
	ChoiceEntry.ChoiceTags = ChoiceTags;
}

void UConversationChoiceNode::NotifyChoicePickedByUser(const FConversationContext& InContext, const FClientConversationOptionEntry& InClientChoice) const
{

}

