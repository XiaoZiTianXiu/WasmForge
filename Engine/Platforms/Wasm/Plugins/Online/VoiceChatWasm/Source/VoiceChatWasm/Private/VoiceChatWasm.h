// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/MpscQueue.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "VoiceChat.h"

class FVoiceChatWasmUser;

enum class EVoiceChatWasmEventKind : uint8
{
	SignalingConnected = 1,
	SignalingDisconnected = 2,
	ChannelJoined = 3,
	ChannelExited = 4,
	PlayerAdded = 5,
	PlayerRemoved = 6,
	PlayerTalking = 7,
	CallStats = 8,
	DevicesChanged = 9,
	OutboundSignal = 10
};

struct FVoiceChatWasmEvent
{
	int32 UserId = 0;
	EVoiceChatWasmEventKind Kind = EVoiceChatWasmEventKind::SignalingDisconnected;
	int32 Code = 0;
	bool bFlag = false;
	FString JsonPayload;
};

struct FVoiceChatWasmAudioEvent
{
	int32 UserId = 0;
	int32 TapKind = 0; // 0: RecordSamples, 1: AfterCaptureRead, 2: BeforeCaptureSent, 3: BeforeRecvMixed, 4: BeforeRecvUnmixed
	int32 SampleRate = 48000;
	int32 Channels = 1;
	FString ChannelName;
	FString PlayerName;
	TArray<int16> Samples;
};

