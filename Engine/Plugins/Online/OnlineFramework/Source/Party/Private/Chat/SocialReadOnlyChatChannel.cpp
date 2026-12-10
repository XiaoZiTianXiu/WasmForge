// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chat/SocialReadOnlyChatChannel.h"
#include "Interfaces/OnlinePartyInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SocialReadOnlyChatChannel)

void USocialReadOnlyChatChannel::Initialize(USocialUser* InSocialUser, const FChatRoomId& InChannelId, ESocialChannelType InSourceChannelType)
{
	SetChannelType(ESocialChannelType::General);
	SetChannelDisplayName(NSLOCTEXT("AllChatChannelNS","AllChatChannelKey","All"));
}

bool USocialReadOnlyChatChannel::SendMessage(const FString& InMessage)
{
	return false;
}
