// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge clean-room Browser <-> Unreal Engine bidirectional messaging implementation.

#include "WasmWebBridgeSubsystem.h"

#include "Containers/StringConv.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/CriticalSection.h"
#include "Logging/LogMacros.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if PLATFORM_WASM
#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWasmWebBridge, Log, All);

namespace
{
	FCriticalSection GActiveBridgeLock;
	UWasmWebBridgeSubsystem* GActiveBridgeSubsystem = nullptr;
}

#if PLATFORM_WASM

// Memory64-safe heap allocation helper exported so wasmforge-bridge.js can transfer binary buffers
// without depending on -sEXPORTED_RUNTIME_METHODS including _malloc/_free.
extern "C" EMSCRIPTEN_KEEPALIVE double WasmForgeBridge_Alloc(int NumBytes)
{
	if (NumBytes <= 0)
	{
		return 0.0;
	}
	void* Ptr = malloc(static_cast<size_t>(NumBytes));
	return static_cast<double>(reinterpret_cast<UPTRINT>(Ptr));
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmForgeBridge_Free(double Address)
{
	void* Ptr = reinterpret_cast<void*>(static_cast<UPTRINT>(Address));
	if (Ptr)
	{
		free(Ptr);
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmForgeBridge_PostMessage(double ChannelAddress, double PayloadAddress)
{
	char* ChannelUtf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(ChannelAddress));
	char* PayloadUtf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(PayloadAddress));

	FString Channel = ChannelUtf8 ? FString(UTF8_TO_TCHAR(ChannelUtf8)) : FString();
	FString Payload = PayloadUtf8 ? FString(UTF8_TO_TCHAR(PayloadUtf8)) : FString();

	if (ChannelUtf8) { free(ChannelUtf8); }
	if (PayloadUtf8) { free(PayloadUtf8); }

	FScopeLock Lock(&GActiveBridgeLock);
	if (GActiveBridgeSubsystem)
	{
		GActiveBridgeSubsystem->EnqueueIncomingText(MoveTemp(Channel), MoveTemp(Payload));
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmForgeBridge_PostBinary(double ChannelAddress, double DataAddress, int NumBytes)
{
	char* ChannelUtf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(ChannelAddress));
	uint8* DataPtr = reinterpret_cast<uint8*>(static_cast<UPTRINT>(DataAddress));

	FString Channel = ChannelUtf8 ? FString(UTF8_TO_TCHAR(ChannelUtf8)) : FString();
	TArray<uint8> Bytes;
	if (DataPtr && NumBytes > 0)
	{
		Bytes.Append(DataPtr, NumBytes);
	}

	if (ChannelUtf8) { free(ChannelUtf8); }
	if (DataPtr) { free(DataPtr); }

	FScopeLock Lock(&GActiveBridgeLock);
	if (GActiveBridgeSubsystem)
	{
		GActiveBridgeSubsystem->EnqueueIncomingBinary(MoveTemp(Channel), MoveTemp(Bytes));
	}
}

EM_JS(void, WasmForgeBridge_InstallJS, (), {
	if (typeof window === "undefined") { return; }
	var Bridge = window["wasmforge"];
	if (!Bridge || typeof Bridge["_attach"] !== "function") { return; }
	Bridge["_attach"]({
		"sendText": function(channel, payload) {
			var chPtr = stringToNewUTF8(String(channel || ""));
			var payPtr = stringToNewUTF8(String(payload === undefined || payload === null ? "" : payload));
			_WasmForgeBridge_PostMessage(Number(chPtr), Number(payPtr));
		},
		"sendBinary": function(channel, bytes) {
			var u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
			var len = u8.byteLength | 0;
			var chPtr = stringToNewUTF8(String(channel || ""));
			var dataPtr = 0;
			if (len > 0) {
				dataPtr = _WasmForgeBridge_Alloc(len);
				if (!dataPtr) {
					_WasmForgeBridge_Free(Number(chPtr));
					return;
				}
				HEAPU8.set(u8, Number(dataPtr));
			}
			_WasmForgeBridge_PostBinary(Number(chPtr), Number(dataPtr), len);
		}
	});
});

EM_JS(void, WasmForgeBridge_DetachJS, (), {
	if (typeof window === "undefined") { return; }
	var Bridge = window["wasmforge"];
	if (Bridge && typeof Bridge["_detach"] === "function") {
		Bridge["_detach"]();
	}
});

EM_JS(void, WasmForgeBridge_DeliverTextJS, (double ChannelAddress, double PayloadAddress), {
	if (typeof window === "undefined") { return; }
	var Channel = ChannelAddress ? UTF8ToString(Number(ChannelAddress)) : "";
	var Payload = PayloadAddress ? UTF8ToString(Number(PayloadAddress)) : "";
	var Bridge = window["wasmforge"];
	if (Bridge && typeof Bridge["_onEngineMessage"] === "function") {
		Bridge["_onEngineMessage"](Channel, Payload);
	}
});

EM_JS(void, WasmForgeBridge_DeliverBinaryJS, (double ChannelAddress, double DataAddress, int NumBytes), {
	if (typeof window === "undefined") { return; }
	var Channel = ChannelAddress ? UTF8ToString(Number(ChannelAddress)) : "";
	var Addr = Number(DataAddress);
	var Copy = (Addr && NumBytes > 0) ? HEAPU8.slice(Addr, Addr + NumBytes) : new Uint8Array(0);
	var Bridge = window["wasmforge"];
	if (Bridge && typeof Bridge["_onEngineBinary"] === "function") {
		Bridge["_onEngineBinary"](Channel, Copy);
	}
});

EM_JS(void, WasmForgeBridge_NotifyReadyJS, (double MetadataAddress), {
	if (typeof window === "undefined") { return; }
	var Metadata = MetadataAddress ? UTF8ToString(Number(MetadataAddress)) : "{}";
	var Bridge = window["wasmforge"];
	if (Bridge && typeof Bridge["_onEngineReady"] === "function") {
		Bridge["_onEngineReady"](Metadata);
	}
});

EM_JS(void, WasmForgeBridge_SetTransparentJS, (int bTransparent), {
	if (typeof document === "undefined") { return; }
	var Canvas = document.getElementById("canvas");
	if (bTransparent) {
		document.documentElement.style.background = "transparent";
		if (document.body) { document.body.style.background = "transparent"; }
		if (Canvas) { Canvas.style.background = "transparent"; }
	} else {
		document.documentElement.style.background = "";
		if (document.body) { document.body.style.background = ""; }
		if (Canvas) { Canvas.style.background = ""; }
	}
});

namespace
{
	char* AllocUtf8Copy(const FString& Text)
	{
		const FTCHARToUTF8 Converted(*Text);
		const int32 Len = Converted.Length();
		char* Buffer = static_cast<char*>(malloc(static_cast<size_t>(Len) + 1));
		if (!Buffer)
		{
			return nullptr;
		}
		if (Len > 0)
		{
			FMemory::Memcpy(Buffer, Converted.Get(), Len);
		}
		Buffer[Len] = '\0';
		return Buffer;
	}

	template <typename TFunc>
	void RunOnBrowserMainThread(TFunc&& Func)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Func();
			return;
		}
		using FCallback = TUniqueFunction<void()>;
		FCallback* Box = new FCallback(Forward<TFunc>(Func));
		if (!emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				FCallback* Fn = static_cast<FCallback*>(Arg);
				(*Fn)();
				delete Fn;
			},
			Box))
		{
			delete Box;
		}
	}
}

