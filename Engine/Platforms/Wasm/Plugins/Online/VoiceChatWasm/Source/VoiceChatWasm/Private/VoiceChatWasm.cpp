// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VoiceChatWasm.h"
#include "VoiceChatWasmUser.h"
#include "VoiceChatWasmLog.h"
#include "VoiceChatErrors.h"

#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeLock.h"
#include "Misc/URLRequestFilter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <atomic>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C"
{
	int wasm_voicechat_is_supported();
	int wasm_voicechat_init(double IceServersJsonPtr);
	void wasm_voicechat_shutdown();
	void wasm_voicechat_refresh_devices();
}

namespace
{
	constexpr const TCHAR* VoiceChatWasmConfigSection = TEXT("VoiceChatWasm");

	// Event bridge between BrowserMainThread JS handlers and GameThread FTSTicker.
	TMpscQueue<TUniquePtr<FVoiceChatWasmEvent>> GEventQueue;
	TMpscQueue<TUniquePtr<FVoiceChatWasmAudioEvent>> GAudioEventQueue;
	TArray<uint8> GPendingEventPayload;
	TArray<uint8> GPendingAudioPayload;
}

extern "C" EMSCRIPTEN_KEEPALIVE double WasmVoiceChat_AllocEventBuffer(int32 Size)
{
	if (Size < 0)
	{
		return -1.0;
	}
	GPendingEventPayload.SetNumUninitialized(Size);
	return Size > 0 ? FVoiceChatWasm::AddressOf(GPendingEventPayload.GetData()) : 0.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmVoiceChat_CommitEvent(int32 UserId, int32 Kind, int32 Code, int32 BoolArg)
{
	TUniquePtr<FVoiceChatWasmEvent> Event = MakeUnique<FVoiceChatWasmEvent>();
	Event->UserId = UserId;
	Event->Kind = static_cast<EVoiceChatWasmEventKind>(Kind);
	Event->Code = Code;
	Event->bFlag = (BoolArg != 0);

	if (GPendingEventPayload.Num() > 0)
	{
		const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(GPendingEventPayload.GetData()), GPendingEventPayload.Num());
		Event->JsonPayload = FString::ConstructFromPtrSize(Conv.Get(), Conv.Length());
		GPendingEventPayload.Reset();
	}

	GEventQueue.Enqueue(MoveTemp(Event));
}

extern "C" EMSCRIPTEN_KEEPALIVE double WasmVoiceChat_AllocAudioPcmBuffer(int32 ByteSize)
{
	if (ByteSize < 0)
	{
		return -1.0;
	}
	GPendingAudioPayload.SetNumUninitialized(ByteSize);
	return ByteSize > 0 ? FVoiceChatWasm::AddressOf(GPendingAudioPayload.GetData()) : 0.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmVoiceChat_CommitAudioPcm(int32 UserId, int32 TapKind, int32 SampleRate, int32 Channels, int32 ChannelLen, int32 PlayerLen)
{
	const int32 HeaderBytes = FMath::Max(0, ChannelLen) + FMath::Max(0, PlayerLen);
	if (GPendingAudioPayload.Num() < HeaderBytes)
	{
		GPendingAudioPayload.Reset();
		return;
	}

	TUniquePtr<FVoiceChatWasmAudioEvent> Event = MakeUnique<FVoiceChatWasmAudioEvent>();
	Event->UserId = UserId;
	Event->TapKind = TapKind;
	Event->SampleRate = SampleRate;
	Event->Channels = Channels;

	const ANSICHAR* Bytes = reinterpret_cast<const ANSICHAR*>(GPendingAudioPayload.GetData());
	if (ChannelLen > 0)
	{
		const FUTF8ToTCHAR ChanConv(Bytes, ChannelLen);
		Event->ChannelName = FString::ConstructFromPtrSize(ChanConv.Get(), ChanConv.Length());
	}
	if (PlayerLen > 0)
	{
		const FUTF8ToTCHAR PlayerConv(Bytes + ChannelLen, PlayerLen);
		Event->PlayerName = FString::ConstructFromPtrSize(PlayerConv.Get(), PlayerConv.Length());
	}

	const int32 PcmBytes = GPendingAudioPayload.Num() - HeaderBytes;
	const int32 NumSamples = PcmBytes / static_cast<int32>(sizeof(int16));
	if (NumSamples > 0)
	{
		Event->Samples.SetNumUninitialized(NumSamples);
		FMemory::Memcpy(Event->Samples.GetData(), GPendingAudioPayload.GetData() + HeaderBytes, static_cast<SIZE_T>(NumSamples) * sizeof(int16));
	}

	GPendingAudioPayload.Reset();
	GAudioEventQueue.Enqueue(MoveTemp(Event));
}

double FVoiceChatWasm::AddressOf(const void* Pointer)
{
	return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
}

TArray<ANSICHAR> FVoiceChatWasm::ToUtf8(const FString& Text)
{
	FTCHARToUTF8 Converted(*Text, Text.Len());
	TArray<ANSICHAR> Result;
	Result.Reserve(Converted.Length() + 1);
	Result.Append(Converted.Get(), Converted.Length());
	Result.Add('\0');
	return Result;
}

void FVoiceChatWasm::RunOnBrowserThreadSync(void (*Func)(void*), void* Arg)
{
	if (emscripten_is_main_runtime_thread())
	{
		Func(Arg);
		return;
	}
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Func, Arg);
}

