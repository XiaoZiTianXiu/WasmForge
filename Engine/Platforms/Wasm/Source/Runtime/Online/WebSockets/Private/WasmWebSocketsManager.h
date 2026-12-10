// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Templates/FunctionFwd.h"
#include "IWebSocketsManager.h"
#include "Templates/SharedPointer.h"

#include <atomic>

class FWasmWebSocket;

/**
 * The web platform's IWebSocketsManager (WebSockets_Wasm.Build.cs makes it FPlatformWebSocketsManager): creates FWasmWebSocket
 * and delivers their events on the game thread from the core backgroundable ticker, as the libwebsockets and WinHttp managers
 * do. The game thread needs no wake-up: events wait in shared memory until its next tick.
 *
 * Config, [WebSockets.Wasm] in Engine.ini (all optional): MaxSockets, MaxMessageBytes, MaxQueuedMessages, MaxQueuedBytes,
 * MaxBufferedBytes (UE::WasmWebSockets::Private::FLimits) and bDisableDomainAllowlist. New connections take changes.
 * A value out of range is logged and clamped.
 */
class FWasmWebSocketsManager : public IWebSocketsManager
{
public:
	//~ Begin IWebSocketsManager Interface
	virtual void InitWebSockets(TArrayView<const FString> Protocols) override;
	virtual void ShutdownWebSockets() override;
	virtual TSharedRef<IWebSocket> CreateWebSocket(const FString& Url, const TArray<FString>& Protocols, const TMap<FString, FString>& UpgradeHeaders) override;
	virtual void UpdateConfigs() override;
	//~ End IWebSocketsManager Interface

	/**
	 * Calls OpenChannel unless the module is shut down, then delivers Socket's events on the game thread until its connection
	 * ends, a failure OpenChannel latched included. A shutdown cannot come in between, so nothing opens after it. False, with
	 * OpenChannel not called, once the module is shut down. Any thread
	 */
	static bool StartProcessing(const TSharedRef<FWasmWebSocket>& Socket, TFunctionRef<void()> OpenChannel);

	/** [WebSockets.Wasm] bDisableDomainAllowlist; any thread */
	static bool IsDomainAllowlistDisabled();

private:
	bool GameThreadTick(float DeltaTime);

	FTSTicker::FDelegateHandle TickHandle;

	/** Sockets with a connection in progress; kept alive until their last event is delivered */
	UE::FMutex ActiveLock;
	TArray<TSharedRef<FWasmWebSocket>> Active;

	/** Guards Instance, so no thread uses the manager after ShutdownWebSockets (taken before ActiveLock) */
	static UE::FMutex InstanceLock;
	static FWasmWebSocketsManager* Instance;
	static std::atomic<bool> bDisableDomainAllowlist;
	/** Changes at each ShutdownWebSockets, which a delegate may call from inside GameThreadTick */
	static std::atomic<uint32> ShutdownCount;
};
