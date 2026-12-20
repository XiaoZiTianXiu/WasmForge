// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VoiceChatWasmUser.h"
#include "VoiceChatWasm.h"
#include "VoiceChatWasmLog.h"
#include "VoiceChatErrors.h"

#include "Dom/JsonObject.h"
#include "IWebSocket.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WebSocketsModule.h"

extern "C"
{
	int wasm_voicechat_connect(int UserId, double SignalingUrlPtr, double IceServersJsonPtr);
	void wasm_voicechat_disconnect(int UserId);
	void wasm_voicechat_login(int UserId, double PlayerNamePtr, double CredentialsPtr);
	void wasm_voicechat_logout(int UserId);
	void wasm_voicechat_release_user(int UserId);
	void wasm_voicechat_join_channel(int UserId, double ChannelPtr, double CredentialsPtr, int ChannelType, double PropsJsonPtr);
	void wasm_voicechat_leave_channel(int UserId, double ChannelPtr);
	void wasm_voicechat_set_input_device(int UserId, double DeviceIdPtr);
	void wasm_voicechat_set_output_device(int UserId, double DeviceIdPtr);
	void wasm_voicechat_set_input_state(int UserId, int bMuted, double Volume, int bAEC, int bNS, int bAGC);
	void wasm_voicechat_set_output_state(int UserId, int bMuted, double Volume);
	void wasm_voicechat_set_transmit_state(int UserId, double ChannelsJsonPtr, int TransmitMode);
	void wasm_voicechat_set_peer_audio(int UserId, double ChannelPtr, double PlayerPtr, int bMuted, double Volume);
	void wasm_voicechat_set_3d_position(int UserId, double ChannelPtr, double X, double Y, double Z);
	void wasm_voicechat_set_peer_position(int UserId, double ChannelPtr, double PlayerPtr, double X, double Y, double Z);
	void wasm_voicechat_handle_signal(int UserId, double JsonPtr);
	void wasm_voicechat_set_audio_tap(int UserId, int bEnabled);
}

namespace
{
	FString SerializeJsonObject(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	TSharedPtr<FJsonObject> ParseJsonObject(const FString& Text)
	{
		if (Text.IsEmpty() || !Text.TrimStart().StartsWith(TEXT("{")))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Obj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
		{
			return Obj;
		}
		return nullptr;
	}

	FString AttenuationToString(EVoiceChatAttenuationModel Model)
	{
		switch (Model)
		{
		case EVoiceChatAttenuationModel::None:
			return TEXT("none");
		case EVoiceChatAttenuationModel::LinearByDistance:
			return TEXT("linear");
		case EVoiceChatAttenuationModel::ExponentialByDistance:
			return TEXT("exponential");
		case EVoiceChatAttenuationModel::InverseByDistance:
		default:
			return TEXT("inverse");
		}
	}

	FVoiceChatResult MakeVoiceError(EVoiceChatResult Code, const FString& ErrorCode, const FString& ErrorDesc = FString())
	{
		return FVoiceChatResult::CreateError(TEXT("errors.com.epicgames.voicechat.wasm"), Code, ErrorCode, ErrorDesc);
	}

	FVoiceChatResult MakeVoiceError(EVoiceChatResult Code, const FString& ErrorCode, int32 NumericCode, const FString& ErrorDesc)
	{
		const FString Desc = ErrorDesc.IsEmpty() ? FString::Printf(TEXT("code=%d"), NumericCode) : FString::Printf(TEXT("%s (code=%d)"), *ErrorDesc, NumericCode);
		return FVoiceChatResult::CreateError(TEXT("errors.com.epicgames.voicechat.wasm"), Code, ErrorCode, Desc);
	}
}

FVoiceChatWasmUser::FVoiceChatWasmUser(FVoiceChatWasm& InOwner, int32 InUserId)
	: Owner(InOwner)
	, UserId(InUserId)
{
}

FVoiceChatWasmUser::~FVoiceChatWasmUser()
{
	CloseUESignalingSocket();
	const int32 Id = UserId;
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id]()
	{
		wasm_voicechat_release_user(Id);
	});
}

void FVoiceChatWasmUser::SetSetting(const FString& Name, const FString& Value)
{
	Settings.Add(Name, Value);

	if (Name.Equals(TEXT("HardwareAEC"), ESearchCase::IgnoreCase))
	{
		bEchoCancellation = Value.ToBool();
		ApplyInputStateToBrowser();
	}
	else if (Name.Equals(TEXT("NoiseSuppression"), ESearchCase::IgnoreCase))
	{
		bNoiseSuppression = Value.ToBool();
		ApplyInputStateToBrowser();
	}
	else if (Name.Equals(TEXT("AutomaticGainControl"), ESearchCase::IgnoreCase))
	{
		bAutomaticGainControl = Value.ToBool();
		ApplyInputStateToBrowser();
	}
	else if (Name.Equals(TEXT("UE_MixerRoute"), ESearchCase::IgnoreCase))
	{
		bMixerRoute = Value.ToBool();
		UpdateAudioTapEnabled();
	}
	else if (Name.Equals(TEXT("NotListening"), ESearchCase::IgnoreCase))
	{
		FString ChannelName;
		FString Enabled;
		if (Value.Split(TEXT(":"), &ChannelName, &Enabled))
		{
			if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
			{
				const bool bNewNotListening = Enabled.ToBool();
				if (Session->bIsNotListening != bNewNotListening)
				{
					Session->bIsNotListening = bNewNotListening;
					ApplyTransmitStateToBrowser();
					for (const TPair<FString, FChannelParticipantState>& Pair : Session->Participants)
					{
						if (Pair.Key != Session->LocalParticipantName)
						{
							ApplyPeerAudioToBrowser(ChannelName, Pair.Key);
						}
					}
				}
			}
		}
	}
	else if (Name.Equals(TEXT("IncomingSignal"), ESearchCase::IgnoreCase))
	{
		const int32 Id = UserId;
		TArray<ANSICHAR> JsonUtf8 = FVoiceChatWasm::ToUtf8(Value);
		FVoiceChatWasm::RunOnBrowserThreadAsync([Id, JsonUtf8 = MoveTemp(JsonUtf8)]()
		{
			wasm_voicechat_handle_signal(Id, FVoiceChatWasm::AddressOf(JsonUtf8.GetData()));
		});
	}
	else if (Name.Equals(TEXT("PeerPosition"), ESearchCase::IgnoreCase))
	{
		// Expected format: "ChannelName:PlayerName:X,Y,Z"
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(":"), false);
		if (Parts.Num() == 3)
		{
			TArray<FString> Coords;
			Parts[2].ParseIntoArray(Coords, TEXT(","), true);
			if (Coords.Num() == 3)
			{
				const double X = FCString::Atod(*Coords[0]);
				const double Y = FCString::Atod(*Coords[1]);
				const double Z = FCString::Atod(*Coords[2]);
				const int32 Id = UserId;
				TArray<ANSICHAR> ChannelUtf8 = FVoiceChatWasm::ToUtf8(Parts[0]);
				TArray<ANSICHAR> PlayerUtf8 = FVoiceChatWasm::ToUtf8(Parts[1]);
				FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelUtf8 = MoveTemp(ChannelUtf8), PlayerUtf8 = MoveTemp(PlayerUtf8), X, Y, Z]()
				{
					wasm_voicechat_set_peer_position(
						Id,
						FVoiceChatWasm::AddressOf(ChannelUtf8.GetData()),
						FVoiceChatWasm::AddressOf(PlayerUtf8.GetData()),
						X, Y, Z);
				});
			}
		}
	}
}

