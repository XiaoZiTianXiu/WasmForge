// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EOSVoiceChatUser.h"

#if WITH_EOSVOICECHAT

#include "IOSEOSVoiceChat.h"

class FIOSEOSVoiceChatUser : public FEOSVoiceChatUser
{
public:
	FIOSEOSVoiceChatUser(FEOSVoiceChat& InEOSVoiceChat);
	virtual ~FIOSEOSVoiceChatUser() = default;

	// ~Begin IVoiceChatUser
	virtual void SetSetting(const FString& Name, const FString& Value) override;
	virtual void JoinChannel(const FString& ChannelName, const FString& ChannelCredentials, EVoiceChatChannelType ChannelType, const FOnVoiceChatChannelJoinCompleteDelegate& Delegate, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties) override;
	// ~End IVoiceChatUSer

	FIOSEOSVoiceChat& GetIOSVoiceChat();

private:
    friend class FIOSEOSVoiceChat;
	void HandleVoiceChatChannelExited(const FString& ChannelName, const FVoiceChatResult& Reason);
};

#endif // WITH_EOSVOICECHAT