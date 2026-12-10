// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chat/SocialChatMessage.h"

FString FSocialUserChatMessage::GetSourceName() const
{
	if (FromUser.IsValid())
	{
		return FromUser->GetDisplayName();
	}
	else
	{
		return TEXT("(source name unavailable)");
	}
}