FString FVoiceChatWasmUser::GetSetting(const FString& Name)
{
	if (Name.Equals(TEXT("HardwareAEC"), ESearchCase::IgnoreCase))
	{
		return LexToString(bEchoCancellation);
	}
	if (Name.Equals(TEXT("NoiseSuppression"), ESearchCase::IgnoreCase))
	{
		return LexToString(bNoiseSuppression);
	}
	if (Name.Equals(TEXT("AutomaticGainControl"), ESearchCase::IgnoreCase))
	{
		return LexToString(bAutomaticGainControl);
	}
	if (Name.Equals(TEXT("UE_MixerRoute"), ESearchCase::IgnoreCase))
	{
		return LexToString(bMixerRoute);
	}
	if (const FString* Found = Settings.Find(Name))
	{
		return *Found;
	}
	return FString();
}

void FVoiceChatWasmUser::SetAudioInputVolume(float Volume)
{
	const float Clamped = FMath::Clamp(Volume, 0.0f, 2.0f);
	if (!FMath::IsNearlyEqual(InputVolume, Clamped))
	{
		InputVolume = Clamped;
		ApplyInputStateToBrowser();
	}
}

void FVoiceChatWasmUser::SetAudioOutputVolume(float Volume)
{
	const float Clamped = FMath::Clamp(Volume, 0.0f, 2.0f);
	if (!FMath::IsNearlyEqual(OutputVolume, Clamped))
	{
		OutputVolume = Clamped;
		ApplyOutputStateToBrowser();
	}
}

float FVoiceChatWasmUser::GetAudioInputVolume() const
{
	return InputVolume;
}

float FVoiceChatWasmUser::GetAudioOutputVolume() const
{
	return OutputVolume;
}

void FVoiceChatWasmUser::SetAudioInputDeviceMuted(bool bIsMuted)
{
	if (bInputMuted != bIsMuted)
	{
		bInputMuted = bIsMuted;
		ApplyInputStateToBrowser();
	}
}

void FVoiceChatWasmUser::SetAudioOutputDeviceMuted(bool bIsMuted)
{
	if (bOutputMuted != bIsMuted)
	{
		bOutputMuted = bIsMuted;
		ApplyOutputStateToBrowser();
	}
}

bool FVoiceChatWasmUser::GetAudioInputDeviceMuted() const
{
	return bInputMuted;
}

bool FVoiceChatWasmUser::GetAudioOutputDeviceMuted() const
{
	return bOutputMuted;
}

TArray<FVoiceChatDeviceInfo> FVoiceChatWasmUser::GetAvailableInputDeviceInfos() const
{
	return Owner.GetCachedInputDevices();
}

TArray<FVoiceChatDeviceInfo> FVoiceChatWasmUser::GetAvailableOutputDeviceInfos() const
{
	return Owner.GetCachedOutputDevices();
}

FOnVoiceChatAvailableAudioDevicesChangedDelegate& FVoiceChatWasmUser::OnVoiceChatAvailableAudioDevicesChanged()
{
	return Owner.OnVoiceChatAvailableAudioDevicesChanged();
}

void FVoiceChatWasmUser::SetInputDeviceId(const FString& InputDeviceId)
{
	SelectedInputDevice.Reset();
	if (!InputDeviceId.IsEmpty())
	{
		for (const FVoiceChatDeviceInfo& Info : GetAvailableInputDeviceInfos())
		{
			if (Info.Id == InputDeviceId)
			{
				SelectedInputDevice = Info;
				break;
			}
		}
		if (!SelectedInputDevice.IsSet())
		{
			FVoiceChatDeviceInfo Custom;
			Custom.Id = InputDeviceId;
			Custom.DisplayName = InputDeviceId;
			SelectedInputDevice = Custom;
		}
	}

	const int32 Id = UserId;
	TArray<ANSICHAR> DeviceUtf8 = FVoiceChatWasm::ToUtf8(SelectedInputDevice.IsSet() ? SelectedInputDevice->Id : FString());
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, DeviceUtf8 = MoveTemp(DeviceUtf8)]()
	{
		wasm_voicechat_set_input_device(Id, FVoiceChatWasm::AddressOf(DeviceUtf8.GetData()));
	});
}

void FVoiceChatWasmUser::SetOutputDeviceId(const FString& OutputDeviceId)
{
	SelectedOutputDevice.Reset();
	if (!OutputDeviceId.IsEmpty())
	{
		for (const FVoiceChatDeviceInfo& Info : GetAvailableOutputDeviceInfos())
		{
			if (Info.Id == OutputDeviceId)
			{
				SelectedOutputDevice = Info;
				break;
			}
		}
		if (!SelectedOutputDevice.IsSet())
		{
			FVoiceChatDeviceInfo Custom;
			Custom.Id = OutputDeviceId;
			Custom.DisplayName = OutputDeviceId;
			SelectedOutputDevice = Custom;
		}
	}

	const int32 Id = UserId;
	TArray<ANSICHAR> DeviceUtf8 = FVoiceChatWasm::ToUtf8(SelectedOutputDevice.IsSet() ? SelectedOutputDevice->Id : FString());
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, DeviceUtf8 = MoveTemp(DeviceUtf8)]()
	{
		wasm_voicechat_set_output_device(Id, FVoiceChatWasm::AddressOf(DeviceUtf8.GetData()));
	});
}

FVoiceChatDeviceInfo FVoiceChatWasmUser::GetInputDeviceInfo() const
{
	return SelectedInputDevice.IsSet() ? SelectedInputDevice.GetValue() : GetDefaultInputDeviceInfo();
}

FVoiceChatDeviceInfo FVoiceChatWasmUser::GetOutputDeviceInfo() const
{
	return SelectedOutputDevice.IsSet() ? SelectedOutputDevice.GetValue() : GetDefaultOutputDeviceInfo();
}

FVoiceChatDeviceInfo FVoiceChatWasmUser::GetDefaultInputDeviceInfo() const
{
	const TArray<FVoiceChatDeviceInfo> Devices = GetAvailableInputDeviceInfos();
	return Devices.Num() > 0 ? Devices[0] : FVoiceChatDeviceInfo{ TEXT("Default Browser Microphone"), TEXT("default") };
}

FVoiceChatDeviceInfo FVoiceChatWasmUser::GetDefaultOutputDeviceInfo() const
{
	const TArray<FVoiceChatDeviceInfo> Devices = GetAvailableOutputDeviceInfos();
	return Devices.Num() > 0 ? Devices[0] : FVoiceChatDeviceInfo{ TEXT("Default Browser Output"), TEXT("default") };
}

