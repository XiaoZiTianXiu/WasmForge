// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Links the web runtime modules that need no Engine module and checks each one a little. One
// line per check, then RUNTIMETEST PASS or RUNTIMETEST FAIL <name>. Runs in Node (the application check needs a page).
// A check that cannot run here prints check-skip and is named on the PASS line, so a skip never reads as a pass.
// With [HTTP] bUseNullHttp=true the http checks fail unless -AllowNullHttp is passed, which skips them.

#include "CoreMinimal.h"
#include "RequiredProgramMainCPPInclude.h"
#include "GenericPlatform/GenericApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformInput.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "PlatformHttp.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Containers/Ticker.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "SocketSubsystem.h"
#include "ft2build.h"
#include FT_FREETYPE_H

#include "Serialization/Archive.h"
#if PLATFORM_WASM
#include "WasmStartup.h"
#include <emscripten/em_asm.h>
#include <atomic>
#include <stdlib.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWasmRuntimeTest, Log, All);

IMPLEMENT_APPLICATION(WasmRuntimeTest, "WasmRuntimeTest");

namespace
{
	int32 GFailures = 0;
	FString GFirstFailure;
	TArray<FString> GSkipped;

	void Report(const TCHAR* Name, bool bPassed, const FString& Detail)
	{
		const FString Line = FString::Printf(TEXT("RUNTIMETEST %s %s %s"), bPassed ? TEXT("check-pass") : TEXT("check-fail"), Name, *Detail);
		UE_LOGF(LogWasmRuntimeTest, Display, "%ls", *Line);
		FPlatformMisc::LocalPrint(*Line);
		if (!bPassed && GFailures++ == 0)
		{
			GFirstFailure = Name;
		}
	}

	void ReportSkip(const TCHAR* Name, const FString& Reason)
	{
		const FString Line = FString::Printf(TEXT("RUNTIMETEST check-skip %s %s"), Name, *Reason);
		UE_LOGF(LogWasmRuntimeTest, Display, "%ls", *Line);
		FPlatformMisc::LocalPrint(*Line);
		GSkipped.AddUnique(Name);
	}

	bool IsNode()
	{
#if PLATFORM_WASM
		return FWasmStartup::IsNode();
#else
		return true;
#endif
	}

