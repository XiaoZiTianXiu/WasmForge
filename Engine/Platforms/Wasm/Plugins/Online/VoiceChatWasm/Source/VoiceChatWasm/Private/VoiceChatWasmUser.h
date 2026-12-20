// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "HAL/CriticalSection.h"
#include "VoiceChat.h"

class FVoiceChatWasm;
class IWebSocket;

struct FVoiceChatWasmEvent;

class FVoiceChatWasmUser final
	: public TSharedFromThis<FVoiceChatWasmUser, ESPMode::ThreadSafe>
	, public IVoiceChatUser
{
public:
	FVoiceChatWasmUser(FVoiceChatWasm& InOwner, int32 InUserId);
	virtual ~FVoiceChatWasmUser() override;

	FVoiceChatWasmUser(const FVoiceChatWasmUser&) = delete;
	FVoiceChatWasmUser& operator=(const FVoiceChatWasmUser&) = delete;

	int32 GetUserId() const { return UserId; }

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
	virtual FOnVoiceChatAvailableAudioDevicesChangedDelegate& OnVoiceChatAvailableAudioDevicesChanged() override;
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
	virtual FOnVoiceChatLoggedInDelegate& OnVoiceChatLoggedIn() override { return OnVoiceChatLoggedInDelegate; }
	virtual FOnVoiceChatLoggedOutDelegate& OnVoiceChatLoggedOut() override { return OnVoiceChatLoggedOutDelegate; }
	virtual FString GetLoggedInPlayerName() const override;
	virtual void BlockPlayers(const TArray<FString>& PlayerNames) override;
	virtual void UnblockPlayers(const TArray<FString>& PlayerNames) override;
	virtual void JoinChannel(const FString& ChannelName, const FString& ChannelCredentials, EVoiceChatChannelType ChannelType, const FOnVoiceChatChannelJoinCompleteDelegate& Delegate, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties = TOptional<FVoiceChatChannel3dProperties>()) override;
	virtual void LeaveChannel(const FString& ChannelName, const FOnVoiceChatChannelLeaveCompleteDelegate& Delegate) override;
	virtual FOnVoiceChatChannelJoinedDelegate& OnVoiceChatChannelJoined() override { return OnVoiceChatChannelJoinedDelegate; }
	virtual FOnVoiceChatChannelExitedDelegate& OnVoiceChatChannelExited() override { return OnVoiceChatChannelExitedDelegate; }
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual FOnVoiceChatCallStatsUpdatedDelegate& OnVoiceChatCallStatsUpdated() override { return OnVoiceChatCallStatsUpdatedDelegate; }
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	virtual FOnVoiceChatCallStatsUpdatedDelegate2& OnVoiceChatCallStatsUpdated2() override { return OnVoiceChatCallStatsUpdatedDelegate2; }
	virtual TOptional<FVoiceChatCallStats> GetChannelCallStats(const FString& ChannelName) const override;
	virtual void Set3DPosition(const FString& ChannelName, const FVector& Position) override;
	virtual TArray<FString> GetChannels() const override;
	virtual TArray<FString> GetPlayersInChannel(const FString& ChannelName) const override;
	virtual EVoiceChatChannelType GetChannelType(const FString& ChannelName) const override;
	virtual FOnVoiceChatPlayerAddedDelegate& OnVoiceChatPlayerAdded() override { return OnVoiceChatPlayerAddedDelegate; }
	virtual FOnVoiceChatPlayerRemovedDelegate& OnVoiceChatPlayerRemoved() override { return OnVoiceChatPlayerRemovedDelegate; }
	virtual bool IsPlayerTalking(const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerTalkingUpdatedDelegate& OnVoiceChatPlayerTalkingUpdated() override { return OnVoiceChatPlayerTalkingUpdatedDelegate; }
	virtual void SetPlayerMuted(const FString& PlayerName, bool bMuted) override;
	virtual bool IsPlayerMuted(const FString& PlayerName) const override;
	virtual void SetChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName, bool bAudioMuted) override;
	virtual bool IsChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerMuteUpdatedDelegate& OnVoiceChatPlayerMuteUpdated() override { return OnVoiceChatPlayerMuteUpdatedDelegate; }
	virtual void SetPlayerVolume(const FString& PlayerName, float Volume) override;
	virtual float GetPlayerVolume(const FString& PlayerName) const override;
	virtual FOnVoiceChatPlayerVolumeUpdatedDelegate& OnVoiceChatPlayerVolumeUpdated() override { return OnVoiceChatPlayerVolumeUpdatedDelegate; }
	virtual void TransmitToAllChannels() override;
	virtual void TransmitToNoChannels() override;
	virtual void TransmitToSpecificChannels(const TSet<FString>& ChannelNames) override;
	virtual EVoiceChatTransmitMode GetTransmitMode() const override { return TransmitMode; }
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

	void ConnectSignaling(const FOnVoiceChatConnectCompleteDelegate& Delegate);
	void DisconnectSignaling(const FOnVoiceChatDisconnectCompleteDelegate& Delegate);
	void HandleBrowserEvent(const FVoiceChatWasmEvent& Event);
	void HandleAudioSamples(int32 TapKind, int32 SampleRate, int32 Channels, const FString& ChannelName, const FString& PlayerName, TArrayView<int16> Samples);
	void OnOwnerUninitialized();

private:
	enum class ELoginState : uint8
	{
		LoggedOut,
		LoggingIn,
		LoggedIn,
		LoggingOut
	};

	enum class EChannelJoinState : uint8
	{
		NotJoined,
		Joining,
		Joined,
		Leaving
	};

	struct FParticipantState
	{
		FString PlayerName;
		bool bTalking = false;
		bool bMuted = false;
		bool bBlocked = false;
		float Volume = 1.0f;
	};

	struct FChannelParticipantState
	{
		FString PlayerName;
		bool bTalking = false;
		bool bMutedInChannel = false;
	};

	struct FChannelSession
	{
		FString ChannelName;
		FString LocalParticipantName;
		EVoiceChatChannelType ChannelType = EVoiceChatChannelType::NonPositional;
		EChannelJoinState JoinState = EChannelJoinState::NotJoined;
		TOptional<FVoiceChatChannel3dProperties> Properties3D;
		bool bIsNotListening = false;
		TMap<FString, FChannelParticipantState> Participants;
		TOptional<FVoiceChatCallStats> CallStats;
		FOnVoiceChatChannelJoinCompleteDelegate JoinDelegate;
		TArray<FOnVoiceChatChannelLeaveCompleteDelegate> LeaveDelegates;
	};

	void ApplyInputStateToBrowser();
	void ApplyOutputStateToBrowser();
	void ApplyTransmitStateToBrowser();
	void ApplyPeerAudioToBrowser(const FString& ChannelName, const FString& PlayerName);
	void ApplyAllChannelPeerAudio(const FString& PlayerName);
	void UpdateAudioTapEnabled();
	void OpenUESignalingSocket(const FString& Url);
	void CloseUESignalingSocket();
	bool IsEffectivePlayerMuted(const FString& ChannelName, const FString& PlayerName) const;
	FParticipantState& GetOrAddParticipant(const FString& PlayerName);

	FVoiceChatWasm& Owner;
	const int32 UserId = 0;

	ELoginState LoginState = ELoginState::LoggedOut;
	FPlatformUserId LoginPlatformId = PLATFORMUSERID_NONE;
	FString LoggedInPlayerName;
	FString LoginCredentials;

	float InputVolume = 1.0f;
	float OutputVolume = 1.0f;
	bool bInputMuted = false;
	bool bOutputMuted = false;
	bool bEchoCancellation = true;
	bool bNoiseSuppression = true;
	bool bAutomaticGainControl = true;
	bool bMixerRoute = false;
	bool bAudioTapActive = false;

	TOptional<FVoiceChatDeviceInfo> SelectedInputDevice;
	TOptional<FVoiceChatDeviceInfo> SelectedOutputDevice;

	EVoiceChatTransmitMode TransmitMode = EVoiceChatTransmitMode::All;
	TSet<FString> TransmitChannels;

	TMap<FString, FString> Settings;
	TMap<FString, FParticipantState> GlobalParticipants;
	TMap<FString, FChannelSession> ChannelSessions;

	TSharedPtr<IWebSocket> UESignalingSocket;
	TArray<FString> PendingUESignals;

	TArray<FOnVoiceChatConnectCompleteDelegate> PendingConnectDelegates;
	TArray<FOnVoiceChatDisconnectCompleteDelegate> PendingDisconnectDelegates;

	// Delegates
	FOnVoiceChatLoggedInDelegate OnVoiceChatLoggedInDelegate;
	FOnVoiceChatLoggedOutDelegate OnVoiceChatLoggedOutDelegate;
	FOnVoiceChatChannelJoinedDelegate OnVoiceChatChannelJoinedDelegate;
	FOnVoiceChatChannelExitedDelegate OnVoiceChatChannelExitedDelegate;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FOnVoiceChatCallStatsUpdatedDelegate OnVoiceChatCallStatsUpdatedDelegate;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	FOnVoiceChatCallStatsUpdatedDelegate2 OnVoiceChatCallStatsUpdatedDelegate2;
	FOnVoiceChatPlayerAddedDelegate OnVoiceChatPlayerAddedDelegate;
	FOnVoiceChatPlayerRemovedDelegate OnVoiceChatPlayerRemovedDelegate;
	FOnVoiceChatPlayerTalkingUpdatedDelegate OnVoiceChatPlayerTalkingUpdatedDelegate;
	FOnVoiceChatPlayerMuteUpdatedDelegate OnVoiceChatPlayerMuteUpdatedDelegate;
	FOnVoiceChatPlayerVolumeUpdatedDelegate OnVoiceChatPlayerVolumeUpdatedDelegate;

	mutable FCriticalSection AudioDelegatesLock;
	FOnVoiceChatRecordSamplesAvailableDelegate OnVoiceChatRecordSamplesAvailableDelegate;
	FOnVoiceChatAfterCaptureAudioReadDelegate2 OnVoiceChatAfterCaptureAudioReadDelegate;
	FOnVoiceChatBeforeCaptureAudioSentDelegate2 OnVoiceChatBeforeCaptureAudioSentDelegate;
	FOnVoiceChatBeforeRecvAudioRenderedDelegate OnVoiceChatBeforeRecvMixedAudioRenderedDelegate;
	FOnVoiceChatBeforeRecvAudioRenderedDelegate OnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate;
};