void FVoiceChatWasmUser::Login(FPlatformUserId PlatformId, const FString& PlayerName, const FString& Credentials, const FOnVoiceChatLoginCompleteDelegate& Delegate)
{
	if (!Owner.IsInitialized())
	{
		Delegate.ExecuteIfBound(PlayerName, VoiceChat::Errors::NotInitialized());
		return;
	}
	if (!Owner.IsConnected())
	{
		Delegate.ExecuteIfBound(PlayerName, VoiceChat::Errors::NotConnected());
		return;
	}
	if (LoginState == ELoginState::LoggedIn)
	{
		if (PlayerName == LoggedInPlayerName)
		{
			Delegate.ExecuteIfBound(PlayerName, FVoiceChatResult::CreateSuccess());
		}
		else
		{
			Delegate.ExecuteIfBound(PlayerName, VoiceChat::Errors::OtherUserLoggedIn());
		}
		return;
	}
	if (LoginState == ELoginState::LoggingIn)
	{
		Delegate.ExecuteIfBound(PlayerName, VoiceChat::Errors::AlreadyInProgress());
		return;
	}
	if (PlayerName.IsEmpty())
	{
		Delegate.ExecuteIfBound(PlayerName, VoiceChat::Errors::InvalidArgument(TEXT("PlayerName empty")));
		return;
	}

	LoginPlatformId = PlatformId;
	LoggedInPlayerName = PlayerName;
	LoginCredentials = Credentials;
	LoginState = ELoginState::LoggedIn;

	const int32 Id = UserId;
	TArray<ANSICHAR> PlayerUtf8 = FVoiceChatWasm::ToUtf8(PlayerName);
	TArray<ANSICHAR> CredsUtf8 = FVoiceChatWasm::ToUtf8(Credentials);
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, PlayerUtf8 = MoveTemp(PlayerUtf8), CredsUtf8 = MoveTemp(CredsUtf8)]()
	{
		wasm_voicechat_login(
			Id,
			FVoiceChatWasm::AddressOf(PlayerUtf8.GetData()),
			FVoiceChatWasm::AddressOf(CredsUtf8.GetData()));
	});

	ApplyInputStateToBrowser();
	ApplyOutputStateToBrowser();
	ApplyTransmitStateToBrowser();

	Delegate.ExecuteIfBound(LoggedInPlayerName, FVoiceChatResult::CreateSuccess());
	OnVoiceChatLoggedInDelegate.Broadcast(LoggedInPlayerName);
}

void FVoiceChatWasmUser::Logout(const FOnVoiceChatLogoutCompleteDelegate& Delegate)
{
	if (!Owner.IsInitialized())
	{
		Delegate.ExecuteIfBound(FString(), VoiceChat::Errors::NotInitialized());
		return;
	}
	if (LoginState != ELoginState::LoggedIn && LoginState != ELoginState::LoggingOut)
	{
		Delegate.ExecuteIfBound(FString(), VoiceChat::Errors::NotLoggedIn());
		return;
	}

	const FString PreviousPlayerName = LoggedInPlayerName;
	LoginState = ELoginState::LoggingOut;

	TArray<FString> JoinedChannelNames;
	ChannelSessions.GenerateKeyArray(JoinedChannelNames);
	for (const FString& ChannelName : JoinedChannelNames)
	{
		if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
		{
			if (Session->JoinDelegate.IsBound())
			{
				Session->JoinDelegate.Execute(ChannelName, VoiceChat::Errors::NotLoggedIn());
				Session->JoinDelegate.Unbind();
			}
			for (const FOnVoiceChatChannelLeaveCompleteDelegate& LeaveDel : Session->LeaveDelegates)
			{
				LeaveDel.ExecuteIfBound(ChannelName, FVoiceChatResult::CreateSuccess());
			}
			if (Session->JoinState == EChannelJoinState::Joined)
			{
				OnVoiceChatChannelExitedDelegate.Broadcast(ChannelName, FVoiceChatResult::CreateSuccess());
			}
		}
	}
	ChannelSessions.Reset();
	GlobalParticipants.Reset();
	CloseUESignalingSocket();

	const int32 Id = UserId;
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id]()
	{
		wasm_voicechat_logout(Id);
	});

	LoggedInPlayerName.Empty();
	LoginCredentials.Empty();
	LoginPlatformId = PLATFORMUSERID_NONE;
	LoginState = ELoginState::LoggedOut;

	Delegate.ExecuteIfBound(PreviousPlayerName, FVoiceChatResult::CreateSuccess());
	OnVoiceChatLoggedOutDelegate.Broadcast(PreviousPlayerName);
}

bool FVoiceChatWasmUser::IsLoggingIn() const
{
	return LoginState == ELoginState::LoggingIn;
}

bool FVoiceChatWasmUser::IsLoggedIn() const
{
	return LoginState == ELoginState::LoggedIn;
}

FString FVoiceChatWasmUser::GetLoggedInPlayerName() const
{
	return IsLoggedIn() ? LoggedInPlayerName : FString();
}

void FVoiceChatWasmUser::BlockPlayers(const TArray<FString>& PlayerNames)
{
	if (!IsLoggedIn())
	{
		return;
	}
	for (const FString& Name : PlayerNames)
	{
		FParticipantState& Participant = GetOrAddParticipant(Name);
		if (!Participant.bBlocked)
		{
			Participant.bBlocked = true;
			ApplyAllChannelPeerAudio(Name);
		}
	}
}

void FVoiceChatWasmUser::UnblockPlayers(const TArray<FString>& PlayerNames)
{
	if (!IsLoggedIn())
	{
		return;
	}
	for (const FString& Name : PlayerNames)
	{
		FParticipantState& Participant = GetOrAddParticipant(Name);
		if (Participant.bBlocked)
		{
			Participant.bBlocked = false;
			ApplyAllChannelPeerAudio(Name);
		}
	}
}

void FVoiceChatWasmUser::JoinChannel(const FString& ChannelName, const FString& ChannelCredentials, EVoiceChatChannelType ChannelType, const FOnVoiceChatChannelJoinCompleteDelegate& Delegate, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties)
{
	if (!Owner.IsInitialized())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotInitialized());
		return;
	}
	if (!Owner.IsConnected())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotConnected());
		return;
	}
	if (!IsLoggedIn())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotLoggedIn());
		return;
	}
	if (ChannelName.IsEmpty())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::InvalidArgument(TEXT("ChannelName empty")));
		return;
	}

	FChannelSession& Session = ChannelSessions.FindOrAdd(ChannelName);
	if (Session.JoinState == EChannelJoinState::Joined)
	{
		Delegate.ExecuteIfBound(ChannelName, FVoiceChatResult::CreateSuccess());
		return;
	}
	if (Session.JoinState == EChannelJoinState::Joining)
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::ChannelJoinInProgress());
		return;
	}
	if (Session.JoinState == EChannelJoinState::Leaving)
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::ChannelLeaveInProgress());
		return;
	}

	// Check optional signalingUrl inside ChannelCredentials JSON against allowlist.
	FString EffectiveCredentials = ChannelCredentials;
	if (TSharedPtr<FJsonObject> CredsObj = ParseJsonObject(ChannelCredentials))
	{
		FString CredsSignalingUrl;
		if (CredsObj->TryGetStringField(TEXT("signalingUrl"), CredsSignalingUrl) && !CredsSignalingUrl.IsEmpty())
		{
			if (!Owner.IsUrlAllowed(CredsSignalingUrl))
			{
				ChannelSessions.Remove(ChannelName);
				Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotPermitted());
				return;
			}
			if (GetSetting(TEXT("SignalingTransport")).Equals(TEXT("UEWebSocket"), ESearchCase::IgnoreCase) && !UESignalingSocket.IsValid())
			{
				OpenUESignalingSocket(CredsSignalingUrl);
			}
		}
		FString OverrideUser;
		if (CredsObj->TryGetStringField(TEXT("overrideUserId"), OverrideUser) && !OverrideUser.IsEmpty())
		{
			Session.LocalParticipantName = OverrideUser;
		}
	}
	if (Session.LocalParticipantName.IsEmpty())
	{
		Session.LocalParticipantName = LoggedInPlayerName;
	}

	Session.ChannelName = ChannelName;
	Session.ChannelType = ChannelType;
	Session.Properties3D = Channel3dProperties;
	Session.JoinState = EChannelJoinState::Joining;
	Session.JoinDelegate = Delegate;

	const FVoiceChatChannel3dProperties Props = Channel3dProperties.Get(FVoiceChatChannel3dProperties{
		EVoiceChatAttenuationModel::InverseByDistance,
		100.0f,
		10000.0f,
		1.0f
	});

	TSharedRef<FJsonObject> PropsObj = MakeShared<FJsonObject>();
	PropsObj->SetStringField(TEXT("attenuationModel"), AttenuationToString(Props.AttenuationModel));
	PropsObj->SetNumberField(TEXT("minDistance"), Props.MinDistance);
	PropsObj->SetNumberField(TEXT("maxDistance"), Props.MaxDistance);
	PropsObj->SetNumberField(TEXT("rolloff"), Props.Rolloff);
	PropsObj->SetStringField(TEXT("localPlayer"), Session.LocalParticipantName);
	if (!Owner.GetConfiguredSignalingUrl().IsEmpty())
	{
		PropsObj->SetStringField(TEXT("fallbackSignalingUrl"), Owner.GetConfiguredSignalingUrl());
	}
	if (GetSetting(TEXT("SignalingTransport")).Equals(TEXT("UEWebSocket"), ESearchCase::IgnoreCase))
	{
		PropsObj->SetBoolField(TEXT("ueSignaling"), true);
	}
	const FString PropsJson = SerializeJsonObject(PropsObj);

	const int32 Id = UserId;
	const int32 TypeInt = static_cast<int32>(ChannelType);
	TArray<ANSICHAR> ChannelUtf8 = FVoiceChatWasm::ToUtf8(ChannelName);
	TArray<ANSICHAR> CredsUtf8 = FVoiceChatWasm::ToUtf8(EffectiveCredentials);
	TArray<ANSICHAR> PropsUtf8 = FVoiceChatWasm::ToUtf8(PropsJson);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelUtf8 = MoveTemp(ChannelUtf8), CredsUtf8 = MoveTemp(CredsUtf8), TypeInt, PropsUtf8 = MoveTemp(PropsUtf8)]()
	{
		wasm_voicechat_join_channel(
			Id,
			FVoiceChatWasm::AddressOf(ChannelUtf8.GetData()),
			FVoiceChatWasm::AddressOf(CredsUtf8.GetData()),
			TypeInt,
			FVoiceChatWasm::AddressOf(PropsUtf8.GetData()));
	});

	ApplyTransmitStateToBrowser();
}

