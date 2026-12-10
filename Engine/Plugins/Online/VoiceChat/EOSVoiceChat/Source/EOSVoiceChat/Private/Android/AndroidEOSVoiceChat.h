// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EOSVoiceChat.h"

#if WITH_EOSVOICECHAT

class FAndroidEOSVoiceChat : public FEOSVoiceChat
{
public:
	FAndroidEOSVoiceChat(IEOSSDKManager& InSDKManager);
	virtual ~FAndroidEOSVoiceChat() = default;

	// ~Begin IVoiceChat Interface 
	virtual IVoiceChatUser* CreateUser() override;
	// ~End IVoiceChat Interface
};

using FPlatformEOSVoiceChat = FAndroidEOSVoiceChat;

#endif // WITH_EOSVOICECHAT