#endif // PLATFORM_WASM

void UWasmWebBridgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	{
		FScopeLock Lock(&GActiveBridgeLock);
		GActiveBridgeSubsystem = this;
	}

	TickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UWasmWebBridgeSubsystem::HandleTick),
		0.0f);

#if PLATFORM_WASM
	RunOnBrowserMainThread([]()
	{
		WasmForgeBridge_InstallJS();
	});
	UE_LOG(LogWasmWebBridge, Display, TEXT("WasmWebBridge: attached to window.wasmforge browser SDK."));
#else
	UE_LOG(LogWasmWebBridge, Verbose, TEXT("WasmWebBridge: initialized in native/editor mode (IsRunningInBrowser=false)."));
#endif
}

void UWasmWebBridgeSubsystem::Deinitialize()
{
	ReleaseEditorCameraSync();

	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}

	{
		FScopeLock Lock(&GActiveBridgeLock);
		if (GActiveBridgeSubsystem == this)
		{
			GActiveBridgeSubsystem = nullptr;
		}
	}

#if PLATFORM_WASM
	RunOnBrowserMainThread([]()
	{
		WasmForgeBridge_DetachJS();
	});
#endif

	Super::Deinitialize();
}

void UWasmWebBridgeSubsystem::EnqueueIncomingText(FString&& Channel, FString&& PayloadJson)
{
	PendingTextMessages.Enqueue(FIncomingText{ MoveTemp(Channel), MoveTemp(PayloadJson) });
}

