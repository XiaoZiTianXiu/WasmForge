// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebSocketsModule.h"

// The web platform's IWebSocket (Engine/Platforms/Wasm/Source/Runtime/Online/WebSockets): its limits, threading and lifetime rules
#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "Containers/Array.h"
#include "CoreGlobals.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/Thread.h"
#include "IWebSocket.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Optional.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/URLRequestFilter.h"
#include "Modules/ModuleInterface.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "TestHarness.h"
#include "WebTestFixtures.h"

#include <emscripten/em_asm.h>

#define WASM_WEBSOCKETS_TAG "[WebSockets]"

namespace UE::WasmWebSocketsTests
{
	/**
	 * Counts the WebSockets the browser main thread constructs, and the messages and closes they see, by wrapping its WebSocket
	 * constructor while this exists. The listeners run before the backend's handlers for the same event
	 */
	class FBrowserWebSocketCounter
	{
	public:
		FBrowserWebSocketCounter()
		{
			MAIN_THREAD_EM_ASM({
				globalThis.UeTestOriginalWebSocket = globalThis.WebSocket;
				globalThis.UeTestWebSocketCount = 0;
				globalThis.UeTestMessageCount = 0;
				globalThis.UeTestCloseCount = 0;
				globalThis.WebSocket = new Proxy(globalThis.UeTestOriginalWebSocket, {
					construct: function(Target, Arguments) {
						globalThis.UeTestWebSocketCount++;
						var Socket = Reflect.construct(Target, Arguments);
						Socket.addEventListener("message", function() { globalThis.UeTestMessageCount++; });
						Socket.addEventListener("close", function() { globalThis.UeTestCloseCount++; });
						return Socket;
					}
				});
			});
		}

		~FBrowserWebSocketCounter()
		{
			MAIN_THREAD_EM_ASM({
				globalThis.WebSocket = globalThis.UeTestOriginalWebSocket;
				delete globalThis.UeTestOriginalWebSocket;
				delete globalThis.UeTestWebSocketCount;
				delete globalThis.UeTestMessageCount;
				delete globalThis.UeTestCloseCount;
			});
		}

		int32 GetCount() const
		{
			return MAIN_THREAD_EM_ASM_INT({ return globalThis.UeTestWebSocketCount; });
		}

		int32 GetMessageCount() const
		{
			return MAIN_THREAD_EM_ASM_INT({ return globalThis.UeTestMessageCount; });
		}

		int32 GetCloseCount() const
		{
			return MAIN_THREAD_EM_ASM_INT({ return globalThis.UeTestCloseCount; });
		}
	};

	/** Every log line written while this exists, from any thread */
	class FLogCapture : public FOutputDevice
	{
	public:
		FLogCapture()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FLogCapture()
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type /*Verbosity*/, const FName& /*Category*/) override
		{
			UE::TUniqueLock Lock(LinesLock);
			Lines.Emplace(Message);
		}

		bool HasLineContaining(const FString& Text)
		{
			GLog->Flush();
			UE::TUniqueLock Lock(LinesLock);
			return Lines.ContainsByPredicate([&Text](const FString& Line) { return Line.Contains(Text, ESearchCase::CaseSensitive); });
		}

