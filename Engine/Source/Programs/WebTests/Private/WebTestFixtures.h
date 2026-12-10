// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/BackgroundableTicker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Http.h"
#include "HttpModule.h"
#include "HttpManager.h"
#include "HttpRetrySystem.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Ssl.h"
#include "TestHarness.h"

/**
 *  Shared fixture utilities for WebTests (Http and WebSockets tests)
 *  -----------------------------------------------------------------------
 *
 *  Contains:
 *  - CVarHttpInsecureProtocolEnabled extern (defined in HttpModule.cpp)
 *  - FWebTestSettings: command-line driven server address and verbosity helpers
 *  - FWebTestTickRunner: engine tick simulation with quit-requested loop
 *  - FHttpTestLogLevelInitializer: scoped log verbosity helper for tests
 *  - FMockHttpModule: exposes protected FHttpModule members for testing
 *  - FMockRetryManager: exposes protected FHttpRetrySystem::FManager members
 *  - FHttpModuleTestFixture: base fixture for HTTP module tests
 *  - FWaitUntilCompleteHttpFixture: fixture with request-completion tracking
 *
 *  -----------------------------------------------------------------------
 */

#define HTTP_TAG "[HTTP]"

/** Defined in HttpModule.cpp — allows tests to connect over plain http:// / ws:// */
#if !UE_BUILD_SHIPPING
extern TAutoConsoleVariable<bool> CVarHttpInsecureProtocolEnabled;
#endif

/** Defined in HttpManager.cpp — controls random event loop injection for testing */
extern TAutoConsoleVariable<int32> CVarHttpEventLoopEnableChance;

class FMockHttpModule : public FHttpModule
{
public:
	using FHttpModule::HttpConnectionTimeout;
	using FHttpModule::HttpTotalTimeout;
	using FHttpModule::HttpActivityTimeout;
};

class FHttpTestLogLevelInitializer
{
public:
	FHttpTestLogLevelInitializer(bool bInVeryVerbose)
		: OldVerbosity(LogHttp.GetVerbosity())
		, bVeryVerbose(bInVeryVerbose)
	{
		if (bVeryVerbose)
		{
			LogHttp.SetVerbosity(ELogVerbosity::VeryVerbose);
			LogSsl.SetVerbosity(ELogVerbosity::VeryVerbose);
		}
	}

	~FHttpTestLogLevelInitializer()
	{
		ResumeLogVerbosity();
	}

	void DisableWarningsInThisTest()
	{
		if (!bVeryVerbose)
		{
			LogHttp.SetVerbosity(ELogVerbosity::Error);
			LogSsl.SetVerbosity(ELogVerbosity::Error);
		}
	}

	void ResumeLogVerbosity()
	{
		if (OldVerbosity != LogHttp.GetVerbosity())
		{
			LogHttp.SetVerbosity(OldVerbosity);
			LogSsl.SetVerbosity(OldVerbosity);
		}
	}

	ELogVerbosity::Type OldVerbosity;
	bool bVeryVerbose = false;
};

class FMockRetryManager : public FHttpRetrySystem::FManager
{
public:
	using FHttpRetrySystem::FManager::FManager;
	using FHttpRetrySystem::FManager::RequestList;
	using FHttpRetrySystem::FManager::FHttpRetryRequestEntry;
	using FHttpRetrySystem::FManager::RetryTimeoutRelativeSecondsDefault;
	using FHttpRetrySystem::FManager::RetryLimitCountDefault;
	using FHttpRetrySystem::FManager::RetryLimitCountForConnectionErrorDefault;

	bool IsEmpty()
	{
		FScopeLock ScopeLock(&RequestListLock);
		return RequestList.IsEmpty();
	}
};

/**
 * Parses web test runtime settings from the command line.
 * Http and WebSocket tests may use different ports on the same server host.
 *
 * Command-line parameters:
 *   -web_server_ip=<ip>                    (default: 127.0.0.1)
 *   -web_server_http_port=<port>            (default: 8000)
 *   -web_server_websockets_port=<port>      (default: 8001)
 *   -very_verbose=true                      (default: false) — enables VeryVerbose log level
 */
