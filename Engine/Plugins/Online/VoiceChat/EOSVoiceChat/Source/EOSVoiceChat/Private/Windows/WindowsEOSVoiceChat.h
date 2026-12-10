// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EOSVoiceChat.h"

#if WITH_EOSVOICECHAT

class FWindowsEOSVoiceChat : public FEOSVoiceChat
{
public:
	FWindowsEOSVoiceChat(IEOSSDKManager& InSDKManager);
	virtual ~FWindowsEOSVoiceChat() = default;

protected:
	virtual IEOSPlatformHandlePtr EOSPlatformCreate(EOS_Platform_Options& PlatformOptions) override;
};

using FPlatformEOSVoiceChat = FWindowsEOSVoiceChat;

#endif // WITH_EOSVOICECHAT