void FVoiceChatWasmUser::LeaveChannel(const FString& ChannelName, const FOnVoiceChatChannelLeaveCompleteDelegate& Delegate)
{
	if (!Owner.IsInitialized())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotInitialized());
		return;
	}
	if (!Owner.IsConnected())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotConnected());
		return;
	}
	if (!IsLoggedIn())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotLoggedIn());
		return;
	}
	if (ChannelName.IsEmpty())
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::InvalidArgument());
		return;
	}

	FChannelSession* Session = ChannelSessions.Find(ChannelName);
	if (!Session || (Session->JoinState != EChannelJoinState::Joined && Session->JoinState != EChannelJoinState::Leaving))
	{
		Delegate.ExecuteIfBound(ChannelName, VoiceChat::Errors::NotInChannel());
		return;
	}

	Session->LeaveDelegates.Add(Delegate);
	if (Session->JoinState == EChannelJoinState::Leaving)
	{
		return;
	}

	Session->JoinState = EChannelJoinState::Leaving;

	const int32 Id = UserId;
	TArray<ANSICHAR> ChannelUtf8 = FVoiceChatWasm::ToUtf8(ChannelName);
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelUtf8 = MoveTemp(ChannelUtf8)]()
	{
		wasm_voicechat_leave_channel(Id, FVoiceChatWasm::AddressOf(ChannelUtf8.GetData()));
	});
}

TOptional<FVoiceChatCallStats> FVoiceChatWasmUser::GetChannelCallStats(const FString& ChannelName) const
{
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		if (Session->JoinState == EChannelJoinState::Joined)
		{
			return Session->CallStats;
		}
	}
	return {};
}

void FVoiceChatWasmUser::Set3DPosition(const FString& ChannelName, const FVector& Position)
{
	if (!Owner.IsInitialized() || !IsLoggedIn())
	{
		return;
	}
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		if (Session->ChannelType != EVoiceChatChannelType::Positional || Session->JoinState != EChannelJoinState::Joined)
		{
			return;
		}
	}
	else
	{
		return;
	}

	const int32 Id = UserId;
	const double PosX = Position.X;
	const double PosY = Position.Y;
	const double PosZ = Position.Z;
	TArray<ANSICHAR> ChannelUtf8 = FVoiceChatWasm::ToUtf8(ChannelName);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelUtf8 = MoveTemp(ChannelUtf8), PosX, PosY, PosZ]()
	{
		wasm_voicechat_set_3d_position(Id, FVoiceChatWasm::AddressOf(ChannelUtf8.GetData()), PosX, PosY, PosZ);
	});
}

TArray<FString> FVoiceChatWasmUser::GetChannels() const
{
	TArray<FString> Result;
	for (const TPair<FString, FChannelSession>& Pair : ChannelSessions)
	{
		if (Pair.Value.JoinState == EChannelJoinState::Joined)
		{
			Result.Add(Pair.Key);
		}
	}
	return Result;
}

TArray<FString> FVoiceChatWasmUser::GetPlayersInChannel(const FString& ChannelName) const
{
	TArray<FString> Result;
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		Session->Participants.GenerateKeyArray(Result);
	}
	return Result;
}

EVoiceChatChannelType FVoiceChatWasmUser::GetChannelType(const FString& ChannelName) const
{
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		return Session->ChannelType;
	}
	return EVoiceChatChannelType::NonPositional;
}

bool FVoiceChatWasmUser::IsPlayerTalking(const FString& PlayerName) const
{
	if (const FParticipantState* Participant = GlobalParticipants.Find(PlayerName))
	{
		return Participant->bTalking;
	}
	return false;
}

void FVoiceChatWasmUser::SetPlayerMuted(const FString& PlayerName, bool bMuted)
{
	if (!IsLoggedIn())
	{
		return;
	}

	FParticipantState& Participant = GetOrAddParticipant(PlayerName);
	if (Participant.bMuted != bMuted)
	{
		Participant.bMuted = bMuted;
		ApplyAllChannelPeerAudio(PlayerName);

		for (const TPair<FString, FChannelSession>& Pair : ChannelSessions)
		{
			if (Pair.Value.JoinState == EChannelJoinState::Joined && Pair.Value.Participants.Contains(PlayerName))
			{
				OnVoiceChatPlayerMuteUpdatedDelegate.Broadcast(Pair.Key, PlayerName, bMuted);
			}
		}
	}
}

bool FVoiceChatWasmUser::IsPlayerMuted(const FString& PlayerName) const
{
	if (!IsLoggedIn())
	{
		return false;
	}
	if (const FParticipantState* Participant = GlobalParticipants.Find(PlayerName))
	{
		return Participant->bMuted;
	}
	return false;
}

void FVoiceChatWasmUser::SetChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName, bool bAudioMuted)
{
	if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		if (FChannelParticipantState* ChannelParticipant = Session->Participants.Find(PlayerName))
		{
			if (ChannelParticipant->bMutedInChannel != bAudioMuted)
			{
				ChannelParticipant->bMutedInChannel = bAudioMuted;
				ApplyPeerAudioToBrowser(ChannelName, PlayerName);
				OnVoiceChatPlayerMuteUpdatedDelegate.Broadcast(ChannelName, PlayerName, IsEffectivePlayerMuted(ChannelName, PlayerName));
			}
		}
	}
}

bool FVoiceChatWasmUser::IsChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName) const
{
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		if (const FChannelParticipantState* ChannelParticipant = Session->Participants.Find(PlayerName))
		{
			return ChannelParticipant->bMutedInChannel;
		}
	}
	return false;
}