struct FWebTestSettings
{
	FWebTestSettings()
		: WebServerIp(TEXT("127.0.0.1"))
		, WebServerHttpPort(8000)
		, WebServerWsPort(8001)
		, bVeryVerbose(false)
	{
		FParse::Value(FCommandLine::Get(), TEXT("web_server_ip="), WebServerIp);
		FParse::Value(FCommandLine::Get(), TEXT("web_server_http_port="), WebServerHttpPort);
		FParse::Value(FCommandLine::Get(), TEXT("web_server_websockets_port="), WebServerWsPort);
		FParse::Bool(FCommandLine::Get(), TEXT("very_verbose="), bVeryVerbose);
	}

	/** Base HTTP URL: "http://<ip>:<port>" */
	FString HttpUrlBase() const { return FString::Format(TEXT("http://{0}:{1}"), { *WebServerIp, WebServerHttpPort }); }

	/** URL prefix for the http test routes: "http://<ip>:<port>/webtests/httptests" */
	FString UrlHttpTests() const { return FString::Format(TEXT("{0}/webtests/httptests"), { *HttpUrlBase() }); }

	/** Base WebSocket URL: "ws://<ip>:<wsport>" */
	FString WsUrlBase() const { return FString::Format(TEXT("ws://{0}:{1}"), { *WebServerIp, WebServerWsPort }); }

	/** URL prefix for the websocket test routes: "ws://<ip>:<wsport>/webtests/websocketstests" */
	FString UrlWebSocketsTests() const { return FString::Format(TEXT("{0}/webtests/websocketstests"), { *WsUrlBase() }); }

	FString WebServerIp;
	uint32  WebServerHttpPort;
	uint32  WebServerWsPort;
	bool    bVeryVerbose;
};

/**
 * Helper that provides engine-tick simulation for integration tests that drive async operations
 * (Http requests, WebSocket connections, etc.) from the game thread.
 *
 * Drives FTSBackgroundableTicker and FTSTicker at 60 FPS until RequestQuit() is called.
 * Intended to be used as a member variable in test fixtures, not as a base class.
 */
class FWebTestTickRunner
{
public:
	void SimulateEngineTick()
	{
		FTSBackgroundableTicker::GetCoreTicker().Tick(TickFrequency);
		FTSTicker::GetCoreTicker().Tick(TickFrequency);
		FPlatformProcess::Sleep(TickFrequency);
	}

	void RunUntilQuitRequested()
	{
		while (!bQuitRequested)
		{
			SimulateEngineTick();
		}
	}

	float TickFrequency  = 1.0f / 60; /*60 FPS*/
	bool  bQuitRequested = false;
	bool  bSucceeded     = false;
};

class FHttpModuleTestFixture
{
public:
	FHttpModuleTestFixture()
		: bRunHeavyTests(false)
		, bRetryEnabled(true)
		, bEventLoopEnabled(true)
	{
		FParse::Bool(FCommandLine::Get(), TEXT("run_heavy_tests="), bRunHeavyTests);
		FParse::Bool(FCommandLine::Get(), TEXT("retry_enabled="), bRetryEnabled);
		FParse::Bool(FCommandLine::Get(), TEXT("eventloop_enabled="), bEventLoopEnabled);
		FParse::Value(FCommandLine::Get(), TEXT("web_server_unix_socket="), WebServerUnixSocket);

		CVarHttpEventLoopEnableChance->Set(bEventLoopEnabled ? 100 : 0);

		InitModule();

#if !UE_BUILD_SHIPPING
		CVarHttpInsecureProtocolEnabled->Set(true);
#endif
	}

	void InitModule()
	{
		HttpModule = new FMockHttpModule();
		HttpModule->StartupModule();
		if (bRetryEnabled)
		{
			HttpRetryManager = MakeShared<FMockRetryManager>(FHttpRetrySystem::FRetryLimitCountSetting(0), FHttpRetrySystem::FRetryTimeoutRelativeSecondsSetting(/*RetryTimeoutRelativeSeconds*/));
		}
	}

	void ShutdownModule()
	{
		HttpRetryManager = nullptr;

		if (HttpModule)
		{
			HttpModule->ShutdownModule();
			delete HttpModule;
			HttpModule = nullptr;
		}
	}

	virtual ~FHttpModuleTestFixture()
	{
		ShutdownModule();
	}

	void DisableWarningsInThisTest()
	{
		HttpTestLogLevelInitializer.DisableWarningsInThisTest();
	}

	void ResumeLogVerbosity()
	{
		HttpTestLogLevelInitializer.ResumeLogVerbosity();
	}

	TSharedRef<IHttpRequest> CreateRequest()
	{
		return bRetryEnabled ? HttpRetryManager->CreateRequest() : HttpModule->CreateRequest();
	}

