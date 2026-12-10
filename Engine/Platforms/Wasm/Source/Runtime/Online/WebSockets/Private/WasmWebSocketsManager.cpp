// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmWebSocketsManager.h"

#include "Async/UniqueLock.h"
#include "Containers/BackgroundableTicker.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Function.h"
#include "Misc/ConfigCacheIni.h"
#include "Stats/Stats.h"
#include "WasmWebSocket.h"
#include "WasmWebSocketChannel.h"
#include "WebSocketsLog.h"

#include <emscripten/threading.h>

UE::FMutex FWasmWebSocketsManager::InstanceLock;
FWasmWebSocketsManager* FWasmWebSocketsManager::Instance = nullptr;
std::atomic<bool> FWasmWebSocketsManager::bDisableDomainAllowlist{false};
std::atomic<uint32> FWasmWebSocketsManager::ShutdownCount{0};

namespace UE::WasmWebSockets::Private
{
	namespace
	{
		const TCHAR* const ConfigSection = TEXT("WebSockets.Wasm");

		void ReadLimit(const TCHAR* Key, int32 Min, int32& InOutValue)
		{
			GConfig->GetInt(ConfigSection, Key, InOutValue, GEngineIni);
			// At most 1 GiB, so sums of a few sizes stay in int32
			const int32 Clamped = FMath::Clamp(InOutValue, Min, 1 << 30);
			UE_CLOGF(Clamped != InOutValue, LogWebSockets, Warning, "FWasmWebSocketsManager: [WebSockets.Wasm] %ls=%d is outside %d to %d, using %d",
				Key, InOutValue, Min, 1 << 30, Clamped);
			InOutValue = Clamped;
		}
	}
}

bool FWasmWebSocketsManager::IsDomainAllowlistDisabled()
{
	return bDisableDomainAllowlist.load();
}

void FWasmWebSocketsManager::InitWebSockets(TArrayView<const FString> Protocols)
{
	// Each browser WebSocket is driven from the browser main thread while engine threads never wait for it, which needs the
	// PROXY_TO_PTHREAD build (WasmToolChain.cs) where the game thread is a pthread
	UE_CLOGF(emscripten_is_main_browser_thread(), LogWebSockets, Fatal, "FWasmWebSocketsManager: the game thread is the browser main thread; WebSockets need a -sPROXY_TO_PTHREAD build");

	UpdateConfigs();
	{
		UE::TUniqueLock Lock(InstanceLock);
		Instance = this;
	}
	TickHandle = FTSBackgroundableTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FWasmWebSocketsManager::GameThreadTick), 0.0f);
}

void FWasmWebSocketsManager::ShutdownWebSockets()
{
	ShutdownCount.fetch_add(1);
	if (TickHandle.IsValid())
	{
		FTSBackgroundableTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	TArray<TSharedRef<FWasmWebSocket>> Remaining;
	{
		UE::TUniqueLock Lock(InstanceLock);
		if (Instance == this)
		{
			Instance = nullptr;
		}
		UE::TUniqueLock ActiveListLock(ActiveLock);
		Remaining = MoveTemp(Active);
		Active.Reset();
	}
	// As libwebsockets does at shutdown: no further delegates
	for (const TSharedRef<FWasmWebSocket>& Socket : Remaining)
	{
		Socket->Release();
	}
}

void FWasmWebSocketsManager::UpdateConfigs()
{
	using namespace UE::WasmWebSockets::Private;

	FLimits Limits;
	ReadLimit(TEXT("MaxSockets"), 1, Limits.MaxSockets);
	ReadLimit(TEXT("MaxMessageBytes"), 1, Limits.MaxMessageBytes);
	ReadLimit(TEXT("MaxQueuedMessages"), 1, Limits.MaxQueuedMessages);
	ReadLimit(TEXT("MaxQueuedBytes"), 1, Limits.MaxQueuedBytes);
	ReadLimit(TEXT("MaxBufferedBytes"), 1, Limits.MaxBufferedBytes);
	SetLimits(Limits);

	bool bDisable = false;
	GConfig->GetBool(ConfigSection, TEXT("bDisableDomainAllowlist"), bDisable, GEngineIni);
	bDisableDomainAllowlist.store(bDisable);

	UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocketsManager: MaxSockets=%d MaxMessageBytes=%d MaxQueuedMessages=%d MaxQueuedBytes=%d MaxBufferedBytes=%d bDisableDomainAllowlist=%d",
		Limits.MaxSockets, Limits.MaxMessageBytes, Limits.MaxQueuedMessages, Limits.MaxQueuedBytes, Limits.MaxBufferedBytes, bDisable ? 1 : 0);
}

TSharedRef<IWebSocket> FWasmWebSocketsManager::CreateWebSocket(const FString& Url, const TArray<FString>& Protocols, const TMap<FString, FString>& UpgradeHeaders)
{
	int32 TextMessageMemoryLimit = 1024 * 1024;
	GConfig->GetInt(TEXT("WebSockets"), TEXT("TextMessageMemoryLimit"), TextMessageMemoryLimit, GEngineIni);
	// A negative limit is no limit, as on libwebsockets (which takes the value as uint64)
	return MakeShared<FWasmWebSocket>(Url, Protocols, UpgradeHeaders, TextMessageMemoryLimit < 0 ? MAX_uint64 : static_cast<uint64>(TextMessageMemoryLimit));
}

bool FWasmWebSocketsManager::StartProcessing(const TSharedRef<FWasmWebSocket>& Socket, TFunctionRef<void()> OpenChannel)
{
	// Held while the channel opens (it only queues work for the browser main thread), so ShutdownWebSockets sees the socket
	UE::TUniqueLock Lock(InstanceLock);
	if (!Instance)
	{
		return false;
	}
	OpenChannel();
	UE::TUniqueLock ActiveListLock(Instance->ActiveLock);
	Instance->Active.AddUnique(Socket);
	return true;
}

bool FWasmWebSocketsManager::GameThreadTick(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FWasmWebSocketsManager_GameThreadTick);
	const uint32 ShutdownCountAtStart = ShutdownCount.load();
	TArray<TSharedRef<FWasmWebSocket>> Ticking;
	{
		UE::TUniqueLock Lock(ActiveLock);
		Ticking = Active;
	}
	for (const TSharedRef<FWasmWebSocket>& Socket : Ticking)
	{
		const bool bHasConnection = Socket->GameThreadTick();
		// A delegate shut the module down, which deleted this manager
		if (ShutdownCount.load() != ShutdownCountAtStart)
		{
			return false;
		}
		if (!bHasConnection)
		{
			// Checked again under the lock: a Connect on another thread adds the socket again after giving it a channel
			UE::TUniqueLock Lock(ActiveLock);
			if (!Socket->HasConnection())
			{
				Active.RemoveSingleSwap(Socket);
			}
		}
	}
	return true;
}