	private:
		UE::FMutex LinesLock;
		TArray<FString> Lines;
	};

	/**
	 * Sets [Online.HttpManager ws] AllowedDomains in Engine.ini, the WebSockets domain allowlist, and restores it on destruction.
	 * WebTests runs without the config system (GConfig null, no Engine.ini): then an in-memory one stands in for it meanwhile
	 */
	class FScopedWebSocketAllowlist
	{
	public:
		explicit FScopedWebSocketAllowlist(const TArray<FString>& Domains)
		{
			if (GConfig == nullptr)
			{
				GConfig = new FConfigCacheIni(EConfigCacheType::Temporary);
				bCreatedConfig = true;
			}
			if (GEngineIni.IsEmpty())
			{
				PreviousEngineIni = GEngineIni;
				GEngineIni = TEXT("WasmWebSocketsTestEngine.ini");
				bReplacedEngineIni = true;
			}
			if (GConfig->FindConfigFile(GEngineIni) == nullptr && GEngineIni.EndsWith(TEXT(".ini")))
			{
				GConfig->Add(GEngineIni, FConfigFile());
				bAddedFile = true;
			}
			bHadSection = GConfig->DoesSectionExist(Section, GEngineIni);
			if (bHadSection)
			{
				GConfig->GetArray(Section, TEXT("AllowedDomains"), PreviousDomains, GEngineIni);
			}
			GConfig->SetArray(Section, TEXT("AllowedDomains"), Domains, GEngineIni);
		}

		~FScopedWebSocketAllowlist()
		{
			if (bAddedFile)
			{
				GConfig->Remove(GEngineIni);
			}
			else if (!bHadSection)
			{
				if (FConfigFile* File = GConfig->FindConfigFile(GEngineIni))
				{
					File->Remove(Section);
				}
			}
			else if (PreviousDomains.IsEmpty())
			{
				GConfig->RemoveKey(Section, TEXT("AllowedDomains"), GEngineIni);
			}
			else
			{
				GConfig->SetArray(Section, TEXT("AllowedDomains"), PreviousDomains, GEngineIni);
			}
			if (bReplacedEngineIni)
			{
				GEngineIni = PreviousEngineIni;
			}
			if (bCreatedConfig)
			{
				delete GConfig;
				GConfig = nullptr;
			}
		}

	private:
		static constexpr const TCHAR* Section = TEXT("Online.HttpManager ws");
		bool bCreatedConfig = false;
		bool bReplacedEngineIni = false;
		bool bAddedFile = false;
		bool bHadSection = false;
		FString PreviousEngineIni;
		TArray<FString> PreviousDomains;
	};

	class FWasmWebSocketsFixture
	{
	public:
		FWasmWebSocketsFixture()
		{
			StartWebSockets();
		}

		~FWasmWebSocketsFixture()
		{
			// The test's listeners capture its locals, which are gone now: none may run during the ticks below
			for (const TWeakPtr<IWebSocket>& WeakSocket : TestSockets)
			{
				if (const TSharedPtr<IWebSocket> Socket = WeakSocket.Pin())
				{
					Socket->OnConnected().Clear();
					Socket->OnConnectionError().Clear();
					Socket->OnClosed().Clear();
					Socket->OnMessage().Clear();
					Socket->OnBinaryMessage().Clear();
					Socket->OnRawMessage().Clear();
					Socket->OnMessageSent().Clear();
				}
			}
			// A released socket counts against MaxSockets until the browser has closed it: closed here, so the next test in
			// this process finds every admission free
			for (const TSharedPtr<IWebSocket>& Holder : Holders)
			{
				Holder->Close();
			}
			const bool bHoldersEnded = TickUntil([this]() { return EndedHolders >= Holders.Num(); });
			CHECK(bHoldersEnded);
			ShutdownWebSockets();
		}

		void StartWebSockets()
		{
			WebSocketsModule = new FWebSocketsModule();
			static_cast<IModuleInterface*>(WebSocketsModule)->StartupModule();
		}

		void ShutdownWebSockets()
		{
			if (WebSocketsModule != nullptr)
			{
				IModuleInterface* Module = WebSocketsModule;
				WebSocketsModule = nullptr;
				Module->ShutdownModule();
				delete Module;
			}
		}

		/** A socket whose listeners the fixture clears before its teardown ticks, so they may capture the test's locals */
		TSharedPtr<IWebSocket> CreateWebSocket(const FString& Url)
		{
			TSharedPtr<IWebSocket> Socket = WebSocketsModule->CreateWebSocket(Url);
			TestSockets.Add(Socket);
			return Socket;
		}

		/**
		 * Connects new sockets until one is refused for MaxSockets, so every admission is taken (a low-level test has no
		 * Engine.ini to lower the limit in), then waits for them to open. The admitted sockets go to Holders; false, with a
		 * failed check, when none was refused or one did not open
		 */
		bool TakeAllAdmissions()
		{
			// Read as FWasmWebSocketsManager reads it: [WebSockets.Wasm] MaxSockets, default 32, clamped to 1 to 2^30
			int32 MaxSockets = 32;
			if (GConfig != nullptr)
			{
				GConfig->GetInt(TEXT("WebSockets.Wasm"), TEXT("MaxSockets"), MaxSockets, GEngineIni);
			}
			MaxSockets = FMath::Clamp(MaxSockets, 1, 1 << 30);
			constexpr int32 MaxSocketsThisTestOpens = 256;
			if (MaxSockets > MaxSocketsThisTestOpens)
			{
				FAIL_CHECK("[WebSockets.Wasm] MaxSockets=" << MaxSockets << " is over the " << MaxSocketsThisTestOpens << " sockets this test opens");
				return false;
			}
			// Sockets released by earlier tests may hold some admissions, so the refusal comes at the latest on attempt MaxSockets + 1
			for (int32 Attempt = 0; Attempt <= MaxSockets; ++Attempt)
			{
				TSharedPtr<IWebSocket> Holder = WebSocketsModule->CreateWebSocket(UrlFor(TEXT("echo")));
				TOptional<FString> ConnectError;
				const FDelegateHandle Handle = Holder->OnConnectionError().AddLambda([&ConnectError](const FString& Error)
				{
					ConnectError = Error;
				});
				// Bound first: the open may come in the tick that would report a refusal
				const FDelegateHandle ConnectedHandle = Holder->OnConnected().AddLambda([this]() { ++ConnectedHolders; });
				Holder->Connect();
				// The refusal comes from the manager's next tick
				TickRunner.SimulateEngineTick();
				Holder->OnConnectionError().Remove(Handle);
				if (ConnectError.IsSet())
				{
					Holder->OnConnected().Remove(ConnectedHandle);
					if (ConnectError->Contains(TEXT("MaxSockets")))
					{
						return WaitForHoldersConnected();
					}
					// Any other failure already fired, so the listeners below would never count this socket as ended
					FAIL_CHECK("Connect " << Attempt << " failed for a reason other than MaxSockets: " << TCHAR_TO_UTF8(**ConnectError));
					return false;
				}
				Holder->OnClosed().AddLambda([this](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/) { ++EndedHolders; });
				Holder->OnConnectionError().AddLambda([this](const FString& /*Error*/) { ++EndedHolders; });
				Holders.Add(MoveTemp(Holder));
			}
			FAIL_CHECK("no Connect was refused after " << (MaxSockets + 1) << " attempts at [WebSockets.Wasm] MaxSockets=" << MaxSockets);
			return false;
		}

		/** Waits until every holder has opened; false, with a failed check, when one ended instead or the wait timed out */
		bool WaitForHoldersConnected()
		{
			const bool bSettled = TickUntil([this]() { return ConnectedHolders + EndedHolders >= Holders.Num(); });
			if (!bSettled || EndedHolders != 0)
			{
				FAIL_CHECK(ConnectedHolders << " of " << Holders.Num() << " holders opened and " << EndedHolders << " ended");
				return false;
			}
			return true;
		}

		/**
		 * Connects Socket, retrying while it is refused for MaxSockets: a socket an earlier test in this process released counts
		 * until the browser has closed it, which takes a few ticks. Ticks once per attempt, for the refusal; bind the other
		 * OnConnectionError listeners afterwards
		 */
		bool ConnectWhenAdmitted(IWebSocket& Socket)
		{
			bool bRefused = false;
			const FDelegateHandle Handle = Socket.OnConnectionError().AddLambda([&bRefused](const FString& Error)
			{
				bRefused = Error.Contains(TEXT("MaxSockets"));
			});
			for (int32 Attempt = 0; Attempt < 300; ++Attempt)
			{
				bRefused = false;
				Socket.Connect();
				TickRunner.SimulateEngineTick();
				if (!bRefused)
				{
					break;
				}
			}
			Socket.OnConnectionError().Remove(Handle);
			return !bRefused;
		}

		/** Ticks until Condition holds, for at most about 10 seconds */
		bool TickUntil(TFunctionRef<bool()> Condition)
		{
			for (int32 Tick = 0; Tick < 600; ++Tick)
			{
				if (Condition())
				{
					return true;
				}
				TickRunner.SimulateEngineTick();
			}
			return Condition();
		}

		/** Waits without ticking, so whatever the browser raises meanwhile stays queued for the game thread; at most about 10 seconds */
		bool WaitWithoutTicking(TFunctionRef<bool()> Condition)
		{
			for (int32 Wait = 0; Wait < 1000; ++Wait)
			{
				if (Condition())
				{
					return true;
				}
				FPlatformProcess::Sleep(0.01f);
			}
			return Condition();
		}

		void TickFrames(int32 Frames)
		{
			for (int32 Tick = 0; Tick < Frames; ++Tick)
			{
				TickRunner.SimulateEngineTick();
			}
		}

		FString UrlFor(const TCHAR* Route) const
		{
			return FString::Format(TEXT("{0}/{1}/"), { *Settings.UrlWebSocketsTests(), Route });
		}

		/** A URL Connect refuses before it reaches the browser (a backslash), reported from the manager's tick */
		FString RefusedUrl() const
		{
			return FString::Format(TEXT("{0}\\refused/"), { *Settings.WsUrlBase() });
		}

		FWebTestSettings Settings;
		FWebTestTickRunner TickRunner;
		FWebSocketsModule* WebSocketsModule = nullptr;
		/** The sockets the test made with CreateWebSocket */
		TArray<TWeakPtr<IWebSocket>> TestSockets;
		/** The sockets TakeAllAdmissions connected, how many of them have opened, and how many have ended */
		TArray<TSharedPtr<IWebSocket>> Holders;
		int32 ConnectedHolders = 0;
		int32 EndedHolders = 0;
	};

	/** Url with Character at Index; builds the strings a TEXT literal cannot hold (a NUL, an unpaired surrogate) */
	FString WithCharacter(const TCHAR* Url, int32 Index, TCHAR Character)
	{
		FString Result(Url);
		Result[Index] = Character;
		return Result;
	}
}