	void SetInvalidDomainToTestConnectTimeout() { Settings.WebServerIp = TEXT("10.255.255.1"); Settings.WebServerHttpPort = 8765; }
	const FString UrlDomain() const { return FString::Format(TEXT("{0}:{1}"), { *Settings.WebServerIp, Settings.WebServerHttpPort }); }
	const FString UrlHttpTests() const { return Settings.UrlHttpTests(); }
	const FString UrlToTestMethods() const { return FString::Format(TEXT("{0}/methods"), { *UrlHttpTests() }); }
	const FString UrlStreamDownload(uint32 Chunks, uint32 ChunkSize, uint32 ChunkLatency=0) { return FString::Format(TEXT("{0}/streaming_download/{1}/{2}/{3}/"), { *UrlHttpTests(), Chunks, ChunkSize, ChunkLatency }); }
	const FString UrlStreamUpload() { return FString::Format(TEXT("{0}/streaming_upload_put"), { *UrlHttpTests() }); }
	const FString UrlMockLatency(uint32 Latency) const { return FString::Format(TEXT("{0}/mock_latency/{1}/"), { *UrlHttpTests(), Latency }); }
	const FString UrlMockStatus(uint32 StatusCode) const { return FString::Format(TEXT("{0}/mock_status/{1}/"), { *UrlHttpTests(), StatusCode }); }
	const FString UrlUnixSocketHttpTests() const { return "http://localhost/webtests/unixsockettests"; }
	const FString UrlPostEchoBody() const { return FString::Format(TEXT("{0}/post_echo_body"), { *UrlHttpTests() }); }

	FWebTestSettings Settings;
	FString WebServerUnixSocket;
	FMockHttpModule* HttpModule = nullptr;
	bool bRunHeavyTests;
	bool bRetryEnabled;
	bool bEventLoopEnabled;
	FHttpTestLogLevelInitializer HttpTestLogLevelInitializer { Settings.bVeryVerbose };
	TSharedPtr<FMockRetryManager> HttpRetryManager;
};

DECLARE_MULTICAST_DELEGATE(FHttpTestOnExitDelegate);

class FWaitUntilCompleteHttpFixture : public FHttpModuleTestFixture
{
public:
	FWaitUntilCompleteHttpFixture()
	{
		AddedHandle = HttpModule->GetHttpManager().OnRequestAdded().AddRaw(this, &FWaitUntilCompleteHttpFixture::OnRequestAdded);
		CompletedHandle = HttpModule->GetHttpManager().OnRequestCompleted().AddRaw(this, &FWaitUntilCompleteHttpFixture::OnRequestCompleted);

		LastTick = FPlatformTime::Seconds();
	}

	~FWaitUntilCompleteHttpFixture()
	{
		WaitUntilAllHttpRequestsComplete();

		CHECK(ExpectingExtraCallbacks == 0);

		OnExitCallback.Broadcast();

		HttpModule->GetHttpManager().OnRequestAdded().Remove(AddedHandle);
		HttpModule->GetHttpManager().OnRequestCompleted().Remove(CompletedHandle);
	}

	void OnRequestAdded(const FHttpRequestRef& Request)
	{
		++OngoingRequests;
	}

	void OnRequestCompleted(const FHttpRequestRef& Request)
	{
		ensure(--OngoingRequests >= 0);
	}

	void TickHttpManager()
	{
		double Now = FPlatformTime::Seconds();
		double Duration = Now - LastTick;
		LastTick = Now;
		HttpModule->GetHttpManager().Tick(Duration);
		FPlatformProcess::Sleep(TickFrequency);
	}

	void WaitUntilAllHttpRequestsComplete()
	{
		while (HasOngoingRequest())
		{
			TickHttpManager();
		}

		TickHttpManager();
	}

	bool HasOngoingRequest() const
	{
		return OngoingRequests != 0 || (bRetryEnabled && !HttpRetryManager->IsEmpty());
	}

	std::atomic<int32> OngoingRequests = 0;
	float TickFrequency = 1.0f / 60; /*60 FPS*/;
	double LastTick = 0.0;

	uint32 RetryLimitCount = 0;
	uint32 ExpectingExtraCallbacks = 0;
	FDelegateHandle AddedHandle;
	FDelegateHandle CompletedHandle;
	FHttpTestOnExitDelegate OnExitCallback;
};