void FVoiceChatWasmUser::SetPlayerVolume(const FString& PlayerName, float Volume)
{
	FParticipantState& Participant = GetOrAddParticipant(PlayerName);
	const float Clamped = FMath::Clamp(Volume, 0.0f, 2.0f);
	if (!FMath::IsNearlyEqual(Participant.Volume, Clamped))
	{
		Participant.Volume = Clamped;
		ApplyAllChannelPeerAudio(PlayerName);

		for (const TPair<FString, FChannelSession>& Pair : ChannelSessions)
		{
			if (Pair.Value.JoinState == EChannelJoinState::Joined && Pair.Value.Participants.Contains(PlayerName))
			{
				OnVoiceChatPlayerVolumeUpdatedDelegate.Broadcast(Pair.Key, PlayerName, Clamped);
			}
		}
	}
}

float FVoiceChatWasmUser::GetPlayerVolume(const FString& PlayerName) const
{
	if (const FParticipantState* Participant = GlobalParticipants.Find(PlayerName))
	{
		return Participant->Volume;
	}
	return 1.0f;
}

void FVoiceChatWasmUser::TransmitToAllChannels()
{
	if (TransmitMode != EVoiceChatTransmitMode::All)
	{
		TransmitMode = EVoiceChatTransmitMode::All;
		TransmitChannels.Reset();
		ApplyTransmitStateToBrowser();
	}
}

void FVoiceChatWasmUser::TransmitToNoChannels()
{
	if (TransmitMode != EVoiceChatTransmitMode::None)
	{
		TransmitMode = EVoiceChatTransmitMode::None;
		TransmitChannels.Reset();
		ApplyTransmitStateToBrowser();
	}
}

void FVoiceChatWasmUser::TransmitToSpecificChannels(const TSet<FString>& ChannelNames)
{
	if (TransmitMode != EVoiceChatTransmitMode::SpecificChannels ||
		!TransmitChannels.Difference(ChannelNames).IsEmpty() ||
		!ChannelNames.Difference(TransmitChannels).IsEmpty())
	{
		TransmitMode = EVoiceChatTransmitMode::SpecificChannels;
		TransmitChannels = ChannelNames;
		ApplyTransmitStateToBrowser();
	}
}

TSet<FString> FVoiceChatWasmUser::GetTransmitChannels() const
{
	return TransmitMode == EVoiceChatTransmitMode::SpecificChannels ? TransmitChannels : TSet<FString>();
}

FDelegateHandle FVoiceChatWasmUser::StartRecording(const FOnVoiceChatRecordSamplesAvailableDelegate::FDelegate& Delegate)
{
	FDelegateHandle Handle;
	{
		FScopeLock Lock(&AudioDelegatesLock);
		Handle = OnVoiceChatRecordSamplesAvailableDelegate.Add(Delegate);
	}
	UpdateAudioTapEnabled();
	return Handle;
}

void FVoiceChatWasmUser::StopRecording(FDelegateHandle Handle)
{
	{
		FScopeLock Lock(&AudioDelegatesLock);
		OnVoiceChatRecordSamplesAvailableDelegate.Remove(Handle);
	}
	UpdateAudioTapEnabled();
}

FDelegateHandle FVoiceChatWasmUser::RegisterOnVoiceChatAfterCaptureAudioReadDelegate(const FOnVoiceChatAfterCaptureAudioReadDelegate2::FDelegate& Delegate)
{
	FDelegateHandle Handle;
	{
		FScopeLock Lock(&AudioDelegatesLock);
		Handle = OnVoiceChatAfterCaptureAudioReadDelegate.Add(Delegate);
	}
	UpdateAudioTapEnabled();
	return Handle;
}

void FVoiceChatWasmUser::UnregisterOnVoiceChatAfterCaptureAudioReadDelegate(FDelegateHandle Handle)
{
	{
		FScopeLock Lock(&AudioDelegatesLock);
		OnVoiceChatAfterCaptureAudioReadDelegate.Remove(Handle);
	}
	UpdateAudioTapEnabled();
}

FDelegateHandle FVoiceChatWasmUser::RegisterOnVoiceChatBeforeCaptureAudioSentDelegate(const FOnVoiceChatBeforeCaptureAudioSentDelegate2::FDelegate& Delegate)
{
	FDelegateHandle Handle;
	{
		FScopeLock Lock(&AudioDelegatesLock);
		Handle = OnVoiceChatBeforeCaptureAudioSentDelegate.Add(Delegate);
	}
	UpdateAudioTapEnabled();
	return Handle;
}

void FVoiceChatWasmUser::UnregisterOnVoiceChatBeforeCaptureAudioSentDelegate(FDelegateHandle Handle)
{
	{
		FScopeLock Lock(&AudioDelegatesLock);
		OnVoiceChatBeforeCaptureAudioSentDelegate.Remove(Handle);
	}
	UpdateAudioTapEnabled();
}

FDelegateHandle FVoiceChatWasmUser::RegisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate)
{
	FDelegateHandle Handle;
	{
		FScopeLock Lock(&AudioDelegatesLock);
		Handle = OnVoiceChatBeforeRecvMixedAudioRenderedDelegate.Add(Delegate);
	}
	UpdateAudioTapEnabled();
	return Handle;
}

void FVoiceChatWasmUser::UnregisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(FDelegateHandle Handle)
{
	{
		FScopeLock Lock(&AudioDelegatesLock);
		OnVoiceChatBeforeRecvMixedAudioRenderedDelegate.Remove(Handle);
	}
	UpdateAudioTapEnabled();
}

FDelegateHandle FVoiceChatWasmUser::RegisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate)
{
	FDelegateHandle Handle;
	{
		FScopeLock Lock(&AudioDelegatesLock);
		Handle = OnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate.Add(Delegate);
	}
	UpdateAudioTapEnabled();
	return Handle;
}

void FVoiceChatWasmUser::UnregisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(FDelegateHandle Handle)
{
	{
		FScopeLock Lock(&AudioDelegatesLock);
		OnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate.Remove(Handle);
	}
	UpdateAudioTapEnabled();
}

FString FVoiceChatWasmUser::InsecureGetLoginToken(const FString& PlayerName)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("playerName"), PlayerName);
	Obj->SetBoolField(TEXT("insecure"), true);
	return SerializeJsonObject(Obj);
}

FString FVoiceChatWasmUser::InsecureGetJoinToken(const FString& ChannelName, EVoiceChatChannelType ChannelType, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("channelName"), ChannelName);
	Obj->SetStringField(TEXT("channelType"), LexToString(ChannelType));
	if (!Owner.GetConfiguredSignalingUrl().IsEmpty())
	{
		Obj->SetStringField(TEXT("signalingUrl"), Owner.GetConfiguredSignalingUrl());
	}
	if (Channel3dProperties.IsSet())
	{
		const FVoiceChatChannel3dProperties& Props = Channel3dProperties.GetValue();
		Obj->SetStringField(TEXT("attenuationModel"), AttenuationToString(Props.AttenuationModel));
		Obj->SetNumberField(TEXT("minDistance"), Props.MinDistance);
		Obj->SetNumberField(TEXT("maxDistance"), Props.MaxDistance);
		Obj->SetNumberField(TEXT("rolloff"), Props.Rolloff);
	}
	Obj->SetBoolField(TEXT("insecure"), true);
	return SerializeJsonObject(Obj);
}

