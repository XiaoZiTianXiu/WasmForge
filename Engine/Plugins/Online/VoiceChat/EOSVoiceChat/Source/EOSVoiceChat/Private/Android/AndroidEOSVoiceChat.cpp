// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AndroidEOSVoiceChat.h"

#if WITH_EOSVOICECHAT

#include "AndroidEOSVoiceChatUser.h"

FAndroidEOSVoiceChat::FAndroidEOSVoiceChat(IEOSSDKManager& InSDKManager)
	: FEOSVoiceChat(InSDKManager)
{
}

IVoiceChatUser* FAndroidEOSVoiceChat::CreateUser()
{
	const FEOSVoiceChatUserRef& User = VoiceChatUsers.Emplace_GetRef(MakeShared<FAndroidEOSVoiceChatUser, ESPMode::ThreadSafe>(*this));
	return &User.Get();
}

#endif // WITH_EOSVOICECHAT