class FVoiceChatWasm final
	: public TSharedFromThis<FVoiceChatWasm, ESPMode::ThreadSafe>
	, public IVoiceChat
{
public:
	FVoiceChatWasm();
	virtual ~FVoiceChatWasm() override;

	FVoiceChatWasm(const FVoiceChatWasm&) = delete;
	FVoiceChatWasm& operator=(const FVoiceChatWasm&) = delete;

	// ~Begin IVoiceChat Interface
	virtual bool Initialize() override;
	virtual void Initialize(const FOnVoiceChatInitializeCompleteDelegate& Delegate) override;
	virtual bool Uninitialize() override;
	virtual void Uninitialize(const FOnVoiceChatUninitializeCompleteDelegate& Delegate) override;
	virtual bool IsInitialized() const override;
	virtual void Connect(const FOnVoiceChatConnectCompleteDelegate& Delegate) override;
	virtual void Disconnect(const FOnVoiceChatDisconnectCompleteDelegate& Delegate) override;
	virtual bool IsConnecting() const override;
	virtual bool IsConnected() const override;
	virtual FOnVoiceChatConnectedDelegate& OnVoiceChatConnected() override { return OnVoiceChatConnectedDelegate; }
	virtual FOnVoiceChatDisconnectedDelegate& OnVoiceChatDisconnected() override { return OnVoiceChatDisconnectedDelegate; }
	virtual FOnVoiceChatReconnectedDelegate& OnVoiceChatReconnected() override { return OnVoiceChatReconnectedDelegate; }
	virtual IVoiceChatUser* CreateUser() override;
	virtual void ReleaseUser(IVoiceChatUser* VoiceChatUser) override;
	// ~End IVoiceChat Interface

	// ~Begin IVoiceChatUser Interface
	using IVoiceChatUser::RegisterOnVoiceChatAfterCaptureAudioReadDelegate;
	using IVoiceChatUser::RegisterOnVoiceChatBeforeCaptureAudioSentDelegate;

	virtual void SetSetting(const FString& Name, const FString& Value) override;
	virtual FString GetSetting(const FString& Name) override;
	virtual void SetAudioInputVolume(float Volume) override;
	virtual void SetAudioOutputVolume(float Volume) override;
	virtual float GetAudioInputVolume() const override;
	virtual float GetAudioOutputVolume() const override;
	virtual void SetAudioInputDeviceMuted(bool bIsMuted) override;
	virtual void SetAudioOutputDeviceMuted(bool bIsMuted) override;
	virtual bool GetAudioInputDeviceMuted() const override;
	virtual bool GetAudioOutputDeviceMuted() const override;
	virtual TArray<FVoiceChatDeviceInfo> GetAvailableInputDeviceInfos() const override;
	virtual TArray<FVoiceChatDeviceInfo> GetAvailableOutputDeviceInfos() const override;
	virtual FOnVoiceChatAvailableAudioDevicesChangedDelegate& OnVoiceChatAvailableAudioDevicesChanged() override { return OnVoiceChatAvailableAudioDevicesChangedDelegate; }
	virtual void SetInputDeviceId(const FString& InputDeviceId) override;
	virtual void SetOutputDeviceId(const FString& OutputDeviceId) override;
	virtual FVoiceChatDeviceInfo GetInputDeviceInfo() const override;
	virtual FVoiceChatDeviceInfo GetOutputDeviceInfo() const override;
	virtual FVoiceChatDeviceInfo GetDefaultInputDeviceInfo() const override;
	virtual FVoiceChatDeviceInfo GetDefaultOutputDeviceInfo() const override;
	virtual void Login(FPlatformUserId PlatformId, const FString& PlayerName, const FString& Credentials, const FOnVoiceChatLoginCompleteDelegate& Delegate) override;
	virtual void Logout(const FOnVoiceChatLogoutCompleteDelegate& Delegate) override;
	virtual bool IsLoggingIn() const override;
	virtual bool IsLoggedIn() const override;
	virtual FOnVoiceChatLoggedInDelegate& OnVoiceChatLoggedIn() override;
	virtual FOnVoiceChatLoggedOutDelegate& OnVoiceChatLoggedOut() override;
	virtual FString GetLoggedInPlayerName() const override;
	virtual void BlockPlayers(const TArray<FString>& PlayerNames) override;
	virtual void UnblockPlayers(const TArray<FString>& PlayerNames) override;
	virtual void JoinChannel(const FString& ChannelName, const FString& ChannelCredentials, EVoiceChatChannelType ChannelType, const FOnVoiceChatChannelJoinCompleteDelegate& Delegate, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties = TOptional<FVoiceChatChannel3dProperties>()) override;
	virtual void LeaveChannel(const FString& ChannelName, const FOnVoiceChatChannelLeaveCompleteDelegate& Delegate) override;
	virtual FOnVoiceChatChannelJoinedDelegate& OnVoiceChatChannelJoined() override;
	virtual FOnVoiceChatChannelExitedDelegate& OnVoiceChatChannelExited() override;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual FOnVoiceChatCallStatsUpdatedDelegate& OnVoiceChatCallStatsUpdated() override;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	virtual FOnVoiceChatCallStatsUpdatedDelegate2& OnVoiceChatCallStatsUpdated2() override;
	virtual TOptional<FVoiceChatCallStats> GetChannelCallStats(const FString& ChannelName) const override;
	virtual void Set3DPosition(const FString& ChannelName, const FVector& Position) override;
	virtual TArray<FString> GetChannels() const override;
	virtual TArray<FString> GetPlayersInChannel(const FString& ChannelName) const override;
	virtual EVoiceChatChannelType GetChannelType(const FString& ChannelName) const override;
	virtual FOnVoiceChatPlayerAddedDelegate& OnVoiceChatPlayerAdded() override;
	virtual FOnVoiceChatPlayerRemovedDelegate& OnVoiceChatPlayerRemoved() override;
	virtual bool IsPlayerTalking(const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerTalkingUpdatedDelegate& OnVoiceChatPlayerTalkingUpdated() override;
	virtual void SetPlayerMuted(const FString& PlayerName, bool bMuted) override;
	virtual bool IsPlayerMuted(const FString& PlayerName) const override;
	virtual void SetChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName, bool bAudioMuted) override;
	virtual bool IsChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerMuteUpdatedDelegate& OnVoiceChatPlayerMuteUpdated() override;
	virtual void SetPlayerVolume(const FString& PlayerName, float Volume) override;
	virtual float GetPlayerVolume(const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerVolumeUpdatedDelegate& OnVoiceChatPlayerVolumeUpdated() override;
	virtual void TransmitToAllChannels() override;
	virtual void TransmitToNoChannels() override;
	virtual void TransmitToSpecificChannels(const TSet<FString>& ChannelNames) override;
	virtual EVoiceChatTransmitMode GetTransmitMode() const override;
	virtual TSet<FString> GetTransmitChannels() const override;
	virtual FDelegateHandle StartRecording(const FOnVoiceChatRecordSamplesAvailableDelegate::FDelegate& Delegate) override;
	virtual void StopRecording(FDelegateHandle Handle) override;
	virtual FDelegateHandle RegisterOnVoiceChatAfterCaptureAudioReadDelegate(const FOnVoiceChatAfterCaptureAudioReadDelegate2::FDelegate& Delegate) override;
	virtual void UnregisterOnVoiceChatAfterCaptureAudioReadDelegate(FDelegateHandle Handle) override;
	virtual FDelegateHandle RegisterOnVoiceChatBeforeCaptureAudioSentDelegate(const FOnVoiceChatBeforeCaptureAudioSentDelegate2::FDelegate& Delegate) override;
	virtual void UnregisterOnVoiceChatBeforeCaptureAudioSentDelegate(FDelegateHandle Handle) override;
	virtual FDelegateHandle RegisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate) override;
	virtual void UnregisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(FDelegateHandle Handle) override;
	virtual FDelegateHandle RegisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate) override;
	virtual void UnregisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(FDelegateHandle Handle) override;
	virtual FString InsecureGetLoginToken(const FString& PlayerName) override;
	virtual FString InsecureGetJoinToken(const FString& ChannelName, EVoiceChatChannelType ChannelType, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties = TOptional<FVoiceChatChannel3dProperties>()) override;
	// ~End IVoiceChatUser Interface

	// Internal helpers for FVoiceChatWasmUser and browser callbacks
	const FString& GetConfiguredSignalingUrl() const { return ConfiguredSignalingUrl; }
	const FString& GetConfiguredIceServersJson() const { return ConfiguredIceServersJson; }
	bool IsUrlAllowed(const FString& Url) const;
	TArray<FVoiceChatDeviceInfo> GetCachedInputDevices() const;
	TArray<FVoiceChatDeviceInfo> GetCachedOutputDevices() const;
	void NotifyConnectionResult(const FVoiceChatResult& Result);
	void NotifyDisconnected(const FVoiceChatResult& Reason);
	void NotifyReconnected();

	static void EnqueueBrowserEvent(TUniquePtr<FVoiceChatWasmEvent>&& Event);
	static void EnqueueAudioEvent(TUniquePtr<FVoiceChatWasmAudioEvent>&& Event);
	static void RunOnBrowserThreadSync(void (*Func)(void*), void* Arg = nullptr);
	static void RunOnBrowserThreadAsync(TUniqueFunction<void()>&& Task);
	static double AddressOf(const void* Pointer);
	static TArray<ANSICHAR> ToUtf8(const FString& Text);