using UE::WasmWebSocketsTests::FBrowserWebSocketCounter;
using UE::WasmWebSocketsTests::FLogCapture;
using UE::WasmWebSocketsTests::FScopedWebSocketAllowlist;
using UE::WasmWebSocketsTests::FWasmWebSocketsFixture;
using UE::WasmWebSocketsTests::WithCharacter;

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a Connect after the module shut down opens no browser socket", WASM_WEBSOCKETS_TAG)
{
	FBrowserWebSocketCounter Counter;

	// The counter sees the browser socket of a Connect before the shutdown
	TSharedPtr<IWebSocket> Before = CreateWebSocket(UrlFor(TEXT("echo")));
	bool bConnected = false;
	Before->OnConnected().AddLambda([&bConnected]() { bConnected = true; });
	Before->Connect();
	REQUIRE(TickUntil([&bConnected]() { return bConnected; }));
	REQUIRE(Counter.GetCount() == 1);

	TSharedPtr<IWebSocket> After = CreateWebSocket(UrlFor(TEXT("echo")));
	ShutdownWebSockets();

	int32 Errors = 0;
	FString Error;
	int32 OtherDelegates = 0;
	After->OnConnectionError().AddLambda([&Errors, &Error](const FString& InError)
	{
		++Errors;
		Error = InError;
	});
	After->OnConnected().AddLambda([&OtherDelegates]() { ++OtherDelegates; });
	After->OnClosed().AddLambda([&OtherDelegates](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/) { ++OtherDelegates; });
	After->Connect();
	CHECK(Errors == 1);
	CHECK(Error == TEXT("WebSockets module shut down"));

	TickFrames(30);
	CHECK(Errors == 1);
	CHECK(OtherDelegates == 0);
	CHECK(Counter.GetCount() == 1);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a reconnect from OnClosed is admitted when MaxSockets are taken", WASM_WEBSOCKETS_TAG)
{
	// The browser has closed the socket when OnClosed fires, so it no longer counts against MaxSockets
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("close_on_receive_message")));
	IWebSocket* Socket = WebSocket.Get();
	int32 Connections = 0;
	int32 Closes = 0;
	FString Error;
	bool bDone = false;

	WebSocket->OnConnected().AddLambda([Socket, &Connections]()
	{
		++Connections;
		if (Connections > 1)
		{
			Socket->Close();
		}
	});
	WebSocket->OnClosed().AddLambda([Socket, &Closes, &bDone](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/)
	{
		++Closes;
		if (Closes == 1)
		{
			Socket->Connect();
		}
		else
		{
			bDone = true;
		}
	});

	REQUIRE(ConnectWhenAdmitted(*WebSocket));
	REQUIRE(TakeAllAdmissions());
	WebSocket->OnConnectionError().AddLambda([&Error, &bDone](const FString& InError)
	{
		Error = InError;
		bDone = true;
	});
	// The server closes on this message only now that every admission is taken, so the reconnect happens at capacity
	REQUIRE(TickUntil([&Connections]() { return Connections == 1; }));
	REQUIRE(Closes == 0);
	// A holder that ended would free an admission, and the reconnect would not be at capacity
	REQUIRE(EndedHolders == 0);
	WebSocket->Send(TEXT("close me"));
	CHECK(TickUntil([&bDone]() { return bDone; }));
	REQUIRE(EndedHolders == 0);
	CHECK(Error.IsEmpty());
	CHECK(Connections == 2);
	CHECK(Closes == 2);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a Connect over MaxSockets fails on the game thread after Connect returns", WASM_WEBSOCKETS_TAG)
{
	REQUIRE(TakeAllAdmissions());

	TSharedPtr<IWebSocket> Second = CreateWebSocket(UrlFor(TEXT("echo")));
	int32 Errors = 0;
	FString Error;
	bool bErrorOnGameThread = true;
	Second->OnConnectionError().AddLambda([&Errors, &Error, &bErrorOnGameThread](const FString& InError)
	{
		++Errors;
		Error = InError;
		bErrorOnGameThread &= IsInGameThread();
	});
	REQUIRE(EndedHolders == 0);
	Second->Connect();
	CHECK(Errors == 0);

	CHECK(TickUntil([&Errors]() { return Errors > 0; }));
	REQUIRE(EndedHolders == 0);
	CHECK(Error.Contains(TEXT("MaxSockets")));
	CHECK(bErrorOnGameThread);
	TickFrames(10);
	CHECK(Errors == 1);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: OnMessageSent of a send from another thread fires on that thread inside Send", WASM_WEBSOCKETS_TAG)
{
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	bool bConnected = false;
	bool bFailed = false;
	WebSocket->OnConnected().AddLambda([&bConnected]() { bConnected = true; });
	WebSocket->OnConnectionError().AddLambda([&bFailed](const FString& /*Error*/) { bFailed = true; });
	WebSocket->Connect();
	REQUIRE(TickUntil([&bConnected, &bFailed]() { return bConnected || bFailed; }));
	REQUIRE(bConnected);

	int32 SentCount = 0;
	uint32 SentThreadId = 0;
	WebSocket->OnMessageSent().AddLambda([&SentCount, &SentThreadId](const FString& /*Message*/)
	{
		++SentCount;
		SentThreadId = FPlatformTLS::GetCurrentThreadId();
	});
	uint32 SendingThreadId = 0;
	int32 SentCountWhenSendReturned = 0;
	FThread SendThread(TEXT("WasmWebSocketsTestSend"), [WebSocket, &SendingThreadId, &SentCount, &SentCountWhenSendReturned]()
	{
		SendingThreadId = FPlatformTLS::GetCurrentThreadId();
		WebSocket->Send(TEXT("sent from another thread"));
		SentCountWhenSendReturned = SentCount;
	});
	SendThread.Join();

	CHECK(SentCountWhenSendReturned == 1);
	CHECK(SentThreadId == SendingThreadId);
	TickFrames(10);
	CHECK(SentCount == 1);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: an invalid URL connected on another thread fails on the game thread after Connect returns", WASM_WEBSOCKETS_TAG)
{
	FBrowserWebSocketCounter Counter;
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(RefusedUrl());
	int32 Errors = 0;
	FString Error;
	bool bErrorOnGameThread = true;
	WebSocket->OnConnectionError().AddLambda([&Errors, &Error, &bErrorOnGameThread](const FString& InError)
	{
		++Errors;
		Error = InError;
		bErrorOnGameThread &= IsInGameThread();
	});
	int32 ErrorsWhenConnectReturned = INDEX_NONE;
	FThread ConnectThread(TEXT("WasmWebSocketsTestConnect"), [WebSocket, &Errors, &ErrorsWhenConnectReturned]()
	{
		WebSocket->Connect();
		ErrorsWhenConnectReturned = Errors;
	});
	ConnectThread.Join();
	CHECK(ErrorsWhenConnectReturned == 0);

	CHECK(TickUntil([&Errors]() { return Errors > 0; }));
	CHECK(Error == TEXT("Invalid URL"));
	CHECK(bErrorOnGameThread);
	TickFrames(10);
	CHECK(Errors == 1);
	CHECK(Counter.GetCount() == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a URL the browser would read differently fails as Invalid URL without a browser socket", WASM_WEBSOCKETS_TAG)
{
	struct FCase
	{
		const TCHAR* Name;
		FString Url;
		/** Logged, as GetUrlForLog writes the URL; empty when the URL is not logged */
		const TCHAR* ExpectedLog;
		/** Never logged; empty when the URL has no secret */
		const TCHAR* Secret;
	};
	const FCase Cases[] =
	{
		{ TEXT("tab"), TEXT("ws://evil.test\t.allowed.test/"), TEXT(""), TEXT("") },
		{ TEXT("newline"), TEXT("ws://evil.test\n.allowed.test/"), TEXT(""), TEXT("") },
		{ TEXT("NUL"), WithCharacter(TEXT("ws://evil.test_.allowed.test/"), 14, TEXT('\0')), TEXT(""), TEXT("") },
		{ TEXT("backslash"), TEXT("ws://evil.test\\.allowed.test/"), TEXT(""), TEXT("") },
		{ TEXT("unpaired high surrogate"), WithCharacter(TEXT("ws://evil.test_.allowed.test/x"), 14, static_cast<TCHAR>(0xD800)), TEXT(""), TEXT("") },
		{ TEXT("unpaired low surrogate"), WithCharacter(TEXT("ws://evil.test_.allowed.test/x"), 14, static_cast<TCHAR>(0xDC00)), TEXT(""), TEXT("") },
		{ TEXT("relative"), TEXT("webtests/websocketstests/echo/"), TEXT("webtests/websocketstests/echo/ is not an absolute"), TEXT("") },
		{ TEXT("root-relative"), TEXT("/webtests/websocketstests/echo/"), TEXT("/webtests/websocketstests/echo/ is not an absolute"), TEXT("") },
		{ TEXT("http"), TEXT("http://user:secret@evil.test/x?token=secret#secret"), TEXT("http://evil.test/x is not an absolute"), TEXT("secret") },
	};

	FBrowserWebSocketCounter Counter;
	FLogCapture Log;
	for (const FCase& Case : Cases)
	{
		INFO("case: " << TCHAR_TO_UTF8(Case.Name));
		TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(Case.Url);
		int32 Errors = 0;
		FString Error;
		WebSocket->OnConnectionError().AddLambda([&Errors, &Error](const FString& InError)
		{
			++Errors;
			Error = InError;
		});
		WebSocket->Connect();
		CHECK(Errors == 0);
		CHECK(TickUntil([&Errors]() { return Errors > 0; }));
		CHECK(Errors == 1);
		CHECK(Error == TEXT("Invalid URL"));
		if (*Case.ExpectedLog != TEXT('\0'))
		{
			CHECK(Log.HasLineContaining(Case.ExpectedLog));
		}
		if (*Case.Secret != TEXT('\0'))
		{
			CHECK(!Log.HasLineContaining(Case.Secret));
		}
	}
	TickFrames(10);
	CHECK(Counter.GetCount() == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: the domain allowlist judges the host the browser opens and refuses inside Connect", WASM_WEBSOCKETS_TAG)
{
	FScopedWebSocketAllowlist Allowlist({ TEXT("allowed.test"), TEXT(".allowed.test") });
	{
		INFO("GEngineIni: " << TCHAR_TO_UTF8(*GEngineIni));
		const UE::Core::FURLRequestFilter Filter(TEXT("Online.HttpManager"), GEngineIni);
		REQUIRE(Filter.IsRequestAllowed(TEXT("ws://allowed.test/")));
		REQUIRE(!Filter.IsRequestAllowed(TEXT("ws://evil.test/")));
	}

	struct FCase
	{
		const TCHAR* Name;
		FString Url;
		/** The URL as GetUrlForLog writes it, in the refusal's log line */
		const TCHAR* ExpectedLog;
		/** Never logged; empty when the URL has no secret */
		const TCHAR* Secret;
	};
	// U+1F600 as a surrogate pair, which converts to UTF-8 and back unchanged
	FString PairedSurrogate(TEXT("ws://evil__.test/"));
	PairedSurrogate[9] = static_cast<TCHAR>(0xD83D);
	PairedSurrogate[10] = static_cast<TCHAR>(0xDE00);
	const FCase Cases[] =
	{
		{ TEXT("user info naming the allowed host"), TEXT("ws://allowed.test@evil.test/"), TEXT("ws://evil.test/ is not allowlisted"), TEXT("allowed.test@") },
		{ TEXT("@ after the query delimiter"), TEXT("ws://evil.test?@allowed.test/"), TEXT("ws://evil.test is not allowlisted"), TEXT("@allowed.test") },
		{ TEXT("extra slash before user info"), TEXT("ws:///user:pw@evil.test/path"), TEXT("ws://evil.test/path is not allowlisted"), TEXT("user:pw") },
		{ TEXT("extra slashes before user info"), TEXT("ws:////user:pw@evil.test/path"), TEXT("ws://evil.test/path is not allowlisted"), TEXT("user:pw") },
		{ TEXT("user info, port, query and fragment"), TEXT("ws://user:secret@evil.test:8080/p?token=secret#secret"), TEXT("ws://evil.test:8080/p is not allowlisted"), TEXT("secret") },
		{ TEXT("suffix entry without its dot"), TEXT("ws://evilallowed.test/"), TEXT("ws://evilallowed.test/ is not allowlisted"), TEXT("") },
		{ TEXT("scheme not allowlisted"), TEXT("wss://allowed.test/"), TEXT("wss://allowed.test/ is not allowlisted"), TEXT("") },
		{ TEXT("paired surrogate"), PairedSurrogate, TEXT("is not allowlisted"), TEXT("") },
	};

	FBrowserWebSocketCounter Counter;
	FLogCapture Log;
	for (const FCase& Case : Cases)
	{
		INFO("case: " << TCHAR_TO_UTF8(Case.Name));
		TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(Case.Url);
		int32 Errors = 0;
		FString Error;
		WebSocket->OnConnectionError().AddLambda([&Errors, &Error](const FString& InError)
		{
			++Errors;
			Error = InError;
		});
		WebSocket->Connect();
		CHECK(Errors == 1);
		CHECK(Error == TEXT("Invalid Domain"));
		CHECK(Log.HasLineContaining(Case.ExpectedLog));
		if (*Case.Secret != TEXT('\0'))
		{
			CHECK(!Log.HasLineContaining(Case.Secret));
		}
	}
	TickFrames(10);
	CHECK(Counter.GetCount() == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a Connect after the module shut down reports it on the calling thread inside Connect", WASM_WEBSOCKETS_TAG)
{
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	ShutdownWebSockets();

	int32 Errors = 0;
	FString Error;
	uint32 ErrorThreadId = 0;
	WebSocket->OnConnectionError().AddLambda([&Errors, &Error, &ErrorThreadId](const FString& InError)
	{
		++Errors;
		Error = InError;
		ErrorThreadId = FPlatformTLS::GetCurrentThreadId();
	});
	uint32 ConnectingThreadId = 0;
	int32 ErrorsWhenConnectReturned = INDEX_NONE;
	FThread ConnectThread(TEXT("WasmWebSocketsTestConnect"), [WebSocket, &ConnectingThreadId, &Errors, &ErrorsWhenConnectReturned]()
	{
		ConnectingThreadId = FPlatformTLS::GetCurrentThreadId();
		WebSocket->Connect();
		ErrorsWhenConnectReturned = Errors;
	});
	ConnectThread.Join();

	CHECK(ErrorsWhenConnectReturned == 1);
	CHECK(ErrorThreadId == ConnectingThreadId);
	CHECK(Error == TEXT("WebSockets module shut down"));
	TickFrames(10);
	CHECK(Errors == 1);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a failed Connect is not reported after the module shut down", WASM_WEBSOCKETS_TAG)
{
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(RefusedUrl());
	int32 Errors = 0;
	WebSocket->OnConnectionError().AddLambda([&Errors](const FString& /*Error*/) { ++Errors; });
	WebSocket->Connect();
	ShutdownWebSockets();

	TickFrames(10);
	CHECK(Errors == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: no delegate fires after the module shut down with a received message queued", WASM_WEBSOCKETS_TAG)
{
	FBrowserWebSocketCounter Counter;
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	bool bConnected = false;
	bool bFailed = false;
	WebSocket->OnConnected().AddLambda([&bConnected]() { bConnected = true; });
	WebSocket->OnConnectionError().AddLambda([&bFailed](const FString& /*Error*/) { bFailed = true; });
	WebSocket->Connect();
	REQUIRE(TickUntil([&bConnected, &bFailed]() { return bConnected || bFailed; }));
	REQUIRE(bConnected);

	bool bShutDown = false;
	int32 DelegatesAfterShutdown = 0;
	WebSocket->OnMessageSent().AddLambda([&bShutDown, &DelegatesAfterShutdown](const FString& /*Message*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });
	WebSocket->OnMessage().AddLambda([&bShutDown, &DelegatesAfterShutdown](const FString& /*Message*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });
	WebSocket->OnRawMessage().AddLambda([&bShutDown, &DelegatesAfterShutdown](const void* /*Data*/, SIZE_T /*Size*/, SIZE_T /*BytesRemaining*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });
	WebSocket->OnClosed().AddLambda([&bShutDown, &DelegatesAfterShutdown](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });
	WebSocket->OnConnectionError().AddLambda([&bShutDown, &DelegatesAfterShutdown](const FString& /*Error*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });

	// The echo arrives while the game thread does not tick, so it waits in the incoming queue at the shutdown
	WebSocket->Send(TEXT("echoed before the shutdown"));
	REQUIRE(WaitWithoutTicking([&Counter]() { return Counter.GetMessageCount() >= 1; }));
	bShutDown = true;
	ShutdownWebSockets();

	TickFrames(30);
	CHECK(DelegatesAfterShutdown == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: no delegate fires after the module shut down with the close queued", WASM_WEBSOCKETS_TAG)
{
	FBrowserWebSocketCounter Counter;
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	bool bConnected = false;
	bool bFailed = false;
	WebSocket->OnConnected().AddLambda([&bConnected]() { bConnected = true; });
	WebSocket->OnConnectionError().AddLambda([&bFailed](const FString& /*Error*/) { bFailed = true; });
	WebSocket->Connect();
	REQUIRE(TickUntil([&bConnected, &bFailed]() { return bConnected || bFailed; }));
	REQUIRE(bConnected);

	bool bShutDown = false;
	int32 DelegatesAfterShutdown = 0;
	WebSocket->OnClosed().AddLambda([&bShutDown, &DelegatesAfterShutdown](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });
	WebSocket->OnConnectionError().AddLambda([&bShutDown, &DelegatesAfterShutdown](const FString& /*Error*/) { DelegatesAfterShutdown += bShutDown ? 1 : 0; });

	// The browser's close arrives while the game thread does not tick, so it waits in the incoming queue at the shutdown
	WebSocket->Close();
	REQUIRE(WaitWithoutTicking([&Counter]() { return Counter.GetCloseCount() == 1; }));
	bShutDown = true;
	ShutdownWebSockets();

	TickFrames(30);
	CHECK(DelegatesAfterShutdown == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: a delegate can shut the module down", WASM_WEBSOCKETS_TAG)
{
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	IWebSocket* Socket = WebSocket.Get();
	bool bShutDown = false;
	bool bFailed = false;
	WebSocket->OnConnected().AddLambda([Socket]() { Socket->Send(TEXT("shut down on the echo")); });
	WebSocket->OnMessage().AddLambda([this, &bShutDown](const FString& /*Message*/)
	{
		ShutdownWebSockets();
		bShutDown = true;
	});
	WebSocket->OnConnectionError().AddLambda([&bFailed](const FString& /*Error*/) { bFailed = true; });
	WebSocket->Connect();

	CHECK(TickUntil([&bShutDown, &bFailed]() { return bShutDown || bFailed; }));
	CHECK(bShutDown);
	TickFrames(10);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: no OnMessage follows an OnRawMessage listener that shut the module down", WASM_WEBSOCKETS_TAG)
{
	struct FState
	{
		bool bShutDown = false;
		bool bFailed = false;
		int32 Messages = 0;
		int32 DelegatesAfterShutdown = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	IWebSocket* Socket = WebSocket.Get();
	WebSocket->OnConnected().AddLambda([Socket]() { Socket->Send(TEXT("shut down on the raw echo")); });
	WebSocket->OnRawMessage().AddLambda([this, State](const void* /*Data*/, SIZE_T /*Size*/, SIZE_T /*BytesRemaining*/)
	{
		if (State->bShutDown)
		{
			++State->DelegatesAfterShutdown;
			return;
		}
		ShutdownWebSockets();
		State->bShutDown = true;
	});
	WebSocket->OnMessage().AddLambda([State](const FString& /*Message*/)
	{
		++State->Messages;
		State->DelegatesAfterShutdown += State->bShutDown ? 1 : 0;
	});
	WebSocket->OnClosed().AddLambda([State](int32 /*StatusCode*/, const FString& /*Reason*/, bool /*bWasClean*/) { State->DelegatesAfterShutdown += State->bShutDown ? 1 : 0; });
	WebSocket->OnConnectionError().AddLambda([State](const FString& /*Error*/)
	{
		State->bFailed = true;
		State->DelegatesAfterShutdown += State->bShutDown ? 1 : 0;
	});
	WebSocket->Connect();

	REQUIRE(TickUntil([State]() { return State->bShutDown || State->bFailed; }));
	REQUIRE(State->bShutDown);
	TickFrames(10);
	CHECK(State->Messages == 0);
	CHECK(State->DelegatesAfterShutdown == 0);
}

TEST_CASE_METHOD(FWasmWebSocketsFixture, "WebSockets on the web: an OnConnectionError listener can release the socket", WASM_WEBSOCKETS_TAG)
{
	// Refused inside Connect, with only the caller holding the socket
	TSharedPtr<IWebSocket> WebSocket = CreateWebSocket(UrlFor(TEXT("echo")));
	ShutdownWebSockets();
	TWeakPtr<IWebSocket> WeakWebSocket = WebSocket;
	bool bAliveInFirstListener = false;
	bool bAliveInSecondListener = false;
	// Whichever listener runs second must still find the socket alive
	WebSocket->OnConnectionError().AddLambda([&WebSocket, &WeakWebSocket, &bAliveInFirstListener](const FString& /*Error*/)
	{
		bAliveInFirstListener = WeakWebSocket.IsValid();
		WebSocket.Reset();
	});
	WebSocket->OnConnectionError().AddLambda([&WebSocket, &WeakWebSocket, &bAliveInSecondListener](const FString& /*Error*/)
	{
		bAliveInSecondListener = WeakWebSocket.IsValid();
		WebSocket.Reset();
	});

	WebSocket->Connect();
	CHECK(bAliveInFirstListener);
	CHECK(bAliveInSecondListener);
	CHECK(!WeakWebSocket.IsValid());
}
