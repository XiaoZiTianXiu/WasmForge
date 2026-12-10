// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EOSVoiceChat.h"

#if WITH_EOSVOICECHAT

class FIOSEOSVoiceChat : public FEOSVoiceChat
{
public:
	FIOSEOSVoiceChat(IEOSSDKManager& InSDKManager);
	virtual ~FIOSEOSVoiceChat() = default;

	// ~Begin IVoiceChat Interface
	virtual void Initialize(const FOnVoiceChatInitializeCompleteDelegate& Delegate) override;
	virtual void Uninitialize(const FOnVoiceChatUninitializeCompleteDelegate& Delegate) override;
	virtual IVoiceChatUser* CreateUser() override;
	// ~End IVoiceChat Interface

	bool IsHardwareAECEnabled() const;
	void SetHardwareAECEnabled(bool bEnabled);
	bool IsBluetoothMicrophoneEnabled() const;
	void SetBluetoothMicrophoneEnabled(bool bEnabled);
	void EnableVoiceChat(bool bEnable);

private:
	uint VoiceChatEnableCount = 0;

	bool bEnableHardwareAEC = false;
	TOptional<bool> OverrideEnableHardwareAEC;
	bool bVoiceChatModeEnabled = false;

	bool bEnableBluetoothMicrophone = false;
	TOptional<bool> OverrideEnableBluetoothMicrophone;
	bool bBluetoothMicrophoneFeatureEnabled = false;

	FDelegateHandle ApplicationWillEnterBackgroundHandle;
	FDelegateHandle ApplicationDidEnterForegroundHandle;
	FDelegateHandle AudioRouteChangedHandle;

	void HandleApplicationHasEnteredForeground();
	void HandleAudioRouteChanged(bool);

	void UpdateVoiceChatSettings();
	bool IsUsingBuiltInSpeaker();
	void SendAECSettingToUsers(bool bEnableAEC);
	
};

using FPlatformEOSVoiceChat = FIOSEOSVoiceChat;

#endif // WITH_EOSVOICECHAT