private:
	enum class EInitializationState : uint8
	{
		Uninitialized,
		Initializing,
		Initialized,
		Uninitializing
	};

	enum class EConnectionState : uint8
	{
		Disconnected,
		Connecting,
		Connected,
		Disconnecting
	};

	FVoiceChatWasmUser& GetSingleUser();
	const FVoiceChatWasmUser& GetSingleUser() const;
	bool GameThreadTick(float DeltaTime);
	void UpdateCachedDevicesFromJson(const FString& JsonPayload);

	EInitializationState InitState = EInitializationState::Uninitialized;
	EConnectionState ConnectionState = EConnectionState::Disconnected;

	FString ConfiguredSignalingUrl;
	FString ConfiguredIceServersJson;
	bool bDisableDomainAllowlist = false;

	int32 NextUserId = 1;
	TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> VoiceChatUsers;
	TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> ReleasedVoiceChatUsers;
	TSharedPtr<FVoiceChatWasmUser, ESPMode::ThreadSafe> SingleUser;

	mutable FCriticalSection DevicesLock;
	TArray<FVoiceChatDeviceInfo> CachedInputDevices;
	TArray<FVoiceChatDeviceInfo> CachedOutputDevices;

	FTSTicker::FDelegateHandle TickHandle;

	FOnVoiceChatConnectedDelegate OnVoiceChatConnectedDelegate;
	FOnVoiceChatDisconnectedDelegate OnVoiceChatDisconnectedDelegate;
	FOnVoiceChatReconnectedDelegate OnVoiceChatReconnectedDelegate;
	FOnVoiceChatAvailableAudioDevicesChangedDelegate OnVoiceChatAvailableAudioDevicesChangedDelegate;

	TArray<FOnVoiceChatConnectCompleteDelegate> PendingConnectDelegates;
	TArray<FOnVoiceChatDisconnectCompleteDelegate> PendingDisconnectDelegates;
};