void UWasmWebBridgeSubsystem::EnqueueIncomingBinary(FString&& Channel, TArray<uint8>&& Data)
{
	PendingBinaryMessages.Enqueue(FIncomingBinary{ MoveTemp(Channel), MoveTemp(Data) });
}

bool UWasmWebBridgeSubsystem::HandleTick(float DeltaTime)
{
	FlushIncomingMessages();
	return true;
}

void UWasmWebBridgeSubsystem::FlushIncomingMessages()
{
	FIncomingText TextMsg;
	while (PendingTextMessages.Dequeue(TextMsg))
	{
		if (bAutoApplyEditorCameraSync && TextMsg.Channel.Equals(TEXT("__wasmforge.editorCamera"), ESearchCase::CaseSensitive))
		{
			ApplyEditorCameraSyncPayload(TextMsg.Payload);
		}
		OnMessageReceivedNative.Broadcast(TextMsg.Channel, TextMsg.Payload);
		OnMessageReceived.Broadcast(TextMsg.Channel, TextMsg.Payload);
	}

	FIncomingBinary BinMsg;
	while (PendingBinaryMessages.Dequeue(BinMsg))
	{
		OnBinaryReceivedNative.Broadcast(BinMsg.Channel, MakeArrayView(BinMsg.Data));
		OnBinaryReceived.Broadcast(BinMsg.Channel, BinMsg.Data);
	}
}

void UWasmWebBridgeSubsystem::ApplyEditorCameraSyncPayload(const FString& PayloadJson)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(PayloadJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return;
	}

	bool bRelease = false;
	if (Root->TryGetBoolField(TEXT("release"), bRelease) && bRelease)
	{
		ReleaseEditorCameraSync();
		return;
	}

	double X = 0.0, Y = 0.0, Z = 0.0;
	double Pitch = 0.0, Yaw = 0.0, Roll = 0.0;
	if (!Root->TryGetNumberField(TEXT("x"), X) ||
		!Root->TryGetNumberField(TEXT("y"), Y) ||
		!Root->TryGetNumberField(TEXT("z"), Z) ||
		!Root->TryGetNumberField(TEXT("pitch"), Pitch) ||
		!Root->TryGetNumberField(TEXT("yaw"), Yaw))
	{
		return;
	}
	Root->TryGetNumberField(TEXT("roll"), Roll);
	double Fov = 90.0;
	const bool bHasFov = Root->TryGetNumberField(TEXT("fov"), Fov) && Fov >= 5.0 && Fov <= 170.0;

	UGameInstance* GI = GetGameInstance();
	UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC)
	{
		return;
	}

	ACameraActor* Cam = EditorSyncCamera.Get();
	if (!Cam || Cam->GetWorld() != World)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Cam = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll), SpawnParams);
		if (!Cam)
		{
			return;
		}
		Cam->SetActorEnableCollision(false);
		if (UCameraComponent* CamComp = Cam->GetCameraComponent())
		{
			CamComp->bConstrainAspectRatio = false;
		}
		PreviousViewTarget = PC->GetViewTarget();
		EditorSyncCamera = Cam;
		PC->SetViewTarget(Cam);
		UE_LOG(LogWasmWebBridge, Display, TEXT("WasmWebBridge: attached live Editor Companion Preview camera."));
	}

	Cam->SetActorLocationAndRotation(FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll), false, nullptr, ETeleportType::TeleportPhysics);
	if (bHasFov)
	{
		if (UCameraComponent* CamComp = Cam->GetCameraComponent())
		{
			CamComp->SetFieldOfView(static_cast<float>(Fov));
		}
	}
	if (PC->GetViewTarget() != Cam)
	{
		PreviousViewTarget = PC->GetViewTarget();
		PC->SetViewTarget(Cam);
	}
}

void UWasmWebBridgeSubsystem::ReleaseEditorCameraSync()
{
	ACameraActor* Cam = EditorSyncCamera.Get();
	EditorSyncCamera.Reset();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UWorld* World = GI->GetWorld())
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (Cam && PC->GetViewTarget() == Cam)
				{
					AActor* Restore = PreviousViewTarget.Get();
					if (!Restore || Restore == Cam)
					{
						Restore = PC->GetPawn();
					}
					if (Restore)
					{
						PC->SetViewTarget(Restore);
					}
				}
			}
		}
	}
	PreviousViewTarget.Reset();

	if (Cam && IsValid(Cam))
	{
		Cam->Destroy();
	}
}