void FVoiceChatWasm::RunOnBrowserThreadAsync(TUniqueFunction<void()>&& Task)
{
	if (emscripten_is_main_runtime_thread())
	{
		Task();
		return;
	}
	using FTask = TUniqueFunction<void()>;
	FTask* HeapTask = new FTask(MoveTemp(Task));
	if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
	{
		FTask* Run = static_cast<FTask*>(Arg);
		(*Run)();
		delete Run;
	}, HeapTask))
	{
		delete HeapTask;
	}
}

void FVoiceChatWasm::EnqueueBrowserEvent(TUniquePtr<FVoiceChatWasmEvent>&& Event)
{
	GEventQueue.Enqueue(MoveTemp(Event));
}

void FVoiceChatWasm::EnqueueAudioEvent(TUniquePtr<FVoiceChatWasmAudioEvent>&& Event)
{
	GAudioEventQueue.Enqueue(MoveTemp(Event));
}

FVoiceChatWasm::FVoiceChatWasm()
{
	ConfiguredIceServersJson = TEXT("[{\"urls\":\"stun:stun.l.google.com:19302\"}]");
}

FVoiceChatWasm::~FVoiceChatWasm()
{
	Uninitialize();
}

bool FVoiceChatWasm::Initialize()
{
	if (!IsInitialized())
	{
		Initialize(FOnVoiceChatInitializeCompleteDelegate());
	}
	return IsInitialized();
}

