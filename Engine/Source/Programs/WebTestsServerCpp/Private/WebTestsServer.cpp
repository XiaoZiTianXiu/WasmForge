// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebTestsServer.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"
#include "HttpServerModule.h"
#include "WebSocketServerModule.h"
#include "RequiredProgramMainCPPInclude.h"

IMPLEMENT_APPLICATION(WebTestsServerCpp, "WebTestsServerCpp");

// ---------------------------------------------------------------------------
// Deferred response queue implementation (shared with WebTestsHttpServer.cpp)
// ---------------------------------------------------------------------------
static FCriticalSection GDeferredResponsesLock;
static TArray<FDeferredResponse> GDeferredResponses;

void EnqueueDeferredResponse(FHttpResultCallback&& OnComplete, TUniquePtr<FHttpServerResponse>&& Response)
{
	FScopeLock Lock(&GDeferredResponsesLock);
	GDeferredResponses.Add({ MoveTemp(OnComplete), MoveTemp(Response) });
}

void FlushDeferredResponses()
{
	TArray<FDeferredResponse> ToFlush;
	{
		FScopeLock Lock(&GDeferredResponsesLock);
		ToFlush = MoveTemp(GDeferredResponses);
	}
	for (FDeferredResponse& Deferred : ToFlush)
	{
		Deferred.OnComplete(MoveTemp(Deferred.Response));
	}
}

int32 RunWebTestsServer(int32 ArgC, TCHAR** ArgV)
{
	FTaskTagScope Scope(ETaskTag::EGameThread);
	ON_SCOPE_EXIT
	{
		LLM(FLowLevelMemTracker::Get().UpdateStatsPerFrame());
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	if (int32 Ret = GEngineLoop.PreInit(ArgC, ArgV))
	{
		return Ret;
	}

	// Bind to 0.0.0.0 so remote test devices can reach the server via LAN IP
	GConfig->SetString(TEXT("HTTPServer.Listeners"), TEXT("DefaultBindAddress"), TEXT("any"), GEngineIni);

	// -http_port= and -websockets_port= let a second server run next to one on the default ports; the tests take the same
	// ports with -web_server_http_port= and -web_server_websockets_port= (WebTestFixtures.h)
	uint32 HttpPort = 8000;
	uint32 WebSocketsPort = 8001;
	FParse::Value(FCommandLine::Get(), TEXT("http_port="), HttpPort);
	FParse::Value(FCommandLine::Get(), TEXT("websockets_port="), WebSocketsPort);
	// FParse::Value reads text that is not a number as 0, which the listeners refuse with a check
	if (HttpPort == 0 || HttpPort > 65535 || WebSocketsPort == 0 || WebSocketsPort > 65535)
	{
		UE_LOGF(LogInit, Error, "-http_port=%u and -websockets_port=%u must be ports from 1 to 65535", HttpPort, WebSocketsPort);
		return 1;
	}
	StartHttpServer(HttpPort);
	StartWebSocketServer(WebSocketsPort);

	const float TickInterval = 1.0f / 60.0f;
	while (!IsEngineExitRequested())
	{
		FlushDeferredResponses();
		FTSTicker::GetCoreTicker().Tick(TickInterval);
		FPlatformProcess::SleepNoStats(TickInterval);
	}

	FHttpServerModule::Get().StopAllListeners();
	FWebSocketServerModule::Get().StopAllServers();

	return 0;
}

#if !PLATFORM_MAC
INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	return RunWebTestsServer(ArgC, ArgV);
}
#endif