void UWasmWebBridgeSubsystem::SendMessageToWeb(const FString& Channel, const FString& PayloadJson)
{
#if PLATFORM_WASM
	char* ChannelUtf8 = AllocUtf8Copy(Channel);
	char* PayloadUtf8 = AllocUtf8Copy(PayloadJson);
	if (!ChannelUtf8 || !PayloadUtf8)
	{
		if (ChannelUtf8) { free(ChannelUtf8); }
		if (PayloadUtf8) { free(PayloadUtf8); }
		return;
	}
	RunOnBrowserMainThread([ChannelUtf8, PayloadUtf8]()
	{
		WasmForgeBridge_DeliverTextJS(
			static_cast<double>(reinterpret_cast<UPTRINT>(ChannelUtf8)),
			static_cast<double>(reinterpret_cast<UPTRINT>(PayloadUtf8)));
		free(ChannelUtf8);
		free(PayloadUtf8);
	});
#else
	UE_LOG(LogWasmWebBridge, Verbose, TEXT("WasmWebBridge [Native No-Op] SendMessageToWeb(%s): %s"), *Channel, *PayloadJson);
#endif
}

void UWasmWebBridgeSubsystem::SendBinaryToWeb(const FString& Channel, const TArray<uint8>& Data)
{
	SendBinaryViewToWeb(Channel, MakeArrayView(Data));
}

void UWasmWebBridgeSubsystem::SendBinaryViewToWeb(const FString& Channel, TConstArrayView<uint8> Data)
{
#if PLATFORM_WASM
	char* ChannelUtf8 = AllocUtf8Copy(Channel);
	if (!ChannelUtf8)
	{
		return;
	}
	const int32 NumBytes = Data.Num();
	uint8* BytesCopy = nullptr;
	if (NumBytes > 0)
	{
		BytesCopy = static_cast<uint8*>(malloc(static_cast<size_t>(NumBytes)));
		if (!BytesCopy)
		{
			free(ChannelUtf8);
			return;
		}
		FMemory::Memcpy(BytesCopy, Data.GetData(), NumBytes);
	}
	RunOnBrowserMainThread([ChannelUtf8, BytesCopy, NumBytes]()
	{
		WasmForgeBridge_DeliverBinaryJS(
			static_cast<double>(reinterpret_cast<UPTRINT>(ChannelUtf8)),
			static_cast<double>(reinterpret_cast<UPTRINT>(BytesCopy)),
			NumBytes);
		free(ChannelUtf8);
		if (BytesCopy) { free(BytesCopy); }
	});
#else
	UE_LOG(LogWasmWebBridge, Verbose, TEXT("WasmWebBridge [Native No-Op] SendBinaryViewToWeb(%s): %d bytes"), *Channel, Data.Num());
#endif
}

void UWasmWebBridgeSubsystem::NotifyWebReady(const FString& MetadataJson)
{
#if PLATFORM_WASM
	char* MetaUtf8 = AllocUtf8Copy(MetadataJson.IsEmpty() ? TEXT("{}") : MetadataJson);
	if (!MetaUtf8)
	{
		return;
	}
	RunOnBrowserMainThread([MetaUtf8]()
	{
		WasmForgeBridge_NotifyReadyJS(static_cast<double>(reinterpret_cast<UPTRINT>(MetaUtf8)));
		free(MetaUtf8);
	});
#else
	UE_LOG(LogWasmWebBridge, Verbose, TEXT("WasmWebBridge [Native No-Op] NotifyWebReady: %s"), *MetadataJson);
#endif
}

bool UWasmWebBridgeSubsystem::IsRunningInBrowser() const
{
#if PLATFORM_WASM
	return true;
#else
	return false;
#endif
}

void UWasmWebBridgeSubsystem::SetCanvasTransparent(bool bTransparent)
{
#if PLATFORM_WASM
	const int Flag = bTransparent ? 1 : 0;
	RunOnBrowserMainThread([Flag]()
	{
		WasmForgeBridge_SetTransparentJS(Flag);
	});
#else
	UE_LOG(LogWasmWebBridge, Verbose, TEXT("WasmWebBridge [Native No-Op] SetCanvasTransparent(%d)"), bTransparent ? 1 : 0);
#endif
}