void FVoiceChatWasmUser::ConnectSignaling(const FOnVoiceChatConnectCompleteDelegate& Delegate)
{
	FString EffectiveUrl = GetSetting(TEXT("SignalingUrl"));
	if (EffectiveUrl.IsEmpty())
	{
		EffectiveUrl = Owner.GetConfiguredSignalingUrl();
	}

	if (!EffectiveUrl.IsEmpty() && !Owner.IsUrlAllowed(EffectiveUrl))
	{
		Owner.NotifyConnectionResult(VoiceChat::Errors::NotPermitted());
		Delegate.ExecuteIfBound(VoiceChat::Errors::NotPermitted());
		return;
	}

	PendingConnectDelegates.Add(Delegate);

	if (GetSetting(TEXT("SignalingTransport")).Equals(TEXT("UEWebSocket"), ESearchCase::IgnoreCase) && !EffectiveUrl.IsEmpty())
	{
		OpenUESignalingSocket(EffectiveUrl);
	}

	const int32 Id = UserId;
	TArray<ANSICHAR> UrlUtf8 = FVoiceChatWasm::ToUtf8(EffectiveUrl);
	FString IceJson = GetSetting(TEXT("IceServers"));
	if (IceJson.IsEmpty())
	{
		IceJson = Owner.GetConfiguredIceServersJson();
	}
	TArray<ANSICHAR> IceUtf8 = FVoiceChatWasm::ToUtf8(IceJson);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, UrlUtf8 = MoveTemp(UrlUtf8), IceUtf8 = MoveTemp(IceUtf8)]()
	{
		wasm_voicechat_connect(
			Id,
			FVoiceChatWasm::AddressOf(UrlUtf8.GetData()),
			FVoiceChatWasm::AddressOf(IceUtf8.GetData()));
	});
}

void FVoiceChatWasmUser::DisconnectSignaling(const FOnVoiceChatDisconnectCompleteDelegate& Delegate)
{
	PendingDisconnectDelegates.Add(Delegate);
	CloseUESignalingSocket();

	TArray<FString> Channels;
	ChannelSessions.GenerateKeyArray(Channels);
	for (const FString& ChannelName : Channels)
	{
		if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
		{
			if (Session->JoinDelegate.IsBound())
			{
				Session->JoinDelegate.Execute(ChannelName, VoiceChat::Errors::NotConnected());
				Session->JoinDelegate.Unbind();
			}
			for (const FOnVoiceChatChannelLeaveCompleteDelegate& LeaveDel : Session->LeaveDelegates)
			{
				LeaveDel.ExecuteIfBound(ChannelName, FVoiceChatResult::CreateSuccess());
			}
			if (Session->JoinState == EChannelJoinState::Joined)
			{
				OnVoiceChatChannelExitedDelegate.Broadcast(ChannelName, FVoiceChatResult::CreateSuccess());
			}
		}
	}
	ChannelSessions.Reset();
	GlobalParticipants.Reset();

	if (LoginState == ELoginState::LoggedIn)
	{
		const FString PrevName = LoggedInPlayerName;
		LoggedInPlayerName.Empty();
		LoginState = ELoginState::LoggedOut;
		OnVoiceChatLoggedOutDelegate.Broadcast(PrevName);
	}

	const int32 Id = UserId;
	FVoiceChatWasm::RunOnBrowserThreadAsync([Id]()
	{
		wasm_voicechat_disconnect(Id);
	});

	TArray<FOnVoiceChatDisconnectCompleteDelegate> Delegates = MoveTemp(PendingDisconnectDelegates);
	for (const FOnVoiceChatDisconnectCompleteDelegate& CompleteDel : Delegates)
	{
		CompleteDel.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
	}
}

void FVoiceChatWasmUser::OnOwnerUninitialized()
{
	CloseUESignalingSocket();
	for (FOnVoiceChatConnectCompleteDelegate& Del : PendingConnectDelegates)
	{
		Del.ExecuteIfBound(VoiceChat::Errors::NotInitialized());
	}
	PendingConnectDelegates.Reset();
	for (FOnVoiceChatDisconnectCompleteDelegate& Del : PendingDisconnectDelegates)
	{
		Del.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
	}
	PendingDisconnectDelegates.Reset();
	ChannelSessions.Reset();
	GlobalParticipants.Reset();
	LoggedInPlayerName.Empty();
	LoginState = ELoginState::LoggedOut;
}