void FVoiceChatWasm::Initialize(const FOnVoiceChatInitializeCompleteDelegate& Delegate)
{
	if (InitState == EInitializationState::Initialized)
	{
		Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
		return;
	}
	if (InitState == EInitializationState::Uninitializing || InitState == EInitializationState::Initializing)
	{
		Delegate.ExecuteIfBound(VoiceChat::Errors::InvalidState());
		return;
	}

	bool bEnabled = true;
	GConfig->GetBool(VoiceChatWasmConfigSection, TEXT("bEnabled"), bEnabled, GEngineIni);
	if (!bEnabled)
	{
		Delegate.ExecuteIfBound(VoiceChat::Errors::NotEnabled());
		return;
	}

	GConfig->GetString(VoiceChatWasmConfigSection, TEXT("SignalingUrl"), ConfiguredSignalingUrl, GEngineIni);
	FString ConfigIceServers;
	if (GConfig->GetString(VoiceChatWasmConfigSection, TEXT("IceServersJson"), ConfigIceServers, GEngineIni) && !ConfigIceServers.IsEmpty())
	{
		ConfiguredIceServersJson = MoveTemp(ConfigIceServers);
	}
	GConfig->GetBool(VoiceChatWasmConfigSection, TEXT("bDisableDomainAllowlist"), bDisableDomainAllowlist, GEngineIni);
	if (!bDisableDomainAllowlist)
	{
		GConfig->GetBool(TEXT("WebSockets.Wasm"), TEXT("bDisableDomainAllowlist"), bDisableDomainAllowlist, GEngineIni);
	}

	InitState = EInitializationState::Initializing;

	TArray<ANSICHAR> IceUtf8 = ToUtf8(ConfiguredIceServersJson);
	struct FInitQuery
	{
		const TArray<ANSICHAR>* IceUtf8;
		bool bSupported = false;
	} Query{ &IceUtf8 };

	RunOnBrowserThreadSync([](void* Arg)
	{
		FInitQuery* Q = static_cast<FInitQuery*>(Arg);
		if (!wasm_voicechat_is_supported())
		{
			Q->bSupported = false;
			return;
		}
		Q->bSupported = wasm_voicechat_init(AddressOf(Q->IceUtf8->GetData())) != 0;
	}, &Query);

	if (!Query.bSupported)
	{
		InitState = EInitializationState::Uninitialized;
		UE_LOG(LogVoiceChatWasm, Warning, TEXT("VoiceChatWasm: Browser WebRTC/WebAudio APIs are unavailable."));
		Delegate.ExecuteIfBound(FVoiceChatResult::CreateError(
			TEXT("errors.com.epicgames.voicechat.wasm"),
			EVoiceChatResult::ImplementationError,
			TEXT("webrtc_unavailable"),
			TEXT("WebRTC RTCPeerConnection or AudioContext unavailable")));
		return;
	}

	if (!SingleUser.IsValid())
	{
		TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe> Created = MakeShared<FVoiceChatWasmUser, ESPMode::ThreadSafe>(*this, NextUserId++);
		VoiceChatUsers.Add(Created);
		SingleUser = Created;
	}

	if (!TickHandle.IsValid())
	{
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FVoiceChatWasm::GameThreadTick), 0.0f);
	}

	InitState = EInitializationState::Initialized;
	Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
}

bool FVoiceChatWasm::Uninitialize()
{
	Uninitialize(FOnVoiceChatUninitializeCompleteDelegate());
	return !IsInitialized();
}

void FVoiceChatWasm::Uninitialize(const FOnVoiceChatUninitializeCompleteDelegate& Delegate)
{
	if (InitState == EInitializationState::Uninitialized)
	{
		Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
		return;
	}

	InitState = EInitializationState::Uninitializing;

	if (TickHandle.IsValid())
	{
		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
	}

	TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> UsersToShutdown = MoveTemp(VoiceChatUsers);
	VoiceChatUsers.Reset();
	ReleasedVoiceChatUsers.Reset();
	SingleUser.Reset();
	for (const TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>& User : UsersToShutdown)
	{
		User->OnOwnerUninitialized();
	}

	// Drain stale queued events without broadcasting after uninitialize
	{
		TUniquePtr<FVoiceChatWasmEvent> StaleEvent;
		while (GEventQueue.Dequeue(StaleEvent)) {}
		TUniquePtr<FVoiceChatWasmAudioEvent> StaleAudio;
		while (GAudioEventQueue.Dequeue(StaleAudio)) {}
	}

	PendingConnectDelegates.Reset();
	PendingDisconnectDelegates.Reset();

	RunOnBrowserThreadSync([](void*)
	{
		wasm_voicechat_shutdown();
	});

	ConnectionState = EConnectionState::Disconnected;
	InitState = EInitializationState::Uninitialized;
	Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
}

bool FVoiceChatWasm::IsInitialized() const
{
	return InitState == EInitializationState::Initialized;
}

void FVoiceChatWasm::Connect(const FOnVoiceChatConnectCompleteDelegate& Delegate)
{
	if (!IsInitialized())
	{
		Delegate.ExecuteIfBound(VoiceChat::Errors::NotInitialized());
		return;
	}
	if (ConnectionState == EConnectionState::Connected)
	{
		Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
		return;
	}
	if (ConnectionState == EConnectionState::Connecting)
	{
		PendingConnectDelegates.Add(Delegate);
		return;
	}

	ConnectionState = EConnectionState::Connecting;
	PendingConnectDelegates.Add(Delegate);
	GetSingleUser().ConnectSignaling(FOnVoiceChatConnectCompleteDelegate());
}

