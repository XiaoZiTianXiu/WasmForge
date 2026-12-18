// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge clean-room bidirectional Browser <-> Unreal Engine GameInstanceSubsystem.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WasmWebBridgeSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FWasmWebBridgeMessageDelegate, const FString&, Channel, const FString&, PayloadJson);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FWasmWebBridgeBinaryDelegate, const FString&, Channel, const TArray<uint8>&, Data);

DECLARE_MULTICAST_DELEGATE_TwoParams(FWasmWebBridgeMessageNativeDelegate, const FString& /*Channel*/, const FString& /*PayloadJson*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FWasmWebBridgeBinaryNativeDelegate, const FString& /*Channel*/, TConstArrayView<uint8> /*Data*/);

/**
 * Bidirectional messaging bridge between Unreal Engine (Blueprints / C++) and the host web page
 * (window.wasmforge SDK in wasmforge-bridge.js).
 *
 * Thread-safe and Memory64-safe:
 * - Browser JS -> UE calls enqueue into lock-free MPSC queues and dispatch on the GameThread every tick.
 * - UE -> Browser JS calls proxy asynchronously to the browser main thread via emscripten_proxy_async.
 * - On non-Wasm platforms (e.g., Win64 Editor / PIE), methods safely no-op and IsRunningInBrowser() returns false.
 */
UCLASS(BlueprintType)
class WASMWEBBRIDGE_API UWasmWebBridgeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Fired on the GameThread when the web frontend calls window.wasmforge.send(channel, payload). */
	UPROPERTY(BlueprintAssignable, Category = "WasmForge|WebBridge")
	FWasmWebBridgeMessageDelegate OnMessageReceived;

	/** Fired on the GameThread when the web frontend calls window.wasmforge.sendBinary(channel, bytes). */
	UPROPERTY(BlueprintAssignable, Category = "WasmForge|WebBridge")
	FWasmWebBridgeBinaryDelegate OnBinaryReceived;

	/** Native C++ delegates mirroring OnMessageReceived / OnBinaryReceived without Blueprint copy overhead. */
	FWasmWebBridgeMessageNativeDelegate OnMessageReceivedNative;
	FWasmWebBridgeBinaryNativeDelegate OnBinaryReceivedNative;

	/** Sends a UTF-8 JSON (or plain text) payload to web listeners registered on Channel via window.wasmforge.on(channel, fn). */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void SendMessageToWeb(const FString& Channel, const FString& PayloadJson);

	/** Sends a raw binary buffer (delivered as a detached Uint8Array in JS) to window.wasmforge.onBinary(channel, fn). */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void SendBinaryToWeb(const FString& Channel, const TArray<uint8>& Data);

	/** C++ overload for sending a non-owning byte view (e.g. packed float telemetry arrays) to JS. */
	void SendBinaryViewToWeb(const FString& Channel, TConstArrayView<uint8> Data);

	/** Signals to window.wasmforge.whenReady() and 'wasmforge-ready' listeners that gameplay / scene init is complete. */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void NotifyWebReady(const FString& MetadataJson = TEXT("{}"));

	/** Returns true when running inside a WebAssembly browser runtime; false in native Editor / desktop builds. */
	UFUNCTION(BlueprintPure, Category = "WasmForge|WebBridge")
	bool IsRunningInBrowser() const;

	/** Toggles transparent canvas/body styling so HTML/Vue/React backgrounds can show behind the WebGPU viewport. */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void SetCanvasTransparent(bool bTransparent);

	/** Immediately drains any queued browser-to-UE messages on the GameThread (also called automatically each frame). */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void FlushIncomingMessages();

	/** When true (default), incoming '__wasmforge.editorCamera' messages from WasmForge Companion Preview automatically move a transient sync camera view target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WasmForge|WebBridge")
	bool bAutoApplyEditorCameraSync = true;

	/** Releases the transient Editor Companion Preview camera and restores the player controller's previous view target. */
	UFUNCTION(BlueprintCallable, Category = "WasmForge|WebBridge")
	void ReleaseEditorCameraSync();

	/** Internal thread-safe entrypoints invoked by Emscripten exports on the browser main thread. */
	void EnqueueIncomingText(FString&& Channel, FString&& PayloadJson);
	void EnqueueIncomingBinary(FString&& Channel, TArray<uint8>&& Data);

private:
	struct FIncomingText
	{
		FString Channel;
		FString Payload;
	};

	struct FIncomingBinary
	{
		FString Channel;
		TArray<uint8> Data;
	};

	bool HandleTick(float DeltaTime);
	void ApplyEditorCameraSyncPayload(const FString& PayloadJson);

	TQueue<FIncomingText, EQueueMode::Mpsc> PendingTextMessages;
	TQueue<FIncomingBinary, EQueueMode::Mpsc> PendingBinaryMessages;
	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<class ACameraActor> EditorSyncCamera;
	TWeakObjectPtr<class AActor> PreviousViewTarget;
};