void FVoiceChatWasmUser::HandleBrowserEvent(const FVoiceChatWasmEvent& Event)
{
	TSharedPtr<FJsonObject> Obj = ParseJsonObject(Event.JsonPayload);

	switch (Event.Kind)
	{
	case EVoiceChatWasmEventKind::SignalingConnected:
	{
		FVoiceChatResult Result = FVoiceChatResult::CreateSuccess();
		if (!Event.bFlag)
		{
			FString ErrMsg;
			if (Obj.IsValid())
			{
				Obj->TryGetStringField(TEXT("error"), ErrMsg);
			}
			Result = MakeVoiceError(EVoiceChatResult::ConnectionFailure, TEXT("signaling_connect_failed"), ErrMsg);
		}

		Owner.NotifyConnectionResult(Result);
		TArray<FOnVoiceChatConnectCompleteDelegate> Delegates = MoveTemp(PendingConnectDelegates);
		for (const FOnVoiceChatConnectCompleteDelegate& Del : Delegates)
		{
			Del.ExecuteIfBound(Result);
		}
		break;
	}
	case EVoiceChatWasmEventKind::SignalingDisconnected:
	{
		FString Reason;
		bool bReconnecting = false;
		if (Obj.IsValid())
		{
			Obj->TryGetStringField(TEXT("reason"), Reason);
			Obj->TryGetBoolField(TEXT("reconnecting"), bReconnecting);
		}
		if (bReconnecting)
		{
			Owner.NotifyReconnected();
		}
		else
		{
			const FVoiceChatResult DisconnectReason = Event.bFlag
				? FVoiceChatResult::CreateSuccess()
				: MakeVoiceError(EVoiceChatResult::ConnectionFailure, TEXT("signaling_disconnected"), Event.Code, Reason);
			Owner.NotifyDisconnected(DisconnectReason);
		}
		break;
	}
	case EVoiceChatWasmEventKind::ChannelJoined:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		FChannelSession* Session = ChannelSessions.Find(ChannelName);
		if (!Session)
		{
			break;
		}

		if (Event.bFlag)
		{
			Session->JoinState = EChannelJoinState::Joined;
			if (Session->JoinDelegate.IsBound())
			{
				FOnVoiceChatChannelJoinCompleteDelegate Del = Session->JoinDelegate;
				Session->JoinDelegate.Unbind();
				Del.Execute(ChannelName, FVoiceChatResult::CreateSuccess());
			}
			OnVoiceChatChannelJoinedDelegate.Broadcast(ChannelName);

			// Add local participant if not already present
			if (!Session->Participants.Contains(Session->LocalParticipantName))
			{
				FChannelParticipantState& LocalParticipant = Session->Participants.Add(Session->LocalParticipantName);
				LocalParticipant.PlayerName = Session->LocalParticipantName;
				GetOrAddParticipant(Session->LocalParticipantName);
				OnVoiceChatPlayerAddedDelegate.Broadcast(ChannelName, Session->LocalParticipantName);
			}
		}
		else
		{
			FString ErrMsg;
			Obj->TryGetStringField(TEXT("error"), ErrMsg);
			const FVoiceChatResult Result = MakeVoiceError(EVoiceChatResult::ConnectionFailure, TEXT("channel_join_failed"), Event.Code, ErrMsg);
			FOnVoiceChatChannelJoinCompleteDelegate Del = Session->JoinDelegate;
			ChannelSessions.Remove(ChannelName);
			Del.ExecuteIfBound(ChannelName, Result);
		}
		break;
	}
	case EVoiceChatWasmEventKind::ChannelExited:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		FString Reason;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		Obj->TryGetStringField(TEXT("reason"), Reason);

		FChannelSession* Session = ChannelSessions.Find(ChannelName);
		if (!Session)
		{
			break;
		}

		const FVoiceChatResult Result = Event.bFlag
			? FVoiceChatResult::CreateSuccess()
			: MakeVoiceError(EVoiceChatResult::ConnectionFailure, TEXT("channel_exited"), Event.Code, Reason);

		if (Session->CallStats.IsSet())
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			OnVoiceChatCallStatsUpdatedDelegate.Broadcast(Session->CallStats.GetValue());
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			OnVoiceChatCallStatsUpdatedDelegate2.Broadcast(ChannelName, Session->CallStats.GetValue());
		}

		TArray<FString> RemovedPlayers;
		Session->Participants.GenerateKeyArray(RemovedPlayers);
		TArray<FOnVoiceChatChannelLeaveCompleteDelegate> LeaveDelegates = MoveTemp(Session->LeaveDelegates);
		FOnVoiceChatChannelJoinCompleteDelegate JoinDel = Session->JoinDelegate;
		const bool bWasJoined = (Session->JoinState == EChannelJoinState::Joined || Session->JoinState == EChannelJoinState::Leaving);

		ChannelSessions.Remove(ChannelName);

		for (const FString& PlayerName : RemovedPlayers)
		{
			OnVoiceChatPlayerRemovedDelegate.Broadcast(ChannelName, PlayerName);
		}
		if (JoinDel.IsBound())
		{
			JoinDel.Execute(ChannelName, Result);
		}
		for (const FOnVoiceChatChannelLeaveCompleteDelegate& LeaveDel : LeaveDelegates)
		{
			LeaveDel.ExecuteIfBound(ChannelName, FVoiceChatResult::CreateSuccess());
		}
		if (bWasJoined)
		{
			OnVoiceChatChannelExitedDelegate.Broadcast(ChannelName, Result);
		}
		break;
	}
	case EVoiceChatWasmEventKind::PlayerAdded:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		FString PlayerName;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		Obj->TryGetStringField(TEXT("player"), PlayerName);
		if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
		{
			if (!Session->Participants.Contains(PlayerName))
			{
				FChannelParticipantState& ChannelParticipant = Session->Participants.Add(PlayerName);
				ChannelParticipant.PlayerName = PlayerName;
				GetOrAddParticipant(PlayerName);
				ApplyPeerAudioToBrowser(ChannelName, PlayerName);
				OnVoiceChatPlayerAddedDelegate.Broadcast(ChannelName, PlayerName);
			}
		}
		break;
	}
	case EVoiceChatWasmEventKind::PlayerRemoved:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		FString PlayerName;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		Obj->TryGetStringField(TEXT("player"), PlayerName);
		if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
		{
			if (Session->Participants.Remove(PlayerName) > 0)
			{
				OnVoiceChatPlayerRemovedDelegate.Broadcast(ChannelName, PlayerName);
			}
		}
		break;
	}
	case EVoiceChatWasmEventKind::PlayerTalking:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		FString PlayerName;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		Obj->TryGetStringField(TEXT("player"), PlayerName);
		if (PlayerName.IsEmpty())
		{
			break;
		}
		const bool bTalking = Event.bFlag;

		FParticipantState& GlobalParticipant = GetOrAddParticipant(PlayerName);
		GlobalParticipant.bTalking = bTalking;

		if (!ChannelName.IsEmpty())
		{
			if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
			{
				if (FChannelParticipantState* ChannelParticipant = Session->Participants.Find(PlayerName))
				{
					ChannelParticipant->bTalking = bTalking;
				}
			}
			OnVoiceChatPlayerTalkingUpdatedDelegate.Broadcast(ChannelName, PlayerName, bTalking);
		}
		else
		{
			for (TPair<FString, FChannelSession>& Pair : ChannelSessions)
			{
				if (Pair.Value.JoinState == EChannelJoinState::Joined)
				{
					if (FChannelParticipantState* ChannelParticipant = Pair.Value.Participants.Find(PlayerName))
					{
						ChannelParticipant->bTalking = bTalking;
						OnVoiceChatPlayerTalkingUpdatedDelegate.Broadcast(Pair.Key, PlayerName, bTalking);
					}
				}
			}
		}
		break;
	}
	case EVoiceChatWasmEventKind::CallStats:
	{
		if (!Obj.IsValid())
		{
			break;
		}
		FString ChannelName;
		Obj->TryGetStringField(TEXT("channel"), ChannelName);
		if (FChannelSession* Session = ChannelSessions.Find(ChannelName))
		{
			FVoiceChatCallStats Stats{};
			Obj->TryGetNumberField(TEXT("callLength"), Stats.CallLength);
			Obj->TryGetNumberField(TEXT("minLat"), Stats.LatencyMinMeasuredSeconds);
			Obj->TryGetNumberField(TEXT("maxLat"), Stats.LatencyMaxMeasuredSeconds);
			Obj->TryGetNumberField(TEXT("avgLat"), Stats.LatencyAverageMeasuredSeconds);
			int32 TotalPackets = 0;
			int32 LostPackets = 0;
			Obj->TryGetNumberField(TEXT("total"), TotalPackets);
			Obj->TryGetNumberField(TEXT("lost"), LostPackets);
			Stats.PacketsNumTotal = TotalPackets;
			Stats.PacketsNumLost = LostPackets;
			Session->CallStats = Stats;
		}
		break;
	}
	case EVoiceChatWasmEventKind::OutboundSignal:
	{
		if (UESignalingSocket.IsValid() && UESignalingSocket->IsConnected())
		{
			UESignalingSocket->Send(Event.JsonPayload);
		}
		else if (UESignalingSocket.IsValid())
		{
			PendingUESignals.Add(Event.JsonPayload);
		}
		break;
	}
	default:
		break;
	}
}

void FVoiceChatWasmUser::HandleAudioSamples(int32 TapKind, int32 SampleRate, int32 Channels, const FString& ChannelName, const FString& PlayerName, TArrayView<int16> Samples)
{
	FScopeLock Lock(&AudioDelegatesLock);
	switch (TapKind)
	{
	case 0:
		OnVoiceChatRecordSamplesAvailableDelegate.Broadcast(TArrayView<const int16>(Samples.GetData(), Samples.Num()), SampleRate, Channels);
		break;
	case 1:
		OnVoiceChatAfterCaptureAudioReadDelegate.Broadcast(ChannelName, Samples, SampleRate, Channels);
		break;
	case 2:
		OnVoiceChatBeforeCaptureAudioSentDelegate.Broadcast(ChannelName, TArrayView<const int16>(Samples.GetData(), Samples.Num()), SampleRate, Channels, IsPlayerTalking(LoggedInPlayerName));
		break;
	case 3:
		OnVoiceChatBeforeRecvMixedAudioRenderedDelegate.Broadcast(Samples, SampleRate, Channels, false, ChannelName, PlayerName);
		break;
	case 4:
		OnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate.Broadcast(Samples, SampleRate, Channels, false, ChannelName, PlayerName);
		break;
	default:
		break;
	}
}

void FVoiceChatWasmUser::ApplyInputStateToBrowser()
{
	const int32 Id = UserId;
	const int32 bMutedInt = bInputMuted ? 1 : 0;
	const double Vol = static_cast<double>(InputVolume);
	const int32 bAEC = bEchoCancellation ? 1 : 0;
	const int32 bNS = bNoiseSuppression ? 1 : 0;
	const int32 bAGC = bAutomaticGainControl ? 1 : 0;

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, bMutedInt, Vol, bAEC, bNS, bAGC]()
	{
		wasm_voicechat_set_input_state(Id, bMutedInt, Vol, bAEC, bNS, bAGC);
	});
}