void FVoiceChatWasm::Disconnect(const FOnVoiceChatDisconnectCompleteDelegate& Delegate)
{
	if (!IsInitialized())
	{
		Delegate.ExecuteIfBound(VoiceChat::Errors::NotInitialized());
		return;
	}
	if (ConnectionState == EConnectionState::Disconnected)
	{
		Delegate.ExecuteIfBound(FVoiceChatResult::CreateSuccess());
		return;
	}

	ConnectionState = EConnectionState::Disconnecting;
	TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> UsersCopy = VoiceChatUsers;
	for (const TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>& User : UsersCopy)
	{
		User->DisconnectSignaling(FOnVoiceChatDisconnectCompleteDelegate());
	}

	ConnectionState = EConnectionState::Disconnected;
	const FVoiceChatResult Success = FVoiceChatResult::CreateSuccess();
	TArray<FOnVoiceChatDisconnectCompleteDelegate> Delegates = MoveTemp(PendingDisconnectDelegates);
	for (const FOnVoiceChatDisconnectCompleteDelegate& Del : Delegates)
	{
		Del.ExecuteIfBound(Success);
	}
	Delegate.ExecuteIfBound(Success);
	OnVoiceChatDisconnectedDelegate.Broadcast(Success);
}

bool FVoiceChatWasm::IsConnecting() const
{
	return ConnectionState == EConnectionState::Connecting;
}

bool FVoiceChatWasm::IsConnected() const
{
	return ConnectionState == EConnectionState::Connected;
}

IVoiceChatUser* FVoiceChatWasm::CreateUser()
{
	if (!IsInitialized())
	{
		return nullptr;
	}
	const TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>& Created = VoiceChatUsers.Emplace_GetRef(
		MakeShared<FVoiceChatWasmUser, ESPMode::ThreadSafe>(*this, NextUserId++));
	return &Created.Get();
}

void FVoiceChatWasm::ReleaseUser(IVoiceChatUser* VoiceChatUser)
{
	if (!VoiceChatUser)
	{
		return;
	}
	for (int32 Index = 0; Index < VoiceChatUsers.Num(); ++Index)
	{
		if (&VoiceChatUsers[Index].Get() == VoiceChatUser)
		{
			if (SingleUser.Get() == VoiceChatUser)
			{
				SingleUser.Reset();
			}
			ReleasedVoiceChatUsers.Add(VoiceChatUsers[Index]);
			VoiceChatUsers[Index]->OnOwnerUninitialized();
			VoiceChatUsers.RemoveAtSwap(Index);
			break;
		}
	}
}

FVoiceChatWasmUser& FVoiceChatWasm::GetSingleUser()
{
	if (!SingleUser.IsValid())
	{
		TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe> Created = MakeShared<FVoiceChatWasmUser, ESPMode::ThreadSafe>(*this, NextUserId++);
		VoiceChatUsers.Add(Created);
		SingleUser = Created;
	}
	return *SingleUser;
}

const FVoiceChatWasmUser& FVoiceChatWasm::GetSingleUser() const
{
	return const_cast<FVoiceChatWasm*>(this)->GetSingleUser();
}

bool FVoiceChatWasm::IsUrlAllowed(const FString& Url) const
{
	if (bDisableDomainAllowlist || Url.IsEmpty())
	{
		return true;
	}
	UE::Core::FURLRequestFilter Filter(TEXT("Online.HttpManager"), GEngineIni);
	return Filter.IsRequestAllowed(Url);
}

TArray<FVoiceChatDeviceInfo> FVoiceChatWasm::GetCachedInputDevices() const
{
	FScopeLock Lock(&DevicesLock);
	if (CachedInputDevices.IsEmpty())
	{
		return { FVoiceChatDeviceInfo{ TEXT("Default Browser Microphone"), TEXT("default") } };
	}
	return CachedInputDevices;
}

TArray<FVoiceChatDeviceInfo> FVoiceChatWasm::GetCachedOutputDevices() const
{
	FScopeLock Lock(&DevicesLock);
	if (CachedOutputDevices.IsEmpty())
	{
		return { FVoiceChatDeviceInfo{ TEXT("Default Browser Output"), TEXT("default") } };
	}
	return CachedOutputDevices;
}

