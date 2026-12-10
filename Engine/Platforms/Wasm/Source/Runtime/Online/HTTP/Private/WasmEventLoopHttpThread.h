// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EventLoop/EventLoop.h"
#include "EventLoopHttpThread.h"
#include "HttpManager.h"
#include "Misc/Optional.h"
#include "WasmEventLoopWake.h"

/**
 * The web platform's HTTP thread: the generic event loop HTTP thread, sleeping on the fetch wake word (UE::WasmHttp::GetWakeWord)
 * until its next timer, a new or cancelled request, or the browser's main thread reports a fetch moved (WasmHttp.cpp). It has no
 * fixed-rate poll of its own, but it is not wake-free when idle: the inherited Process timer (HttpEventLoopThreadTickIntervalInSeconds,
 * 10 Hz by default) still runs, and every wake from the main thread (each body chunk received, for one) runs a full Process over
 * the running requests.
 */
class FWasmEventLoopHttpThread : public FEventLoopHttpThread
{
protected:
	virtual void CreateEventLoop() override;
	virtual void DestroyEventLoop() override;
	virtual void UpdateEventLoopConfigs() override;
	virtual UE::EventLoop::IEventLoop* GetEventLoop() override;
	virtual UE::EventLoop::IEventLoop& GetEventLoopChecked() override;

	TOptional<UE::EventLoop::TEventLoop<UE::Wasm::FWakeWordIOManager>> EventLoop;
};

/**
 * The web platform's HTTP manager (it creates FWasmEventLoopHttpThread)
 */
class FWasmHttpManager : public FHttpManager
{
protected:
	virtual FHttpThreadBase* CreateHttpThread() override;
};