void FVoiceChatWasmUser::ApplyOutputStateToBrowser()
{
	const int32 Id = UserId;
	const int32 bMutedInt = bOutputMuted ? 1 : 0;
	const double Vol = static_cast<double>(OutputVolume);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, bMutedInt, Vol]()
	{
		wasm_voicechat_set_output_state(Id, bMutedInt, Vol);
	});
}

void FVoiceChatWasmUser::ApplyTransmitStateToBrowser()
{
	TSet<FString> EffectiveChannels = TransmitChannels;
	EVoiceChatTransmitMode EffectiveMode = TransmitMode;

	// Any channel marked NotListening suppresses transmission to that channel.
	TArray<FString> ChannelList;
	if (EffectiveMode == EVoiceChatTransmitMode::All)
	{
		bool bHasNotListening = false;
		for (const TPair<FString, FChannelSession>& Pair : ChannelSessions)
		{
			if (Pair.Value.bIsNotListening)
			{
				bHasNotListening = true;
			}
			else
			{
				ChannelList.Add(Pair.Key);
			}
		}
		if (bHasNotListening)
		{
			EffectiveMode = EVoiceChatTransmitMode::SpecificChannels;
		}
		else
		{
			ChannelList.Reset();
		}
	}
	else if (EffectiveMode == EVoiceChatTransmitMode::SpecificChannels)
	{
		for (const FString& Chan : EffectiveChannels)
		{
			const FChannelSession* Session = ChannelSessions.Find(Chan);
			if (!Session || !Session->bIsNotListening)
			{
				ChannelList.Add(Chan);
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> JsonArray;
	for (const FString& Chan : ChannelList)
	{
		JsonArray.Add(MakeShared<FJsonValueString>(Chan));
	}
	FString ChannelsJson;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ChannelsJson);
	FJsonSerializer::Serialize(JsonArray, Writer);

	const int32 Id = UserId;
	const int32 ModeInt = static_cast<int32>(EffectiveMode);
	TArray<ANSICHAR> ChannelsUtf8 = FVoiceChatWasm::ToUtf8(ChannelsJson);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelsUtf8 = MoveTemp(ChannelsUtf8), ModeInt]()
	{
		wasm_voicechat_set_transmit_state(Id, FVoiceChatWasm::AddressOf(ChannelsUtf8.GetData()), ModeInt);
	});
}

void FVoiceChatWasmUser::ApplyPeerAudioToBrowser(const FString& ChannelName, const FString& PlayerName)
{
	const FParticipantState* Global = GlobalParticipants.Find(PlayerName);
	const bool bMuted = IsEffectivePlayerMuted(ChannelName, PlayerName);
	const double Volume = Global ? static_cast<double>(Global->Volume) : 1.0;

	const int32 Id = UserId;
	TArray<ANSICHAR> ChannelUtf8 = FVoiceChatWasm::ToUtf8(ChannelName);
	TArray<ANSICHAR> PlayerUtf8 = FVoiceChatWasm::ToUtf8(PlayerName);

	FVoiceChatWasm::RunOnBrowserThreadAsync([Id, ChannelUtf8 = MoveTemp(ChannelUtf8), PlayerUtf8 = MoveTemp(PlayerUtf8), bMuted, Volume]()
	{
		wasm_voicechat_set_peer_audio(
			Id,
			FVoiceChatWasm::AddressOf(ChannelUtf8.GetData()),
			FVoiceChatWasm::AddressOf(PlayerUtf8.GetData()),
			bMuted ? 1 : 0,
			Volume);
	});
}

void FVoiceChatWasmUser::ApplyAllChannelPeerAudio(const FString& PlayerName)
{
	for (const TPair<FString, FChannelSession>& Pair : ChannelSessions)
	{
		if (Pair.Value.Participants.Contains(PlayerName))
		{
			ApplyPeerAudioToBrowser(Pair.Key, PlayerName);
		}
	}
}

void FVoiceChatWasmUser::UpdateAudioTapEnabled()
{
	bool bNeedTap = bMixerRoute;
	if (!bNeedTap)
	{
		FScopeLock Lock(&AudioDelegatesLock);
		bNeedTap = OnVoiceChatRecordSamplesAvailableDelegate.IsBound()
			|| OnVoiceChatAfterCaptureAudioReadDelegate.IsBound()
			|| OnVoiceChatBeforeCaptureAudioSentDelegate.IsBound()
			|| OnVoiceChatBeforeRecvMixedAudioRenderedDelegate.IsBound()
			|| OnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate.IsBound();
	}

	if (bNeedTap != bAudioTapActive)
	{
		bAudioTapActive = bNeedTap;
		const int32 Id = UserId;
		const int32 EnabledInt = bNeedTap ? 1 : 0;
		FVoiceChatWasm::RunOnBrowserThreadAsync([Id, EnabledInt]()
		{
			wasm_voicechat_set_audio_tap(Id, EnabledInt);
		});
	}
}

void FVoiceChatWasmUser::OpenUESignalingSocket(const FString& Url)
{
	CloseUESignalingSocket();
	FWebSocketsModule* WebSocketsModule = FModuleManager::Get().LoadModulePtr<FWebSocketsModule>(TEXT("WebSockets"));
	if (!WebSocketsModule)
	{
		return;
	}

	UESignalingSocket = WebSocketsModule->CreateWebSocket(Url);
	TWeakPtr<FVoiceChatWasmUser, ESPMode::ThreadSafe> WeakSelf = AsShared();

	UESignalingSocket->OnConnected().AddLambda([WeakSelf]()
	{
		if (TSharedPtr<FVoiceChatWasmUser, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
		{
			TArray<FString> Queued = MoveTemp(Self->PendingUESignals);
			for (const FString& Msg : Queued)
			{
				Self->UESignalingSocket->Send(Msg);
			}
		}
	});
	UESignalingSocket->OnMessage().AddLambda([WeakSelf](const FString& Message)
	{
		if (TSharedPtr<FVoiceChatWasmUser, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
		{
			const int32 Id = Self->UserId;
			TArray<ANSICHAR> MsgUtf8 = FVoiceChatWasm::ToUtf8(Message);
			FVoiceChatWasm::RunOnBrowserThreadAsync([Id, MsgUtf8 = MoveTemp(MsgUtf8)]()
			{
				wasm_voicechat_handle_signal(Id, FVoiceChatWasm::AddressOf(MsgUtf8.GetData()));
			});
		}
	});
	UESignalingSocket->Connect();
}

void FVoiceChatWasmUser::CloseUESignalingSocket()
{
	PendingUESignals.Reset();
	if (UESignalingSocket.IsValid())
	{
		UESignalingSocket->Close();
		UESignalingSocket.Reset();
	}
}

bool FVoiceChatWasmUser::IsEffectivePlayerMuted(const FString& ChannelName, const FString& PlayerName) const
{
	if (const FChannelSession* Session = ChannelSessions.Find(ChannelName))
	{
		if (Session->bIsNotListening)
		{
			return true;
		}
		if (const FChannelParticipantState* ChannelParticipant = Session->Participants.Find(PlayerName))
		{
			if (ChannelParticipant->bMutedInChannel)
			{
				return true;
			}
		}
	}
	if (const FParticipantState* Global = GlobalParticipants.Find(PlayerName))
	{
		return Global->bMuted || Global->bBlocked;
	}
	return false;
}

FVoiceChatWasmUser::FParticipantState& FVoiceChatWasmUser::GetOrAddParticipant(const FString& PlayerName)
{
	FParticipantState& State = GlobalParticipants.FindOrAdd(PlayerName);
	if (State.PlayerName.IsEmpty())
	{
		State.PlayerName = PlayerName;
	}
	return State;
}