void FVoiceChatWasm::NotifyConnectionResult(const FVoiceChatResult& Result)
{
	if (Result.IsSuccess())
	{
		ConnectionState = EConnectionState::Connected;
	}
	else if (ConnectionState == EConnectionState::Connecting)
	{
		ConnectionState = EConnectionState::Disconnected;
	}

	TArray<FOnVoiceChatConnectCompleteDelegate> Delegates = MoveTemp(PendingConnectDelegates);
	for (const FOnVoiceChatConnectCompleteDelegate& Del : Delegates)
	{
		Del.ExecuteIfBound(Result);
	}

	if (Result.IsSuccess())
	{
		OnVoiceChatConnectedDelegate.Broadcast();
	}
}

void FVoiceChatWasm::NotifyDisconnected(const FVoiceChatResult& Reason)
{
	if (ConnectionState == EConnectionState::Disconnected)
	{
		return;
	}
	ConnectionState = EConnectionState::Disconnected;
	OnVoiceChatDisconnectedDelegate.Broadcast(Reason);
}

void FVoiceChatWasm::NotifyReconnected()
{
	ConnectionState = EConnectionState::Connected;
	OnVoiceChatReconnectedDelegate.Broadcast();
}

bool FVoiceChatWasm::GameThreadTick(float DeltaTime)
{
	ReleasedVoiceChatUsers.Reset();

	TUniquePtr<FVoiceChatWasmEvent> Event;
	while (GEventQueue.Dequeue(Event))
	{
		if (!Event.IsValid())
		{
			continue;
		}
		if (Event->Kind == EVoiceChatWasmEventKind::DevicesChanged)
		{
			UpdateCachedDevicesFromJson(Event->JsonPayload);
			OnVoiceChatAvailableAudioDevicesChangedDelegate.Broadcast();
			continue;
		}

		TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> UsersCopy = VoiceChatUsers;
		for (int32 Index = 0; Index < UsersCopy.Num(); ++Index)
		{
			const TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>& User = UsersCopy[Index];
			if (User->GetUserId() == Event->UserId || Event->UserId == 0)
			{
				User->HandleBrowserEvent(*Event);
				if (Event->UserId != 0)
				{
					break;
				}
			}
		}
	}

	TUniquePtr<FVoiceChatWasmAudioEvent> AudioEvent;
	while (GAudioEventQueue.Dequeue(AudioEvent))
	{
		if (!AudioEvent.IsValid())
		{
			continue;
		}
		TArray<TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>> UsersCopy = VoiceChatUsers;
		for (int32 Index = 0; Index < UsersCopy.Num(); ++Index)
		{
			const TSharedRef<FVoiceChatWasmUser, ESPMode::ThreadSafe>& User = UsersCopy[Index];
			if (User->GetUserId() == AudioEvent->UserId || AudioEvent->UserId == 0)
			{
				User->HandleAudioSamples(
					AudioEvent->TapKind,
					AudioEvent->SampleRate,
					AudioEvent->Channels,
					AudioEvent->ChannelName,
					AudioEvent->PlayerName,
					MakeArrayView(AudioEvent->Samples));
				if (AudioEvent->UserId != 0)
				{
					break;
				}
			}
		}
	}

	return true;
}

void FVoiceChatWasm::UpdateCachedDevicesFromJson(const FString& JsonPayload)
{
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonPayload);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return;
	}

	auto ParseDeviceList = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, const TCHAR* DefaultDisplayName, TArray<FVoiceChatDeviceInfo>& OutList)
	{
		OutList.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Obj->TryGetArrayField(FieldName, Items) && Items)
		{
			for (int32 Index = 0; Index < Items->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject>* DevObj = nullptr;
				if ((*Items)[Index].IsValid() && (*Items)[Index]->TryGetObject(DevObj) && DevObj && DevObj->IsValid())
				{
					FVoiceChatDeviceInfo Info;
					(*DevObj)->TryGetStringField(TEXT("id"), Info.Id);
					(*DevObj)->TryGetStringField(TEXT("label"), Info.DisplayName);
					if (Info.Id.IsEmpty())
					{
						Info.Id = (Index == 0) ? TEXT("default") : FString::Printf(TEXT("%s_%d"), FieldName, Index);
					}
					if (Info.DisplayName.IsEmpty())
					{
						Info.DisplayName = (Index == 0 || Info.Id == TEXT("default"))
							? FString(DefaultDisplayName)
							: FString::Printf(TEXT("%s %d"), DefaultDisplayName, Index + 1);
					}
					OutList.Add(MoveTemp(Info));
				}
			}
		}
		if (OutList.IsEmpty())
		{
			OutList.Add(FVoiceChatDeviceInfo{ DefaultDisplayName, TEXT("default") });
		}
	};

	FScopeLock Lock(&DevicesLock);
	ParseDeviceList(Root, TEXT("inputs"), TEXT("Default Browser Microphone"), CachedInputDevices);
	ParseDeviceList(Root, TEXT("outputs"), TEXT("Default Browser Output"), CachedOutputDevices);
}