	// InputCore: the platform key maps name the DOM key codes the Wasm application reports (letters come from the char map)
	void CheckKeyMap()
	{
		uint32 Codes[256];
		FString Names[256];
		const uint32 Count = FPlatformInput::GetKeyMap(Codes, Names, UE_ARRAY_COUNT(Codes));
		FString NameOf13;
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			if (Codes[Index] == 13)
			{
				NameOf13 = Names[Index];
			}
		}
		const uint32 CharCount = FPlatformInput::GetCharKeyMap(Codes, Names, UE_ARRAY_COUNT(Codes));
		FString NameOfA;
		for (uint32 Index = 0; Index < CharCount; ++Index)
		{
			if (Codes[Index] == 'A')
			{
				NameOfA = Names[Index];
			}
		}
		Report(TEXT("keymap"), Count >= 50 && NameOf13 == TEXT("Enter") && NameOfA == TEXT("A"),
			FString::Printf(TEXT("keys=%u chars=%u code13=%s char65=%s"), Count, CharCount, *NameOf13, *NameOfA));
	}

	// Sockets: the browser's socket subsystem (SocketSubsystemWasm.cpp) carries datagrams over a WebSocket relay, so it reports a
	// network device; it answers address queries with loopback and creates no stream socket (the browser has none). No datagram
	// socket is made here: that needs the relay's WebSocket on the page
	void CheckSockets()
	{
		ISocketSubsystem* Subsystem = ISocketSubsystem::Get();
		FString HostName;
		const bool bPass = Subsystem != nullptr && Subsystem->HasNetworkDevice() && Subsystem->GetHostName(HostName)
			&& Subsystem->CreateSocket(NAME_Stream, TEXT("WasmRuntimeTest"), NAME_None) == nullptr
			&& Subsystem->GetLastErrorCode() == SE_EPROTONOSUPPORT;
		Report(TEXT("sockets"), bPass, FString::Printf(TEXT("platform-subsystem=%s host=%s"), Subsystem ? Subsystem->GetSocketAPIName() : TEXT("none"), *HostName));
	}

	// HTTP: requests go through the browser's fetch() (WasmHttp.cpp). All requests are in flight at once and the test thread only
	// ticks, so nothing blocks. In Node: a data: URL, a refused connection (a GET: ConnectionError; a POST: Other, since the
	// browser does not say whether the server got it), and a URL with no host, which fails as Other with no response (as libcurl refuses it; a browser would read it
	// against the page's address). In a page also: the page's own origin (200), a missing file (404), and a POST to the page
	// server's __echo, whose body must come back. The page server's contract (the harness's serve_page.py): POST <folder>__echo
	// answers 200 with the request body, and GET <folder>__reachable answers 200 with Access-Control-Allow-Origin: *.
	// http-cors: the same server under another host name, which the browser refuses (CORS: the server sends no
	// Access-Control-Allow-Origin), seen by a GET as a connection error with no response. Since a refused connection looks the
	// same, it runs only once a CORS-allowed request (__reachable) has reached that host name; otherwise it is skipped.
	struct FHttpCase
	{
		const TCHAR* Name;
		FString Verb;
		FString Url;
		TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request;
		bool bDone = false;
		bool bSucceeded = false;
		int32 Code = 0;
		EHttpFailureReason Failure = EHttpFailureReason::None;
		FString Body;
		FString EffectiveUrl;
		bool bHasResponse = false;
	};

	void StartHttpCase(FHttpCase& Case)
	{
		Case.Request = FHttpModule::Get().CreateRequest();
		Case.Request->SetVerb(Case.Verb);
		Case.Request->SetURL(Case.Url);
		if (Case.Verb == TEXT("POST"))
		{
			Case.Request->SetHeader(TEXT("Content-Type"), TEXT("text/plain"));
			Case.Request->SetContentAsString(TEXT("WasmRuntimeTest request body"));
		}
		Case.Request->OnProcessRequestComplete().BindLambda([&Case](FHttpRequestPtr, FHttpResponsePtr Response, bool bSucceeded)
		{
			Case.bDone = true;
			Case.bSucceeded = bSucceeded;
			Case.Failure = Case.Request->GetFailureReason();
			Case.bHasResponse = Response.IsValid();
			if (Response.IsValid())
			{
				Case.Code = Response->GetResponseCode();
				Case.Body = Response->GetContentAsString();
				Case.EffectiveUrl = Response->GetEffectiveURL();
			}
		});
		if (!Case.Request->ProcessRequest())
		{
			Case.bDone = true;
		}
	}

	/** Ticks until every case is done (false on the time limit); the requests run meanwhile */
	bool WaitForHttpCases(TArray<FHttpCase*> Cases, double LimitSeconds)
	{
		const double Start = FPlatformTime::Seconds();
		double Last = Start;
		while (Cases.ContainsByPredicate([](const FHttpCase* Case) { return !Case->bDone; }))
		{
			if (FPlatformTime::Seconds() - Start > LimitSeconds)
			{
				return false;
			}
			FPlatformProcess::Sleep(0.01f);
			const double Now = FPlatformTime::Seconds();
			FTSTicker::GetCoreTicker().Tick(float(Now - Last));
			Last = Now;
		}
		return true;
	}

	/**
	 * Before a check returns: its completion delegates capture its stack, so they are unbound, and a request still in flight (the
	 * check gave up waiting) is cancelled
	 */
	void ReleaseHttpRequest(const TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>& Request)
	{
		if (Request.IsValid())
		{
			Request->OnProcessRequestComplete().Unbind();
			if (!EHttpRequestStatus::IsFinished(Request->GetStatus()))
			{
				Request->CancelRequest();
			}
		}
	}

	FString DescribeHttpCase(const FHttpCase& Case)
	{
		return FString::Printf(TEXT("%s:done=%d,ok=%d,code=%d,failure=%s,response=%d,bytes=%d"), Case.Name, Case.bDone, Case.bSucceeded, Case.Code,
			LexToString(Case.Failure), Case.bHasResponse, Case.Body.Len());
	}

	/** [HTTP] bUseNullHttp: every request is a null request, which never touches a network */
	bool IsNullHttp()
	{
		bool bUseNullHttp = false;
		GConfig->GetBool(TEXT("HTTP"), TEXT("bUseNullHttp"), bUseNullHttp, GEngineIni);
		return bUseNullHttp;
	}

	/**
	 * Reports an http check that null HTTP keeps from running: a failure, since a green run must mean fetch() was exercised,
	 * unless -AllowNullHttp asks for it to be skipped
	 */
	void ReportNullHttp(const TCHAR* Name)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("AllowNullHttp")))
		{
			ReportSkip(Name, TEXT("[HTTP] bUseNullHttp=true (-AllowNullHttp)"));
		}
		else
		{
			Report(Name, false, TEXT("[HTTP] bUseNullHttp=true, so no request reaches fetch(); set it false, or pass -AllowNullHttp to skip"));
		}
	}

	/** The folder of the page's address (empty under Node), so a check names files next to the page with absolute URLs */
	FString GetPageFolderUrl()
	{
#if PLATFORM_WASM
		char* Href = static_cast<char*>(MAIN_THREAD_EM_ASM_PTR({
			return stringToNewUTF8((typeof location !== "undefined" && location.href) ? location.href : "");
		}));
		FString PageUrl = UTF8_TO_TCHAR(Href);
		free(Href);
		int32 FragmentStart = INDEX_NONE;
		if (PageUrl.FindChar(TEXT('#'), FragmentStart))
		{
			PageUrl.LeftInline(FragmentStart);
		}
		int32 QueryStart = INDEX_NONE;
		if (PageUrl.FindChar(TEXT('?'), QueryStart))
		{
			PageUrl.LeftInline(QueryStart);
		}
		int32 LastSlash = INDEX_NONE;
		return PageUrl.FindLastChar(TEXT('/'), LastSlash) ? PageUrl.Left(LastSlash + 1) : FString();
#else
		return FString();
#endif
	}

	/** A CORS refusal (see the HTTP comment above), as its own check so a skip is named on the PASS line */
	void CheckHttpCrossOrigin(const FHttpCase& Page)
	{
		if (IsNode())
		{
			ReportSkip(TEXT("http-cors"), TEXT("needs a page"));
			return;
		}
		// The same file on the same server under another host name is another origin. Only a page served from 127.0.0.1 or
		// localhost has such a second name
		const FString Host = FPlatformHttp::GetUrlDomain(Page.EffectiveUrl);
		if (Host != TEXT("127.0.0.1") && Host != TEXT("localhost"))
		{
			ReportSkip(TEXT("http-cors"), FString::Printf(TEXT("page host '%s' has no second name"), *Host));
			return;
		}
		const FString OtherName = (Host == TEXT("127.0.0.1")) ? TEXT("localhost") : TEXT("127.0.0.1");
		const FString OtherOrigin = TEXT("://") + OtherName;
		const FString PageFolder = GetPageFolderUrl().Replace(*(TEXT("://") + Host), *OtherOrigin);

		// A refused connection fails just as a CORS refusal does, so the other name must first be shown to reach the server
		FHttpCase Reachable{ TEXT("reachable"), TEXT("GET"), PageFolder + TEXT("__reachable") };
		StartHttpCase(Reachable);
		const bool bReachableDone = WaitForHttpCases({ &Reachable }, 30.0);
		ReleaseHttpRequest(Reachable.Request);
		if (!bReachableDone || !Reachable.bSucceeded || Reachable.Code != 200)
		{
			ReportSkip(TEXT("http-cors"), FString::Printf(TEXT("%s does not reach the page server with CORS allowed (%s)"), *OtherName, *DescribeHttpCase(Reachable)));
			return;
		}

		FHttpCase CrossOrigin{ TEXT("cors"), TEXT("GET"), Page.EffectiveUrl.Replace(*(TEXT("://") + Host), *OtherOrigin) };
		StartHttpCase(CrossOrigin);
		bool bPassed = WaitForHttpCases({ &CrossOrigin }, 30.0);
		bPassed = bPassed && !CrossOrigin.bSucceeded && CrossOrigin.Failure == EHttpFailureReason::ConnectionError && !CrossOrigin.bHasResponse;
		ReleaseHttpRequest(CrossOrigin.Request);
		Report(TEXT("http-cors"), bPassed, DescribeHttpCase(Reachable) + TEXT(" ") + DescribeHttpCase(CrossOrigin));
	}

	void CheckHttp()
	{
		FModuleManager::LoadModuleChecked<FHttpModule>(TEXT("HTTP"));
		if (IsNullHttp())
		{
			ReportNullHttp(TEXT("http"));
			return;
		}
		const double Start = FPlatformTime::Seconds();

		// "UE web fetch" in base64
		FHttpCase Data{ TEXT("data"), TEXT("GET"), TEXT("data:text/plain;base64,VUUgd2ViIGZldGNo") };
		FHttpCase Refused{ TEXT("refused"), TEXT("GET"), TEXT("http://127.0.0.1:9/") };
		// The same failure on a POST is Other: the browser does not say whether the server got the request
		FHttpCase RefusedPost{ TEXT("refused-post"), TEXT("POST"), TEXT("http://127.0.0.1:9/") };
		FHttpCase NoHost{ TEXT("no-host"), TEXT("GET"), TEXT("/index.html") };
		TArray<FHttpCase*> Cases = { &Data, &Refused, &RefusedPost, &NoHost };
		const FString PageFolder = GetPageFolderUrl();
		FHttpCase Page{ TEXT("page"), TEXT("GET"), PageFolder + TEXT("index.html") };
		FHttpCase Missing{ TEXT("missing"), TEXT("GET"), PageFolder + TEXT("no-such-file-wasm-runtime-test.txt") };
		FHttpCase Post{ TEXT("post"), TEXT("POST"), PageFolder + TEXT("__echo") };
		if (!IsNode())
		{
			Cases.Append({ &Page, &Missing, &Post });
		}
		for (FHttpCase* Case : Cases)
		{
			StartHttpCase(*Case);
		}
		const double StartedIn = FPlatformTime::Seconds() - Start;
		bool bPassed = WaitForHttpCases(Cases, 30.0);

		bPassed = bPassed && Data.bSucceeded && Data.Code == 200 && Data.Body == TEXT("UE web fetch");
		bPassed = bPassed && !Refused.bSucceeded && Refused.Failure == EHttpFailureReason::ConnectionError && !Refused.bHasResponse;
		bPassed = bPassed && !RefusedPost.bSucceeded && RefusedPost.Failure == EHttpFailureReason::Other && !RefusedPost.bHasResponse;
		bPassed = bPassed && !NoHost.bSucceeded && NoHost.Failure == EHttpFailureReason::Other && !NoHost.bHasResponse;
		if (!IsNode())
		{
			bPassed = bPassed && Page.bSucceeded && Page.Code == 200 && Page.Body.Len() > 0 && Page.EffectiveUrl.StartsWith(TEXT("http"));
			bPassed = bPassed && Missing.bSucceeded && Missing.Code == 404;
			bPassed = bPassed && Post.bSucceeded && Post.Code == 200 && Post.Body == TEXT("WasmRuntimeTest request body");
		}

		FString Detail = FString::Printf(TEXT("fetch: started %d requests in %.1f ms, all done in %.0f ms;"), Cases.Num(), StartedIn * 1000.0,
			(FPlatformTime::Seconds() - Start) * 1000.0);
		for (const FHttpCase* Case : Cases)
		{
			Detail += TEXT(" ") + DescribeHttpCase(*Case);
			ReleaseHttpRequest(Case->Request);
		}
		Report(TEXT("http"), bPassed, Detail);

		CheckHttpCrossOrigin(Page);
	}

	// HTTP against a stub: fetch() on the main thread is wrapped for one host that cannot exist (.invalid), which answers with
	// the request's own body (a fixed text for a request without one) and echoes its method and headers. Checks what a server
	// would see and how responses are read: a gzip body goes out byte for byte with its Content-Encoding, a lower-case
	// content-type header reads back through GetContentType(), and a body stream that refuses the body fails the request. A
	// request to a server that never answers fails once no response head arrived in time (fetch() shows nothing before it):
	// a ConnectionError without a body, TimedOut with one; and a cancelled one fails as cancelled; both still complete (their completion delegates run). GetContentLength() reports the Content-Length header, and a 9 MiB body
	// reaches a receive stream in pieces as it arrives, not as one buffer at the end.
	static void InstallHttpStub()
	{
#if PLATFORM_WASM
		MAIN_THREAD_EM_ASM({
			if (globalThis.__ueRuntimeTestStub) { return; }
			globalThis.__ueRuntimeTestStub = true;
			var Real = globalThis.fetch;
			globalThis.fetch = function(Input, Init) {
				var Url = typeof Input === "string" ? Input : Input.url;
				if (Url.indexOf("https://wasm-runtime-test.invalid/") !== 0) { return Real.apply(this, arguments); }
				// The engine passes a Request (its method, headers, body and signal); a URL with an init object works too
				var Req = typeof Input === "string" ? new Request(Input, Init) : Input;
				if (Url.indexOf("/drop") > 0) {
					// Answers, then the connection drops in the middle of the body
					var Dropping = new ReadableStream({ start: function(Controller) {
						Controller.enqueue(new TextEncoder().encode("partial"));
						setTimeout(function() { Controller.error(new TypeError("network connection lost")); }, 50);
					} });
					return Promise.resolve(new Response(Dropping, { status: 200 }));
				}
				if (Url.indexOf("/length") > 0) {
					// A Content-Length header that differs from the bytes sent: GetContentLength() reports the header
					return Promise.resolve(new Response(new TextEncoder().encode("short body"), { status: 200, headers: { "content-length": "12345" } }));
				}
				if (Url.indexOf("/big") > 0) {
					// 9 MiB, so the body crosses the main thread in several pieces
					var Big = new Uint8Array(9 << 20);
					for (var Index = 0; Index < Big.length; Index += 4096) { Big[Index] = (Index >> 12) & 255; }
					return Promise.resolve(new Response(Big, { status: 200 }));
				}
				if (Url.indexOf("/slow") > 0) {
					// A body that keeps coming (64 KiB every 20 ms for 10 s), for a cancel in the middle of it
					var Sent = 0;
					var Slow = new ReadableStream({ pull: function(Controller) {
						return new Promise(function(Resolve) { setTimeout(Resolve, 20); }).then(function() {
							if (Sent >= 500) { Controller.close(); return; }
							Sent += 1;
							Controller.enqueue(new Uint8Array(65536));
						});
					} });
					return Promise.resolve(new Response(Slow, { status: 200 }));
				}
				if (Url.indexOf("/head-big") > 0) {
					// No body, and a Content-Length over 2 GiB (the size of what a GET would get)
					return Promise.resolve(new Response(null, { status: 200, headers: { "content-length": "3000000000" } }));
				}
				if (Url.indexOf("/hang") > 0) {
					// Never answers; settles only when the request is aborted
					return new Promise(function(Resolve, Reject) {
						Req.signal.addEventListener("abort", function() { Reject(new DOMException("aborted", "AbortError")); });
					});
				}
				return Req.arrayBuffer().then(function(Buffer) {
					var Body = Buffer.byteLength > 0 ? new Uint8Array(Buffer) : new TextEncoder().encode("UE web fetch stub body");
					return new Response(Body, { status: 200, headers: {
						"content-type": "application/x-wasm-runtime-test",
						"x-echo-method": Req.method,
						"x-echo-content-encoding": Req.headers.get("content-encoding") || "",
						"x-echo-content-type": Req.headers.get("content-type") || "",
						"x-echo-utf8": Req.headers.get("x-utf8") || "" } });
				});
			};
		});
#endif
	}

	/**
	 * An archive that counts what is written to it and how often (read by the check while the HTTP thread writes), and checks each
	 * byte against the stub's /big body: (Offset >> 12) & 255 at every multiple of 4096, zero elsewhere
	 */
	class FCountingArchive : public FArchive
	{
	public:
		FCountingArchive() { SetIsSaving(true); }
		virtual void Serialize(void* Data, int64 Length) override
		{
			const int64 Offset = Bytes.load();
			const uint8* Bytes8 = static_cast<const uint8*>(Data);
			for (int64 Index = 0; Index < Length; ++Index)
			{
				const int64 Position = Offset + Index;
				const uint8 Expected = (Position % 4096 == 0) ? uint8((Position >> 12) & 255) : uint8(0);
				if (Bytes8[Index] != Expected)
				{
					bPatternMatches = false;
				}
			}
			Bytes += Length;
			++Calls;
		}
		std::atomic<int64> Bytes = 0;
		std::atomic<int32> Calls = 0;
		std::atomic<bool> bPatternMatches = true;
	};

	/** An archive that refuses everything written to it */
	class FRefusingArchive : public FArchive
	{
	public:
		FRefusingArchive() { SetIsSaving(true); }
		virtual void Serialize(void* Data, int64 Length) override { SetError(); }
	};

	void CheckHttpStub()
	{
		FHttpModule& Http = FModuleManager::LoadModuleChecked<FHttpModule>(TEXT("HTTP"));
		if (IsNullHttp())
		{
			ReportNullHttp(TEXT("http-stub"));
			return;
		}
		InstallHttpStub();

		// 1 s connection and activity timeouts for the requests to a server that never answers (a request waits for its response
		// head up to the longer of the two), restored once the check ends
		const float ConnectionTimeoutBefore = Http.GetHttpConnectionTimeout();
		const float ActivityTimeoutBefore = Http.GetHttpActivityTimeout();
		GConfig->SetFloat(TEXT("HTTP"), TEXT("HttpConnectionTimeout"), 1.0f, GEngineIni);
		GConfig->SetFloat(TEXT("HTTP"), TEXT("HttpActivityTimeout"), 1.0f, GEngineIni);
		Http.UpdateConfigs();
		ON_SCOPE_EXIT
		{
			GConfig->SetFloat(TEXT("HTTP"), TEXT("HttpConnectionTimeout"), ConnectionTimeoutBefore, GEngineIni);
			GConfig->SetFloat(TEXT("HTTP"), TEXT("HttpActivityTimeout"), ActivityTimeoutBefore, GEngineIni);
			FHttpModule::Get().UpdateConfigs();
		};

		// "UE web fetch gzip body", gzip-compressed
		static const uint8 GzipBody[] = { 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x0b, 0x75, 0x55, 0x28, 0x4f, 0x4d,
			0x52, 0x48, 0x4b, 0x2d, 0x49, 0xce, 0x50, 0x48, 0xaf, 0xca, 0x2c, 0x50, 0x48, 0xca, 0x4f, 0xa9, 0x04, 0x00, 0x7d, 0xb8, 0xc2, 0xa1,
			0x16, 0x00, 0x00, 0x00 };
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Gzip = Http.CreateRequest();
		Gzip->SetVerb(TEXT("POST"));
		Gzip->SetURL(TEXT("https://wasm-runtime-test.invalid/echo"));
		Gzip->SetHeader(TEXT("Content-Type"), TEXT("application/octet-stream"));
		Gzip->SetHeader(TEXT("Content-Encoding"), TEXT("gzip"));
		// A non-ASCII value goes out as its UTF-8 bytes (as libcurl sends it) and reads back the same
		Gzip->SetHeader(TEXT("X-Utf8"), TEXT("caf\u00e9 \u20ac"));
		Gzip->SetContent(TArray<uint8>(GzipBody, UE_ARRAY_COUNT(GzipBody)));

		// The server answers, then the connection drops mid-body: Other with the response kept, holding the bytes that arrived
		// before the drop (not a ConnectionError, which would tell the retry system the server never got the request)
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Drop = Http.CreateRequest();
		Drop->SetVerb(TEXT("GET"));
		Drop->SetURL(TEXT("https://wasm-runtime-test.invalid/drop"));

		// Requests the browser cannot make fail as Other with no response: a scheme fetch() does not load, and a header value
		// holding a line break (one value, which the browser refuses, not two header lines)
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> BadScheme = Http.CreateRequest();
		BadScheme->SetVerb(TEXT("GET"));
		BadScheme->SetURL(TEXT("ftp://wasm-runtime-test.invalid/file"));
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> BadHeader = Http.CreateRequest();
		BadHeader->SetVerb(TEXT("GET"));
		BadHeader->SetURL(TEXT("https://wasm-runtime-test.invalid/echo"));
		BadHeader->SetHeader(TEXT("X-Bad"), TEXT("one\nX-Injected: two"));

		// A POST with a body to a server that never answers: fetch() shows nothing before the response head, so the request fails
		// on the timeout, as TimedOut (which the retry system does not send again: the browser does not say how much of the body
		// went out), and completes. The GET without a body (Hang) fails as a ConnectionError
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HangPost = Http.CreateRequest();
		HangPost->SetVerb(TEXT("POST"));
		HangPost->SetURL(TEXT("https://wasm-runtime-test.invalid/hang/post"));
		HangPost->SetContent(TArray<uint8>(GzipBody, UE_ARRAY_COUNT(GzipBody)));

		// A POST without a Content-Type goes out with libcurl's default
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> NoType = Http.CreateRequest();
		NoType->SetVerb(TEXT("POST"));
		NoType->SetURL(TEXT("https://wasm-runtime-test.invalid/echo"));
		NoType->SetContentAsString(TEXT("a=1"));

		// A HEAD whose Content-Length is over 2 GiB has no body to hold: it succeeds
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HeadBig = Http.CreateRequest();
		HeadBig->SetVerb(TEXT("HEAD"));
		HeadBig->SetURL(TEXT("https://wasm-runtime-test.invalid/head-big"));

		// A request with a receive stream cancelled while its body arrives fails as Cancelled (the cancel detaches the stream
		// before the abort runs; that is not a stream refusal)
		TSharedRef<FCountingArchive> SlowCounter = MakeShared<FCountingArchive>();
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> SlowCancelled = Http.CreateRequest();
		SlowCancelled->SetVerb(TEXT("GET"));
		SlowCancelled->SetURL(TEXT("https://wasm-runtime-test.invalid/slow"));
		SlowCancelled->SetResponseBodyReceiveStream(SlowCounter);

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Refused = Http.CreateRequest();
		Refused->SetVerb(TEXT("GET"));
		Refused->SetURL(TEXT("https://wasm-runtime-test.invalid/stream"));
		Refused->SetResponseBodyReceiveStream(MakeShared<FRefusingArchive>());

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Hang = Http.CreateRequest();
		Hang->SetVerb(TEXT("GET"));
		Hang->SetURL(TEXT("https://wasm-runtime-test.invalid/hang"));

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Length = Http.CreateRequest();
		Length->SetVerb(TEXT("GET"));
		Length->SetURL(TEXT("https://wasm-runtime-test.invalid/length"));

		TSharedRef<FCountingArchive> Counter = MakeShared<FCountingArchive>();
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Big = Http.CreateRequest();
		Big->SetVerb(TEXT("GET"));
		Big->SetURL(TEXT("https://wasm-runtime-test.invalid/big"));
		Big->SetResponseBodyReceiveStream(Counter);

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Cancelled = Http.CreateRequest();
		Cancelled->SetVerb(TEXT("GET"));
		Cancelled->SetURL(TEXT("https://wasm-runtime-test.invalid/hang/cancel"));

		struct FResult
		{
			bool bDone = false;
			int32 Completions = 0;
			bool bSucceeded = false;
			FHttpResponsePtr Response;
			double DoneAt = 0.0;
		};
		FResult GzipResult, RefusedResult, HangResult, CancelledResult, LengthResult, BigResult, DropResult, BadSchemeResult, BadHeaderResult, HangPostResult,
			NoTypeResult, HeadBigResult, SlowCancelledResult;
		TArray<TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>> All = { { Gzip, &GzipResult }, { Refused, &RefusedResult },
			{ Hang, &HangResult }, { Cancelled, &CancelledResult }, { Length, &LengthResult }, { Big, &BigResult }, { Drop, &DropResult },
			{ BadScheme, &BadSchemeResult }, { BadHeader, &BadHeaderResult }, { HangPost, &HangPostResult }, { NoType, &NoTypeResult },
			{ HeadBig, &HeadBigResult }, { SlowCancelled, &SlowCancelledResult } };
		for (TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item : All)
		{
			FResult& Result = *Item.Value;
			Item.Key->OnProcessRequestComplete().BindLambda([&Result](FHttpRequestPtr, FHttpResponsePtr Response, bool bSucceeded)
			{
				Result.bDone = true;
				++Result.Completions;
				Result.bSucceeded = bSucceeded;
				Result.Response = Response;
				Result.DoneAt = FPlatformTime::Seconds();
			});
		}
		for (TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item : All)
		{
			if (!Item.Key->ProcessRequest())
			{
				Item.Value->bDone = true;
			}
		}
		bool bCancelSent = false;
		bool bSlowCancelSent = false;
		auto Pending = [&All]() { return All.ContainsByPredicate([](const TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item) { return !Item.Value->bDone; }); };

		const double Start = FPlatformTime::Seconds();
		double Last = Start;
		double AllDoneAt = 0.0;
		// Once all are done, ticks one more second, so a request completed twice would show it
		while (FPlatformTime::Seconds() - Start < 30.0 && (Pending() || AllDoneAt == 0.0 || FPlatformTime::Seconds() - AllDoneAt < 1.0))
		{
			if (!bCancelSent && FPlatformTime::Seconds() - Start > 0.2)
			{
				Cancelled->CancelRequest();
				bCancelSent = true;
			}
			if (!bSlowCancelSent && SlowCounter->Bytes > 0)
			{
				SlowCancelled->CancelRequest();
				bSlowCancelSent = true;
			}
			if (AllDoneAt == 0.0 && !Pending())
			{
				AllDoneAt = FPlatformTime::Seconds();
			}
			FPlatformProcess::Sleep(0.01f);
			const double Now = FPlatformTime::Seconds();
			FTSTicker::GetCoreTicker().Tick(float(Now - Last));
			Last = Now;
		}
		ON_SCOPE_EXIT
		{
			for (TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item : All)
			{
				ReleaseHttpRequest(Item.Key);
			}
		};
		const bool bOnce = !All.ContainsByPredicate([](const TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item) { return Item.Value->Completions > 1; });
		const bool bDropped = DropResult.bDone && !DropResult.bSucceeded && Drop->GetFailureReason() == EHttpFailureReason::Other
			&& DropResult.Response.IsValid() && DropResult.Response->GetResponseCode() == 200
			&& DropResult.Response->GetContentAsString() == TEXT("partial");
		const bool bBadSchemeRefused = BadSchemeResult.bDone && !BadSchemeResult.bSucceeded && BadScheme->GetFailureReason() == EHttpFailureReason::Other && !BadSchemeResult.Response.IsValid();
		const bool bBadHeaderRefused = BadHeaderResult.bDone && !BadHeaderResult.bSucceeded && BadHeader->GetFailureReason() == EHttpFailureReason::Other && !BadHeaderResult.Response.IsValid();
		// The requests to the server that never answers end on the 1 s connection timeout, not at once
		auto EndedOnTimeout = [Start](const FResult& Result) { return Result.bDone && Result.DoneAt - Start >= 0.9; };
		const bool bHangPostTimedOut = EndedOnTimeout(HangPostResult) && !HangPostResult.bSucceeded && HangPost->GetFailureReason() == EHttpFailureReason::TimedOut
			&& !HangPostResult.Response.IsValid();
		const bool bDefaultType = NoTypeResult.bSucceeded && NoTypeResult.Response.IsValid()
			&& NoTypeResult.Response->GetHeader(TEXT("x-echo-content-type")) == TEXT("application/x-www-form-urlencoded");
		const bool bHeadBig = HeadBigResult.bSucceeded && HeadBigResult.Response.IsValid() && HeadBigResult.Response->GetContentLength() == 3000000000ull;
		const bool bSlowCancelled = SlowCancelledResult.bDone && !SlowCancelledResult.bSucceeded && SlowCancelled->GetFailureReason() == EHttpFailureReason::Cancelled;

		const FHttpResponsePtr GzipResponse = GzipResult.Response;
		const bool bGzipBody = GzipResult.bSucceeded && GzipResponse.IsValid() && GzipResponse->GetResponseCode() == 200
			&& GzipResponse->GetContent() == TArray<uint8>(GzipBody, UE_ARRAY_COUNT(GzipBody))
			&& GzipResponse->GetHeader(TEXT("x-echo-method")) == TEXT("POST")
			&& GzipResponse->GetHeader(TEXT("x-echo-content-encoding")) == TEXT("gzip")
			&& GzipResponse->GetHeader(TEXT("x-echo-content-type")) == TEXT("application/octet-stream")
			&& GzipResponse->GetHeader(TEXT("x-echo-utf8")) == TEXT("caf\u00e9 \u20ac")
			// The request still reads back the body it was given, after it was sent
			&& Gzip->GetContent() == TArray<uint8>(GzipBody, UE_ARRAY_COUNT(GzipBody)) && Gzip->GetContentLength() == UE_ARRAY_COUNT(GzipBody);
		const bool bContentType = GzipResponse.IsValid() && GzipResponse->GetContentType() == TEXT("application/x-wasm-runtime-test")
			&& GzipResponse->GetHeader(TEXT("CONTENT-TYPE")) == TEXT("application/x-wasm-runtime-test");
		const bool bStreamRefused = RefusedResult.bDone && !RefusedResult.bSucceeded && Refused->GetStatus() == EHttpRequestStatus::Failed
			&& Refused->GetFailureReason() == EHttpFailureReason::Other;

		const bool bHangTimedOut = EndedOnTimeout(HangResult) && !HangResult.bSucceeded && Hang->GetFailureReason() == EHttpFailureReason::ConnectionError
			&& !HangResult.Response.IsValid();
		const bool bCancelledDone = CancelledResult.bDone && !CancelledResult.bSucceeded && Cancelled->GetFailureReason() == EHttpFailureReason::Cancelled;
		const bool bLengthFromHeader = LengthResult.bSucceeded && LengthResult.Response.IsValid() && LengthResult.Response->GetContentLength() == 12345
			&& LengthResult.Response->GetContent().Num() == 10;
		// The 9 MiB body reaches the receive stream in pieces (4 MiB at most each), none of it in the payload
		const bool bStreamed = BigResult.bSucceeded && BigResult.Response.IsValid() && Counter->Bytes == (9 << 20) && Counter->Calls >= 3
			&& Counter->bPatternMatches && BigResult.Response->GetContent().Num() == 0;

		const bool bPassed = bGzipBody && bContentType && bStreamRefused && bHangTimedOut && bCancelledDone && bLengthFromHeader && bStreamed
			&& bOnce && bDropped && bBadSchemeRefused && bBadHeaderRefused && bHangPostTimedOut && bDefaultType && bHeadBig && bSlowCancelled;
		Report(TEXT("http-stub"), bPassed, FString::Printf(
			TEXT("content-length: ok=%d header=%llu bytes=%d; big-stream: ok=%d bytes=%lld pieces=%d payload=%d; hang: done=%d failure=%s; cancel: done=%d completions=%d failure=%s; ")
			TEXT("gzip-post: ok=%d bytes=%d echoed-encoding=%s utf8-header=%d; content-type: '%s'; refused-stream: done=%d ok=%d status=%s failure=%s; ")
			TEXT("drop-after-answer: done=%d failure=%s response=%d; bad-scheme: failure=%s response=%d; bad-header: failure=%s response=%d; hang-post: done=%d failure=%s; completed-once=%d; ")
			TEXT("default-content-type=%d; head-big: ok=%d; stream-cancel: done=%d failure=%s bytes=%lld"),
			LengthResult.bSucceeded, LengthResult.Response.IsValid() ? LengthResult.Response->GetContentLength() : 0ull,
			LengthResult.Response.IsValid() ? LengthResult.Response->GetContent().Num() : -1,
			BigResult.bSucceeded, Counter->Bytes.load(), Counter->Calls.load(), BigResult.Response.IsValid() ? BigResult.Response->GetContent().Num() : -1,
			HangResult.bDone, LexToString(Hang->GetFailureReason()), CancelledResult.bDone, CancelledResult.Completions, LexToString(Cancelled->GetFailureReason()),
			GzipResult.bSucceeded, GzipResponse.IsValid() ? GzipResponse->GetContent().Num() : -1,
			GzipResponse.IsValid() ? *GzipResponse->GetHeader(TEXT("x-echo-content-encoding")) : TEXT("none"),
			GzipResponse.IsValid() && GzipResponse->GetHeader(TEXT("x-echo-utf8")) == TEXT("caf\u00e9 \u20ac"),
			GzipResponse.IsValid() ? *GzipResponse->GetContentType() : TEXT("none"),
			RefusedResult.bDone, RefusedResult.bSucceeded, EHttpRequestStatus::ToString(Refused->GetStatus()), LexToString(Refused->GetFailureReason()),
			DropResult.bDone, LexToString(Drop->GetFailureReason()), DropResult.Response.IsValid(),
			LexToString(BadScheme->GetFailureReason()), BadSchemeResult.Response.IsValid(),
			LexToString(BadHeader->GetFailureReason()), BadHeaderResult.Response.IsValid(),
			HangPostResult.bDone, LexToString(HangPost->GetFailureReason()), bOnce,
			bDefaultType, bHeadBig, SlowCancelledResult.bDone, LexToString(SlowCancelled->GetFailureReason()), SlowCounter->Bytes.load()));
	}

	// The domain allowlist approves the host fetch() goes to, as the browser reads the URL: in an https URL a backslash ends the host,
	// so with .wasm-runtime-test.invalid allowed, https://example.com\@a.wasm-runtime-test.invalid/ (example.com to the browser) is
	// refused before any fetch, while the stub's own host is still reached
	void CheckHttpAllowlist()
	{
#if PLATFORM_WASM
		FHttpModule& Http = FModuleManager::LoadModuleChecked<FHttpModule>(TEXT("HTTP"));
		if (IsNullHttp())
		{
			ReportNullHttp(TEXT("http-allowlist"));
			return;
		}
		InstallHttpStub();
		UE::Core::FURLRequestFilter::FRequestMap AllowedRequests;
		AllowedRequests.Emplace(TEXT("https"), TArray<FString>{ TEXT(".wasm-runtime-test.invalid"), TEXT("wasm-runtime-test.invalid") });
		Http.GetHttpManager().SetURLRequestFilter(UE::Core::FURLRequestFilter(MoveTemp(AllowedRequests)));
		ON_SCOPE_EXIT
		{
			// Back to the allowlist the ini sets
			FHttpModule::Get().UpdateConfigs();
		};

		struct FResult
		{
			bool bDone = false;
			bool bSucceeded = false;
			bool bHasResponse = false;
		};
		FResult SpoofedResult, AllowedResult;
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Spoofed = Http.CreateRequest();
		Spoofed->SetVerb(TEXT("GET"));
		Spoofed->SetURL(TEXT("https://example.com\\@a.wasm-runtime-test.invalid/echo"));
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Allowed = Http.CreateRequest();
		Allowed->SetVerb(TEXT("GET"));
		Allowed->SetURL(TEXT("https://wasm-runtime-test.invalid/echo"));
		const TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*> All[] = { { Spoofed, &SpoofedResult }, { Allowed, &AllowedResult } };
		for (const TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item : All)
		{
			FResult& Result = *Item.Value;
			Item.Key->OnProcessRequestComplete().BindLambda([&Result](FHttpRequestPtr, FHttpResponsePtr Response, bool bSucceeded)
			{
				Result.bDone = true;
				Result.bSucceeded = bSucceeded;
				Result.bHasResponse = Response.IsValid();
			});
		}
		ON_SCOPE_EXIT
		{
			for (const TPair<TSharedRef<IHttpRequest, ESPMode::ThreadSafe>, FResult*>& Item : All)
			{
				ReleaseHttpRequest(Item.Key);
			}
		};
		const bool bSpoofedStarted = Spoofed->ProcessRequest();
		Allowed->ProcessRequest();

		const double Start = FPlatformTime::Seconds();
		double Last = Start;
		while (FPlatformTime::Seconds() - Start < 10.0 && !(SpoofedResult.bDone && AllowedResult.bDone))
		{
			FPlatformProcess::Sleep(0.01f);
			const double Now = FPlatformTime::Seconds();
			FTSTicker::GetCoreTicker().Tick(float(Now - Last));
			Last = Now;
		}
		// Started, since the generic check reads the host as ending in .wasm-runtime-test.invalid, then refused when it starts, as
		// Other with no response: a fetch to example.com would answer or fail as a ConnectionError
		const bool bSpoofedRefused = bSpoofedStarted && SpoofedResult.bDone && !SpoofedResult.bSucceeded && !SpoofedResult.bHasResponse
			&& Spoofed->GetFailureReason() == EHttpFailureReason::Other;
		const bool bAllowedReached = AllowedResult.bDone && AllowedResult.bSucceeded;
		Report(TEXT("http-allowlist"), bSpoofedRefused && bAllowedReached, FString::Printf(
			TEXT("spoofed: started=%d done=%d ok=%d response=%d failure=%s; allowed: done=%d ok=%d"),
			bSpoofedStarted, SpoofedResult.bDone, SpoofedResult.bSucceeded, SpoofedResult.bHasResponse, LexToString(Spoofed->GetFailureReason()),
			AllowedResult.bDone, AllowedResult.bSucceeded));
#else
		ReportSkip(TEXT("http-allowlist"), TEXT("no fetch() stub off the web"));
#endif
	}

	// ImageWrapper: a PNG round trip through libPNG and zlib
	void CheckPng()
	{
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Writer = Module.CreateImageWrapper(EImageFormat::PNG);
		TArray<uint8> Pixels;
		for (int32 Index = 0; Index < 8 * 8; ++Index)
		{
			Pixels.Append({ uint8(Index * 4), uint8(255 - Index), uint8(Index * 7), 255 });
		}
		bool bPassed = Writer.IsValid() && Writer->SetRaw(Pixels.GetData(), Pixels.Num(), 8, 8, ERGBFormat::BGRA, 8);
		TArray64<uint8> Png = bPassed ? Writer->GetCompressed() : TArray64<uint8>();
		TArray64<uint8> Decoded;
		TSharedPtr<IImageWrapper> Reader = Module.CreateImageWrapper(EImageFormat::PNG);
		bPassed = bPassed && Png.Num() > 0 && Reader->SetCompressed(Png.GetData(), Png.Num()) && Reader->GetRaw(ERGBFormat::BGRA, 8, Decoded);
		bPassed = bPassed && Decoded.Num() == Pixels.Num() && FMemory::Memcmp(Decoded.GetData(), Pixels.GetData(), Pixels.Num()) == 0;
		Report(TEXT("png"), bPassed, FString::Printf(TEXT("png=%lld bytes"), Png.Num()));
	}

	// FreeType: the library initialises (SlateCore's font cache sits on it)
	void CheckFreeType()
	{
		FT_Library Library = nullptr;
		const FT_Error Error = FT_Init_FreeType(&Library);
		FT_Int Major = 0, Minor = 0, Patch = 0;
		if (Error == 0)
		{
			FT_Library_Version(Library, &Major, &Minor, &Patch);
			FT_Done_FreeType(Library);
		}
		Report(TEXT("freetype"), Error == 0, FString::Printf(TEXT("version=%d.%d.%d"), Major, Minor, Patch));
	}

	// ApplicationCore: the Wasm application (needs the page's canvas, so not in Node)
	void CheckApplication()
	{
		if (IsNode())
		{
			ReportSkip(TEXT("application"), TEXT("needs a page"));
			return;
		}
		TSharedPtr<GenericApplication> Application = MakeShareable(FPlatformApplicationMisc::CreateApplication());
		if (!Application.IsValid())
		{
			Report(TEXT("application"), false, TEXT("CreateApplication returned null"));
			return;
		}
		Application->PumpMessages(0.0f);
		Application->PollGameDeviceState(0.0f);
		Report(TEXT("application"), Application.IsValid(), FString::Printf(TEXT("gamepad=%d"), Application->IsGamepadAttached()));
	}
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
#if PLATFORM_WASM
	FWasmStartup::MountFileSystems("WasmRuntimeTest");
