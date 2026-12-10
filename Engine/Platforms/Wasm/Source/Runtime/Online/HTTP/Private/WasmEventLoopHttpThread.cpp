// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmEventLoopHttpThread.h"
#include "Http.h"
#include "HAL/IConsoleManager.h"
#include "HttpThread.h"
#include "WasmHttp.h"

// The most requests the HTTP thread runs at once (HttpThread.cpp), read when the thread is made
extern TAutoConsoleVariable<int32> CVarHttpMaxConcurrentRequests;

void FWasmEventLoopHttpThread::CreateEventLoop()
{
	UE::EventLoop::TEventLoop<UE::Wasm::FWakeWordIOManager>::FParams EventLoopParams;
	EventLoopParams.IOManagerParams.WakeWord = &UE::WasmHttp::GetWakeWord();
	EventLoopParams.IOManagerParams.OnWake = [this](uint32 Bits)
	{
		TArray<FHttpRequestCommon*> RequestsToCancel;
		TArray<FHttpRequestCommon*> RequestsToComplete;
		Process(RequestsToCancel, RequestsToComplete);
	};
	EventLoop.Emplace(MoveTemp(EventLoopParams));
}

void FWasmEventLoopHttpThread::DestroyEventLoop()
{
	EventLoop.Reset();
}

void FWasmEventLoopHttpThread::UpdateEventLoopConfigs()
{
}

UE::EventLoop::IEventLoop* FWasmEventLoopHttpThread::GetEventLoop()
{
	return EventLoop.IsSet() ? &*EventLoop : nullptr;
}

UE::EventLoop::IEventLoop& FWasmEventLoopHttpThread::GetEventLoopChecked()
{
	return *EventLoop;
}

FHttpThreadBase* FWasmHttpManager::CreateHttpThread()
{
	// Read here as FHttpThreadBase reads it (the thread made below starts with this limit and can only lower it), so every request
	// the thread runs finds a slot. The HTTP module makes its thread during start-up, before ini or device profile cvars are
	// applied, so this is the cvar's default (HTTP.Build.cs DefaultMaxConcurrentRequests)
	UE::WasmHttp::InitSlots(CVarHttpMaxConcurrentRequests.GetValueOnAnyThread());

	if (bUseEventLoop)
	{
		UE_LOGF(LogHttp, Log, "CreateHttpThread using FWasmEventLoopHttpThread");
		return new FWasmEventLoopHttpThread();
	}

	// -useeventloop=false: the legacy thread, which polls the fetches at its active frame rate
	UE_LOGF(LogHttp, Log, "CreateHttpThread using FLegacyHttpThread");
	return new FLegacyHttpThread();
}