// ~Begin IVoiceChatUser forwarding to SingleUser
void FVoiceChatWasm::SetSetting(const FString& Name, const FString& Value) { GetSingleUser().SetSetting(Name, Value); }
FString FVoiceChatWasm::GetSetting(const FString& Name) { return GetSingleUser().GetSetting(Name); }
void FVoiceChatWasm::SetAudioInputVolume(float Volume) { GetSingleUser().SetAudioInputVolume(Volume); }
void FVoiceChatWasm::SetAudioOutputVolume(float Volume) { GetSingleUser().SetAudioOutputVolume(Volume); }
float FVoiceChatWasm::GetAudioInputVolume() const { return GetSingleUser().GetAudioInputVolume(); }
float FVoiceChatWasm::GetAudioOutputVolume() const { return GetSingleUser().GetAudioOutputVolume(); }
void FVoiceChatWasm::SetAudioInputDeviceMuted(bool bIsMuted) { GetSingleUser().SetAudioInputDeviceMuted(bIsMuted); }
void FVoiceChatWasm::SetAudioOutputDeviceMuted(bool bIsMuted) { GetSingleUser().SetAudioOutputDeviceMuted(bIsMuted); }
bool FVoiceChatWasm::GetAudioInputDeviceMuted() const { return GetSingleUser().GetAudioInputDeviceMuted(); }
bool FVoiceChatWasm::GetAudioOutputDeviceMuted() const { return GetSingleUser().GetAudioOutputDeviceMuted(); }
TArray<FVoiceChatDeviceInfo> FVoiceChatWasm::GetAvailableInputDeviceInfos() const { return GetCachedInputDevices(); }
TArray<FVoiceChatDeviceInfo> FVoiceChatWasm::GetAvailableOutputDeviceInfos() const { return GetCachedOutputDevices(); }
void FVoiceChatWasm::SetInputDeviceId(const FString& InputDeviceId) { GetSingleUser().SetInputDeviceId(InputDeviceId); }
void FVoiceChatWasm::SetOutputDeviceId(const FString& OutputDeviceId) { GetSingleUser().SetOutputDeviceId(OutputDeviceId); }
FVoiceChatDeviceInfo FVoiceChatWasm::GetInputDeviceInfo() const { return GetSingleUser().GetInputDeviceInfo(); }
FVoiceChatDeviceInfo FVoiceChatWasm::GetOutputDeviceInfo() const { return GetSingleUser().GetOutputDeviceInfo(); }
FVoiceChatDeviceInfo FVoiceChatWasm::GetDefaultInputDeviceInfo() const { return GetSingleUser().GetDefaultInputDeviceInfo(); }
FVoiceChatDeviceInfo FVoiceChatWasm::GetDefaultOutputDeviceInfo() const { return GetSingleUser().GetDefaultOutputDeviceInfo(); }
void FVoiceChatWasm::Login(FPlatformUserId PlatformId, const FString& PlayerName, const FString& Credentials, const FOnVoiceChatLoginCompleteDelegate& Delegate) { GetSingleUser().Login(PlatformId, PlayerName, Credentials, Delegate); }
void FVoiceChatWasm::Logout(const FOnVoiceChatLogoutCompleteDelegate& Delegate) { GetSingleUser().Logout(Delegate); }
bool FVoiceChatWasm::IsLoggingIn() const { return GetSingleUser().IsLoggingIn(); }
bool FVoiceChatWasm::IsLoggedIn() const { return GetSingleUser().IsLoggedIn(); }
FOnVoiceChatLoggedInDelegate& FVoiceChatWasm::OnVoiceChatLoggedIn() { return GetSingleUser().OnVoiceChatLoggedIn(); }
FOnVoiceChatLoggedOutDelegate& FVoiceChatWasm::OnVoiceChatLoggedOut() { return GetSingleUser().OnVoiceChatLoggedOut(); }
FString FVoiceChatWasm::GetLoggedInPlayerName() const { return GetSingleUser().GetLoggedInPlayerName(); }
void FVoiceChatWasm::BlockPlayers(const TArray<FString>& PlayerNames) { GetSingleUser().BlockPlayers(PlayerNames); }
void FVoiceChatWasm::UnblockPlayers(const TArray<FString>& PlayerNames) { GetSingleUser().UnblockPlayers(PlayerNames); }
void FVoiceChatWasm::JoinChannel(const FString& ChannelName, const FString& ChannelCredentials, EVoiceChatChannelType ChannelType, const FOnVoiceChatChannelJoinCompleteDelegate& Delegate, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties) { GetSingleUser().JoinChannel(ChannelName, ChannelCredentials, ChannelType, Delegate, Channel3dProperties); }
void FVoiceChatWasm::LeaveChannel(const FString& ChannelName, const FOnVoiceChatChannelLeaveCompleteDelegate& Delegate) { GetSingleUser().LeaveChannel(ChannelName, Delegate); }
FOnVoiceChatChannelJoinedDelegate& FVoiceChatWasm::OnVoiceChatChannelJoined() { return GetSingleUser().OnVoiceChatChannelJoined(); }
FOnVoiceChatChannelExitedDelegate& FVoiceChatWasm::OnVoiceChatChannelExited() { return GetSingleUser().OnVoiceChatChannelExited(); }
PRAGMA_DISABLE_DEPRECATION_WARNINGS
FOnVoiceChatCallStatsUpdatedDelegate& FVoiceChatWasm::OnVoiceChatCallStatsUpdated() { return GetSingleUser().OnVoiceChatCallStatsUpdated(); }
PRAGMA_ENABLE_DEPRECATION_WARNINGS
FOnVoiceChatCallStatsUpdatedDelegate2& FVoiceChatWasm::OnVoiceChatCallStatsUpdated2() { return GetSingleUser().OnVoiceChatCallStatsUpdated2(); }
TOptional<FVoiceChatCallStats> FVoiceChatWasm::GetChannelCallStats(const FString& ChannelName) const { return GetSingleUser().GetChannelCallStats(ChannelName); }
void FVoiceChatWasm::Set3DPosition(const FString& ChannelName, const FVector& Position) { GetSingleUser().Set3DPosition(ChannelName, Position); }
TArray<FString> FVoiceChatWasm::GetChannels() const { return GetSingleUser().GetChannels(); }
TArray<FString> FVoiceChatWasm::GetPlayersInChannel(const FString& ChannelName) const { return GetSingleUser().GetPlayersInChannel(ChannelName); }
EVoiceChatChannelType FVoiceChatWasm::GetChannelType(const FString& ChannelName) const { return GetSingleUser().GetChannelType(ChannelName); }
FOnVoiceChatPlayerAddedDelegate& FVoiceChatWasm::OnVoiceChatPlayerAdded() { return GetSingleUser().OnVoiceChatPlayerAdded(); }
FOnVoiceChatPlayerRemovedDelegate& FVoiceChatWasm::OnVoiceChatPlayerRemoved() { return GetSingleUser().OnVoiceChatPlayerRemoved(); }
bool FVoiceChatWasm::IsPlayerTalking(const FString& PlayerName) const { return GetSingleUser().IsPlayerTalking(PlayerName); }
FOnVoiceChatPlayerTalkingUpdatedDelegate& FVoiceChatWasm::OnVoiceChatPlayerTalkingUpdated() { return GetSingleUser().OnVoiceChatPlayerTalkingUpdated(); }
void FVoiceChatWasm::SetPlayerMuted(const FString& PlayerName, bool bMuted) { GetSingleUser().SetPlayerMuted(PlayerName, bMuted); }
bool FVoiceChatWasm::IsPlayerMuted(const FString& PlayerName) const { return GetSingleUser().IsPlayerMuted(PlayerName); }
void FVoiceChatWasm::SetChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName, bool bAudioMuted) { GetSingleUser().SetChannelPlayerMuted(ChannelName, PlayerName, bAudioMuted); }
bool FVoiceChatWasm::IsChannelPlayerMuted(const FString& ChannelName, const FString& PlayerName) const { return GetSingleUser().IsChannelPlayerMuted(ChannelName, PlayerName); }
FOnVoiceChatPlayerMuteUpdatedDelegate& FVoiceChatWasm::OnVoiceChatPlayerMuteUpdated() { return GetSingleUser().OnVoiceChatPlayerMuteUpdated(); }
void FVoiceChatWasm::SetPlayerVolume(const FString& PlayerName, float Volume) { GetSingleUser().SetPlayerVolume(PlayerName, Volume); }
float FVoiceChatWasm::GetPlayerVolume(const FString& PlayerName) const { return GetSingleUser().GetPlayerVolume(PlayerName); }
FOnVoiceChatPlayerVolumeUpdatedDelegate& FVoiceChatWasm::OnVoiceChatPlayerVolumeUpdated() { return GetSingleUser().OnVoiceChatPlayerVolumeUpdated(); }
void FVoiceChatWasm::TransmitToAllChannels() { GetSingleUser().TransmitToAllChannels(); }
void FVoiceChatWasm::TransmitToNoChannels() { GetSingleUser().TransmitToNoChannels(); }
void FVoiceChatWasm::TransmitToSpecificChannels(const TSet<FString>& ChannelNames) { GetSingleUser().TransmitToSpecificChannels(ChannelNames); }
EVoiceChatTransmitMode FVoiceChatWasm::GetTransmitMode() const { return GetSingleUser().GetTransmitMode(); }
TSet<FString> FVoiceChatWasm::GetTransmitChannels() const { return GetSingleUser().GetTransmitChannels(); }
FDelegateHandle FVoiceChatWasm::StartRecording(const FOnVoiceChatRecordSamplesAvailableDelegate::FDelegate& Delegate) { return GetSingleUser().StartRecording(Delegate); }
void FVoiceChatWasm::StopRecording(FDelegateHandle Handle) { GetSingleUser().StopRecording(Handle); }
FDelegateHandle FVoiceChatWasm::RegisterOnVoiceChatAfterCaptureAudioReadDelegate(const FOnVoiceChatAfterCaptureAudioReadDelegate2::FDelegate& Delegate) { return GetSingleUser().RegisterOnVoiceChatAfterCaptureAudioReadDelegate(Delegate); }
void FVoiceChatWasm::UnregisterOnVoiceChatAfterCaptureAudioReadDelegate(FDelegateHandle Handle) { GetSingleUser().UnregisterOnVoiceChatAfterCaptureAudioReadDelegate(Handle); }
FDelegateHandle FVoiceChatWasm::RegisterOnVoiceChatBeforeCaptureAudioSentDelegate(const FOnVoiceChatBeforeCaptureAudioSentDelegate2::FDelegate& Delegate) { return GetSingleUser().RegisterOnVoiceChatBeforeCaptureAudioSentDelegate(Delegate); }
void FVoiceChatWasm::UnregisterOnVoiceChatBeforeCaptureAudioSentDelegate(FDelegateHandle Handle) { GetSingleUser().UnregisterOnVoiceChatBeforeCaptureAudioSentDelegate(Handle); }
FDelegateHandle FVoiceChatWasm::RegisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate) { return GetSingleUser().RegisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(Delegate); }
void FVoiceChatWasm::UnregisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(FDelegateHandle Handle) { GetSingleUser().UnregisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(Handle); }
FDelegateHandle FVoiceChatWasm::RegisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(const FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate& Delegate) { return GetSingleUser().RegisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(Delegate); }
void FVoiceChatWasm::UnregisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(FDelegateHandle Handle) { GetSingleUser().UnregisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(Handle); }
FString FVoiceChatWasm::InsecureGetLoginToken(const FString& PlayerName) { return GetSingleUser().InsecureGetLoginToken(PlayerName); }
FString FVoiceChatWasm::InsecureGetJoinToken(const FString& ChannelName, EVoiceChatChannelType ChannelType, TOptional<FVoiceChatChannel3dProperties> Channel3dProperties) { return GetSingleUser().InsecureGetJoinToken(ChannelName, ChannelType, Channel3dProperties); }
// ~End IVoiceChatUser forwarding