#endif
	FTaskTagScope Scope(ETaskTag::EGameThread);
	ON_SCOPE_EXIT
	{
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	if (int32 Ret = GEngineLoop.PreInit(ArgC, ArgV))
	{
		FPlatformMisc::LocalPrint(TEXT("RUNTIMETEST FAIL preinit"));
#if PLATFORM_WASM
		FWasmStartup::ExitProcess(Ret);
#else
		return Ret;
#endif
	}

	CheckKeyMap();
	CheckSockets();
	CheckHttp();
	CheckHttpStub();
	CheckHttpAllowlist();
	CheckPng();
	CheckFreeType();
	CheckApplication();

	FString Result = GFailures == 0 ? FString(TEXT("RUNTIMETEST PASS")) : FString::Printf(TEXT("RUNTIMETEST FAIL %s"), *GFirstFailure);
	if (GFailures == 0 && GSkipped.Num() > 0)
	{
		Result += FString::Printf(TEXT(" skipped=%s"), *FString::Join(GSkipped, TEXT(",")));
	}
	UE_LOGF(LogWasmRuntimeTest, Display, "%ls", *Result);
	FPlatformMisc::LocalPrint(*Result);
	GLog->Flush();
#if PLATFORM_WASM
	FWasmStartup::ExitProcess(GFailures == 0 ? 0 : 1);
#else
	return GFailures == 0 ? 0 : 1;
#endif
}
