// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmHttp.h"
#include "Http.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Containers/Utf8String.h"
#include "GenericPlatform/HttpRequestCommon.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"
#include "Serialization/Archive.h"

#include <stdlib.h>

#include <emscripten/em_js.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

namespace UE::WasmHttp
{
	/**
	 * What the browser's main thread reports about one fetch. The main thread writes it (JavaScript, at the offsets below, every
	 * shared field through Atomics) and the HTTP thread reads it. The slot table is allocated once and never freed (InitSlots), so a
	 * fetch the main thread still runs never writes into freed memory: a slot is reused only after the main thread has set JsDone.
	 */
	struct alignas(8) FSlot
	{
		std::atomic<int32> Phase;			// 0: running; 1: headers ready (Status, HeaderBytes); 2: body complete (BodyBytes); 3: failed; 4: the body ended with an error after BodyBytes (what arrived is still copied, then the request fails)
		int32 Status;						// the HTTP status (written before Phase becomes 1)
		int32 Error;						// phase 3: an EError (1 failed before any response, a CORS refusal too; 2 aborted; 3 the request could not be made; 4 failed after the server answered)
		std::atomic<int32> JsDone;			// 1: the main thread no longer writes into this slot
		std::atomic<int32> CopySeq;			// the main thread adds 1 when it has finished a copy the HTTP thread asked for
		int32 CopyResult;					// that copy: 0 copied, 1 the data asked for was not there (written before CopySeq)
		std::atomic<int64> HeaderBytes;		// phase 1: the size of the effective URL line and the header lines
		std::atomic<int64> BodyBytes;		// phase 2: the body size
		std::atomic<int64> BytesReceived;	// body bytes the main thread has received so far (a running total; the HTTP thread copies them over in pieces)
		// The HTTP side only
		std::atomic<int32> Owner;			// 0 free, 1 held by a request, 2 given up by its request (free once JsDone is set)
		int32 Generation;					// tells one use of the slot from the next
	};
	static_assert(offsetof(FSlot, Phase) == 0 && offsetof(FSlot, Status) == 4 && offsetof(FSlot, Error) == 8 && offsetof(FSlot, JsDone) == 12, "FSlot layout is read by WasmHttp_* in JavaScript");
	static_assert(offsetof(FSlot, CopySeq) == 16 && offsetof(FSlot, CopyResult) == 20, "FSlot layout is read by WasmHttp_* in JavaScript");
	static_assert(offsetof(FSlot, HeaderBytes) == 24 && offsetof(FSlot, BodyBytes) == 32 && offsetof(FSlot, BytesReceived) == 40, "FSlot layout is read by WasmHttp_* in JavaScript");
	static_assert(sizeof(std::atomic<int64>) == 8 && std::atomic<int64>::is_always_lock_free, "the main thread writes these with Atomics on a BigInt64Array");

	/** The most body bytes moved from the main thread in one copy: a large body arrives in pieces, so a receive stream gets it as it comes */
	static constexpr int64 MaxCopyBytes = 4 << 20;

	// The slot table, made once when the HTTP manager makes its thread (InitSlots) and never freed, since a fetch the main thread
	// still runs may write into its slot after its request is gone. Twice the most requests the HTTP thread runs at once
	// (http.MaxConcurrentRequests when the thread is made: the HTTP module starts before ini or device profile cvars are applied,
	// so that is the cvar's default, DefaultMaxConcurrentRequests in HTTP.Build.cs; this platform's module rules let it only shrink
	// at run time, as on platforms that size an HTTP memory pool at boot): the other half covers fetches given up but not yet
	// dropped by the main thread.
	// A request that still finds every slot held (many fetches given up while the main thread is busy) waits for one, within its
	// connection timeout
	static_assert(!UE_HTTP_SUPPORT_TO_INCREASE_MAX_REQUESTS_AT_RUNTIME, "the slot table is sized when the HTTP thread is made (HTTP_Wasm.Build.cs)");
	static FSlot* GSlots = nullptr;
	static int32 GNumSlots = 0;
	static std::atomic<int32> GNextSlot{ 0 };

	// The most fetch slots made (about 450 KiB), far past the requests a browser runs at once; requests past them wait for a slot
	static constexpr int32 MaxSlots = 8192;

	void InitSlots(int32 MaxConcurrentRequests)
	{
		const int32 NumSlots = 2 * FMath::Clamp(MaxConcurrentRequests, 1, MaxSlots / 2);
		if (MaxConcurrentRequests > MaxSlots / 2)
		{
			UE_LOGF(LogHttp, Warning, "http.MaxConcurrentRequests %d is more than this platform makes fetch slots for (%d): requests past them wait for one", MaxConcurrentRequests, MaxSlots / 2);
		}
		if (GSlots == nullptr)
		{
			GSlots = new FSlot[NumSlots]();
			GNumSlots = NumSlots;
		}
		else if (NumSlots > GNumSlots)
		{
			// A slot may still be written by a fetch from before, so the table is never replaced: past it, requests wait for a slot
			UE_LOGF(LogHttp, Warning, "http.MaxConcurrentRequests %d needs %d fetch slots, more than the %d made at the start: requests past them wait for one", MaxConcurrentRequests, NumSlots, GNumSlots);
		}
	}

	// libcurl's bounds, so a request fails here where it fails on the other platforms: the longest URL it takes
	// (CURL_MAX_INPUT_LENGTH), and the most response header bytes it reads (MAX_HTTP_RESP_HEADER_SIZE)
	static constexpr int32 MaxUrlBytes = 8000000;
	static constexpr int64 MaxResponseHeadBytes = 300 * 1024;

	static UE::Wasm::FWakeWord GWakeWord;

	UE::Wasm::FWakeWord& GetWakeWord()
	{
		return GWakeWord;
	}

	enum EError : int32
	{
		ErrorNone = 0,
		ErrorNetwork = 1,
		ErrorAborted = 2,
		ErrorRequest = 3,
		ErrorAfterResponse = 4,
		// Set on the HTTP thread only
		ErrorConnectionTimeout = 5,
		ErrorResponseTooLarge = 6,
		// No response head in time for a request with a body, which the server may already have received
		ErrorTimeoutWithBody = 7,
	};

	static bool IsSchemeChar(TCHAR Char, bool bFirst)
	{
		const bool bAlpha = (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('A') && Char <= TEXT('Z'));
		return bAlpha || (!bFirst && ((Char >= TEXT('0') && Char <= TEXT('9')) || Char == TEXT('+') || Char == TEXT('-') || Char == TEXT('.')));
	}

	/**
	 * The URL fetch() gets, read as libcurl reads it: a URL that does not start with "<scheme>://" has no scheme and is sent as
	 * http:// (libcurl's guess for a host without a known prefix, and WinHttp's default), so it is never resolved against the
	 * page's address. False for a URL libcurl refuses: a scheme other than http or https, or no host. data: and blob: URLs, which
	 * only the browser loads, go as they are.
	 */
	static bool MakeFetchUrl(const FString& Url, FString& OutFetchUrl)
	{
		if (Url.StartsWith(TEXT("data:"), ESearchCase::IgnoreCase) || Url.StartsWith(TEXT("blob:"), ESearchCase::IgnoreCase))
		{
			OutFetchUrl = Url;
			return true;
		}

		// A scheme is the text before a "://" that comes ahead of any '/', '?' or '#' (so "host/path?next=http://x" has none)
		int32 FirstDelimiter = Url.Len();
		for (int32 Index = 0; Index < Url.Len(); ++Index)
		{
			if (Url[Index] == TEXT('/') || Url[Index] == TEXT('?') || Url[Index] == TEXT('#'))
			{
				FirstDelimiter = Index;
				break;
			}
		}
		const int32 SchemeEnd = Url.Find(TEXT("://"), ESearchCase::CaseSensitive);
		int32 AuthorityStart = 0;
		if (SchemeEnd != INDEX_NONE && SchemeEnd < FirstDelimiter)
		{
			for (int32 Index = 0; Index < SchemeEnd; ++Index)
			{
				if (!IsSchemeChar(Url[Index], Index == 0))
				{
					return false;
				}
			}
			const FStringView Scheme = FStringView(Url).Left(SchemeEnd);
			if (!Scheme.Equals(TEXTVIEW("http"), ESearchCase::IgnoreCase) && !Scheme.Equals(TEXTVIEW("https"), ESearchCase::IgnoreCase))
			{
				return false;
			}
			OutFetchUrl = Url;
			AuthorityStart = SchemeEnd + 3;
		}
		else
		{
			OutFetchUrl = TEXT("http://") + Url;
			AuthorityStart = 7;
		}

		if (AuthorityStart >= OutFetchUrl.Len())
		{
			return false;
		}
		const TCHAR FirstAuthorityChar = OutFetchUrl[AuthorityStart];
		return FirstAuthorityChar != TEXT('/') && FirstAuthorityChar != TEXT('?') && FirstAuthorityChar != TEXT('#');
	}

	static void RetryPendingAborts();

	static int32 AcquireSlot(int32& OutGeneration)
	{
		RetryPendingAborts();
		const int32 Start = GNextSlot.fetch_add(1, std::memory_order_relaxed);
		for (int32 Offset = 0; Offset < GNumSlots; ++Offset)
		{
			const int32 Index = int32((uint32(Start) + uint32(Offset)) % uint32(GNumSlots));
			FSlot& Slot = GSlots[Index];
			int32 Expected = 0;
			bool bTaken = Slot.Owner.compare_exchange_strong(Expected, 1);
			if (!bTaken && Expected == 2 && Slot.JsDone.load() == 1)
			{
				// Given up by its request and since dropped by the main thread
				bTaken = Slot.Owner.compare_exchange_strong(Expected, 1);
			}
			if (bTaken)
			{
				Slot.Status = 0;
				Slot.Error = ErrorNone;
				Slot.CopySeq.store(0);
				Slot.CopyResult = 0;
				Slot.HeaderBytes.store(0);
				Slot.BodyBytes.store(0);
				Slot.BytesReceived.store(0);
				Slot.Generation = Slot.Generation + 1;
				Slot.JsDone.store(0);
				Slot.Phase.store(0);
				OutGeneration = Slot.Generation;
				return Index;
			}
		}
		return INDEX_NONE;
	}

	/** Runs Function on the browser's main thread later; the caller never waits. False (and logged) when it could not be queued */
	template <typename FunctionType>
	[[nodiscard]] static bool RunOnMainThread(FunctionType&& Function)
	{
		using FTask = TUniqueFunction<void()>;
		FTask* Task = new FTask(Forward<FunctionType>(Function));
		auto Run = [](void* Arg)
		{
			FTask* Task = static_cast<FTask*>(Arg);
			(*Task)();
			delete Task;
		};
		if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Run, Task))
		{
			UE_LOGF(LogHttp, Error, "Could not queue an HTTP task for the browser's main thread");
			delete Task;
			return false;
		}
		return true;
	}

	/**
	 * Aborts that could not be queued: their slots stay given up (Owner 2, JsDone 0) and cannot be reused, so they are queued
	 * again before the next slot is taken
	 */
	static FCriticalSection GPendingAbortsLock;
	static TArray<TPair<int32, int32>> GPendingAborts;
	static std::atomic<int32> GPendingAbortCount{ 0 };

	static bool QueueAbort(int32 Index, int32 Generation);

	static void RetryPendingAborts()
	{
		if (GPendingAbortCount.load(std::memory_order_relaxed) == 0)
		{
			return;
		}
		FScopeLock Lock(&GPendingAbortsLock);
		for (int32 Item = GPendingAborts.Num() - 1; Item >= 0; --Item)
		{
			if (QueueAbort(GPendingAborts[Item].Key, GPendingAborts[Item].Value))
			{
				GPendingAborts.RemoveAtSwap(Item);
			}
		}
		GPendingAbortCount.store(GPendingAborts.Num(), std::memory_order_relaxed);
	}

	static void AbortSlot(int32 Index, int32 Generation)
	{
		if (!QueueAbort(Index, Generation))
		{
			FScopeLock Lock(&GPendingAbortsLock);
			GPendingAborts.Emplace(Index, Generation);
			GPendingAbortCount.store(GPendingAborts.Num(), std::memory_order_relaxed);
		}
	}
}

// The JavaScript side (runs on the browser's main thread). Pointers are passed as doubles (wasm64-safe). Every write into a slot
// first checks that the fetch is still the slot's current one (ueHttp.live), so a fetch that was given up never writes again.
// Every change the HTTP thread reads in a slot is followed by a wake (WakePtr: UE::WasmHttp::GetWakeWord, FetchWakeBit), so the
// HTTP thread sleeps until there is something to read.
EM_JS(void, WasmHttp_Start, (double SlotPtr, int SlotIndex, int Generation, double Method, double Url, double Headers,
	double HeadersLength, double BodyPtr, double BodyLength, int bIncludeCredentials, double WakePtr), {
	var State = Module.ueHttp || (Module.ueHttp = { live: {}, cancelled: {} });
	var Ints = function() { return new Int32Array(HEAP8.buffer, SlotPtr, 6); };
	var Longs = function() { return new BigInt64Array(HEAP8.buffer, SlotPtr + 24, 3); };
	var Wake = function() { var W = new Int32Array(HEAP8.buffer, WakePtr, 1); Atomics.or(W, 0, 1); Atomics.notify(W, 0); };
	// Once the program has exited or aborted nothing reads the slots: a fetch still running is dropped
	var Alive = function() { return !((typeof ABORT !== "undefined" && ABORT) || (typeof runtimeExited !== "undefined" && runtimeExited)); };
	var Entry = { gen: Generation, ctrl: null, head: null, queue: [], queued: 0, complete: false, resume: null, answered: false };
	var Fail = function(Kind) {
		if (State.live[SlotIndex] !== Entry) { return; }
		delete State.live[SlotIndex];
		var I = Ints(); I[2] = Kind; Atomics.store(I, 0, 3); Atomics.store(I, 3, 1);
		Wake();
	};
	var Drop = function() {
		if (State.live[SlotIndex] === Entry) { delete State.live[SlotIndex]; }
		if (Entry.ctrl) { try { Entry.ctrl.abort(); } catch (Error) {} }
	};
	State.live[SlotIndex] = Entry;
	if (State.cancelled[SlotIndex] === Generation) { delete State.cancelled[SlotIndex]; Fail(2); return; }
	// Nothing thrown here may escape the proxied task (a body too large to copy, for one): it fails the request instead
	try {
	var UrlText = UTF8ToString(Url);
	// The browser follows redirects without showing the hops, so the domain allowlist check made again before the fetch
	// (ReadFetchUrl) covers only the URL fetch() is given, not a host a redirect leads to
	var Init = { method: UTF8ToString(Method), headers: [], mode: "cors", cache: "no-store", redirect: "follow",
		credentials: bIncludeCredentials ? "include" : "omit" };
	// Headers the browser owns are left out: fetch() would drop them, and some would turn a simple request into a preflight
	var Forbidden = /^(user-agent|content-length|host|connection|keep-alive|accept-encoding|accept-charset|cookie|cookie2|date|dnt|expect|origin|referer|te|trailer|transfer-encoding|upgrade|via|proxy-.*|sec-.*)$/i;
	// Name and value pairs, each ending in a NUL byte, as UTF-8 bytes. Each byte becomes one character (a ByteString), so fetch()
	// sends the bytes libcurl sends, and a value holding a line break stays one value (the Request constructor refuses it)
	var HeaderBytes = HEAPU8.subarray(Headers, Headers + HeadersLength);
	var Fields = [];
	var Field = "";
	for (var Index = 0; Index < HeaderBytes.length; ++Index) {
		if (HeaderBytes[Index] === 0) { Fields.push(Field); Field = ""; } else { Field += String.fromCharCode(HeaderBytes[Index]); }
	}
	for (var Pair = 0; Pair + 1 < Fields.length; Pair += 2) {
		if (!Forbidden.test(Fields[Pair])) { Init.headers.push([Fields[Pair], Fields[Pair + 1]]); }
	}
	if (BodyLength > 0) { Init.body = HEAPU8.slice(BodyPtr, BodyPtr + BodyLength); }
	if (typeof AbortController !== "undefined") { Entry.ctrl = new AbortController(); Init.signal = Entry.ctrl.signal; }
	// A request the browser cannot make (a bad URL, a scheme fetch() does not load, a forbidden method, an invalid header, a GET
	// with a body) fails here as kind 3, apart from network failures. The URL is parsed with no base: one that is not absolute
	// fails instead of resolving against the page's address
	var Req;
	try {
		var Parsed = new URL(UrlText);
		if (["http:", "https:", "data:", "blob:"].indexOf(Parsed.protocol) < 0) { Fail(3); return; }
		Req = new Request(Parsed.href, Init);
	} catch (Error) { Fail(3); return; }
	var Pending;
	try { Pending = fetch(Req); } catch (Error) { Fail(3); return; }
	Pending.then(function(Response) {
		if (State.live[SlotIndex] !== Entry) { return; }
		if (!Alive()) { Drop(); return; }
		// From here on the server has answered: a later failure is kind 4, not a network failure before the response
		Entry.answered = true;
		// The effective URL only after a redirect: a data: URL can be far longer than the headers the HTTP thread reads, and it is
		// the URL the HTTP thread gave. Response.url never carries a fragment, so the request's URL is compared without its own
		var Requested = Parsed.href.split("#")[0];
		var Head = ((Response.url && Response.url !== Requested) ? Response.url : "") + "\n";
		Response.headers.forEach(function(Value, Name) { Head += Name + ": " + Value + "\n"; });
		// Header values are ByteStrings (one byte per character): copied byte for byte, the HTTP thread decodes them as UTF-8
		Entry.head = new Uint8Array(Head.length);
		for (var Char = 0; Char < Head.length; ++Char) { Entry.head[Char] = Head.charCodeAt(Char) & 255; }
		var I = Ints();
		I[1] = Response.status;
		Atomics.store(Longs(), 0, BigInt(Entry.head.length));
		Atomics.store(I, 0, 1);
		Wake();
		// The body waits here in pieces until the HTTP thread asks for them (WasmHttp_Copy). Reading pauses while 8 MiB wait
		// (two of the HTTP thread's copies), so a body the HTTP thread or its receive stream takes slowly is never held whole
		var HighWater = 8 << 20;
		var Total = 0;
		var Push = function(Chunk) {
			Entry.queue.push(Chunk);
			Entry.queued += Chunk.length;
			Total += Chunk.length;
			Entry.total = Total;
			Atomics.store(Longs(), 2, BigInt(Total));
			Wake();
		};
		var Finish = function() {
			Entry.complete = true;
			Atomics.store(Longs(), 1, BigInt(Total));
			Atomics.store(Ints(), 0, 2);
			Wake();
		};
		if (!Response.body || !Response.body.getReader) {
			return Response.arrayBuffer().then(function(Buffer) {
				if (State.live[SlotIndex] !== Entry) { return; }
				if (!Alive()) { Drop(); return; }
				Push(new Uint8Array(Buffer));
				Finish();
			});
		}
		// One loop per body: no promise is resolved with another, so nothing grows with the number of pieces
		var Reader = Response.body.getReader();
		var Pump = async function() {
			while (true) {
				if (State.live[SlotIndex] !== Entry) { Reader.cancel().catch(function() {}); return; }
				if (!Alive()) { Drop(); Reader.cancel().catch(function() {}); return; }
				if (Entry.queued >= HighWater) {
					// WasmHttp_Copy (or WasmHttp_Abort) calls resume once the queue has drained below half
					await new Promise(function(Resume) { Entry.resume = Resume; });
					continue;
				}
				var Part = await Reader.read();
				if (State.live[SlotIndex] !== Entry) { Reader.cancel().catch(function() {}); return; }
				if (Part.done) { Finish(); return; }
				Push(Part.value);
			}
		};
		return Pump();
	}).catch(function(Error) {
		// After the server answered, what already arrived (the head and the queued body) is still copied over: phase 4 ends the
		// body there, and the HTTP thread fails the request once it has it
		if (Entry.answered && !(Error && Error.name === "AbortError") && State.live[SlotIndex] === Entry) {
			Entry.complete = true;
			Atomics.store(Longs(), 1, BigInt(Entry.total || 0));
			Atomics.store(Ints(), 0, 4);
			Wake();
			return;
		}
		// Kinds by stage: 2 aborted; 1 failed before any response (network, CORS)
		Fail(Error && Error.name === "AbortError" ? 2 : 1);
	});
	} catch (Error) { Fail(3); }
});

// Copies the response head (bHead) or the next Size body bytes into Dest, then adds 1 to CopySeq. The fetch is done with its
// slot once the body is complete and everything has been copied.
EM_JS(void, WasmHttp_Copy, (double SlotPtr, int SlotIndex, int Generation, double Dest, double Size, int bHead, double WakePtr), {
	var State = Module.ueHttp;
	var Entry = State && State.live[SlotIndex];
	if (!Entry || Entry.gen !== Generation) { return; } // given up meanwhile: the abort already marked the slot (phase 3)
	var I = new Int32Array(HEAP8.buffer, SlotPtr, 6);
	var Copied = true;
	if (bHead) {
		if (Entry.head && Entry.head.length === Size) { HEAPU8.set(Entry.head, Dest); Entry.head = null; } else { Copied = false; }
	} else if (Entry.queued >= Size) {
		var Offset = 0;
		while (Offset < Size) {
			var Chunk = Entry.queue[0];
			var Take = Math.min(Chunk.length, Size - Offset);
			HEAPU8.set(Take === Chunk.length ? Chunk : Chunk.subarray(0, Take), Dest + Offset);
			if (Take === Chunk.length) { Entry.queue.shift(); } else { Entry.queue[0] = Chunk.subarray(Take); }
			Offset += Take;
		}
		Entry.queued -= Size;
		if (Entry.resume && Entry.queued < (4 << 20)) { var Resume = Entry.resume; Entry.resume = null; Resume(); }
	} else {
		Copied = false;
	}
	I[5] = Copied ? 0 : 1;
	Atomics.add(I, 4, 1);
	if (Copied && Entry.complete && Entry.queued === 0 && !Entry.head) {
		delete State.live[SlotIndex];
		Atomics.store(I, 3, 1);
	}
	var W = new Int32Array(HEAP8.buffer, WakePtr, 1); Atomics.or(W, 0, 1); Atomics.notify(W, 0);
});

EM_JS(void, WasmHttp_Abort, (double SlotPtr, int SlotIndex, int Generation, double WakePtr), {
	var State = Module.ueHttp || (Module.ueHttp = { live: {}, cancelled: {} });
	var Entry = State.live[SlotIndex];
	var I = new Int32Array(HEAP8.buffer, SlotPtr, 4);
	if (Entry && Entry.gen === Generation) {
		delete State.live[SlotIndex];
		if (Entry.ctrl) { try { Entry.ctrl.abort(); } catch (Error) {} }
		if (Entry.resume) { var Resume = Entry.resume; Entry.resume = null; Resume(); }
		I[2] = 2; Atomics.store(I, 0, 3); Atomics.store(I, 3, 1);
		// The slot can be taken again
		var W = new Int32Array(HEAP8.buffer, WakePtr, 1); Atomics.or(W, 0, 1); Atomics.notify(W, 0);
	} else if (Atomics.load(I, 3) === 0) {
		State.cancelled[SlotIndex] = Generation; // the start has not run yet: it fails at once
	}
});

// The URL as the browser reads it, on the calling thread (the URL standard: in http and https a backslash ends the host as '/'
// does, tabs and line breaks are dropped, the host is mapped to lower case and IDNA), or 0 when it cannot be parsed or carries
// credentials, which fetch() refuses. The caller frees the result. The address is a double, as in WasmStartup_GetManifestAddress
EM_JS(double, WasmHttp_BrowserUrl, (double Url), {
	try {
		var Parsed = new URL(UTF8ToString(Url));
		if (Parsed.username || Parsed.password) { return 0; }
		return stringToNewUTF8(Parsed.href);
	} catch (Error) { return 0; }
});

namespace UE::WasmHttp
{
	static bool GetBrowserUrl(const FUtf8String& Url, FString& OutBrowserUrl)
	{
		char* Text = reinterpret_cast<char*>(static_cast<UPTRINT>(WasmHttp_BrowserUrl(double(UPTRINT(*Url)))));
		if (Text == nullptr)
		{
			return false;
		}
		OutBrowserUrl = UTF8_TO_TCHAR(Text);
		free(Text);
		return true;
	}

	EFetchUrl ReadFetchUrl(const FString& Url, const FHttpManager& HttpManager, FString& OutFetchUrl)
	{
		FString SchemeUrl;
		if (!MakeFetchUrl(Url, SchemeUrl))
		{
			return EFetchUrl::Unsupported;
		}
		const FUtf8String SchemeUrlUtf8(SchemeUrl);
		if (SchemeUrlUtf8.Len() > MaxUrlBytes)
		{
			return EFetchUrl::TooLong;
		}
		if (!GetBrowserUrl(SchemeUrlUtf8, OutFetchUrl))
		{
			return EFetchUrl::Unreadable;
		}
		const bool bHasHost = OutFetchUrl.StartsWith(TEXT("http://")) || OutFetchUrl.StartsWith(TEXT("https://"));
		return (bHasHost && !HttpManager.IsDomainAllowed(OutFetchUrl)) ? EFetchUrl::NotAllowed : EFetchUrl::Ok;
	}
}

bool UE::WasmHttp::QueueAbort(int32 Index, int32 Generation)
{
	return RunOnMainThread([Index, Generation]()
	{
		WasmHttp_Abort(double(UPTRINT(&GSlots[Index])), Index, Generation, GWakeWord.GetAddressForJs());
	});
}

/****************************************************************************
 * FWasmHttpRequest
 ***************************************************************************/

struct FWasmHttpRequest::FFetchStart
{
	FUtf8String Method;
	FUtf8String Url;
	TArray<uint8> Headers;
	TArray<uint8> Body;
	bool bIncludeCredentials = false;
};

FWasmHttpRequest::FWasmHttpRequest()
	: Verb(TEXT("GET"))
{
	// fetch() has no timeout of its own: the common activity timer (FHttpRequestCommon) fails a request whose fetch makes no
	// progress for HttpActivityTimeout seconds, and the total timer bounds the whole request
	bUsePlatformActivityTimeout = false;

	const TMap<FString, FString>& DefaultHeaders = FHttpModule::Get().GetDefaultHeaders();
	for (const TPair<FString, FString>& Header : DefaultHeaders)
	{
		SetHeader(Header.Key, Header.Value);
	}
}

FWasmHttpRequest::~FWasmHttpRequest()
{
	ReleaseSlot();
}

TArray<FString> FWasmHttpRequest::GetAllHeaders() const
{
	TArray<FString> Result;
	Result.Reserve(RequestHeaders.Num());
	for (const TPair<FString, FString>& Header : RequestHeaders)
	{
		Result.Emplace(FString::Printf(TEXT("%s: %s"), *Header.Key, *Header.Value));
	}
	return Result;
}

FString FWasmHttpRequest::GetContentType() const
{
	return GetHeader(TEXT("Content-Type"));
}

uint64 FWasmHttpRequest::GetContentLength() const
{
	return RequestPayload.IsValid() ? RequestPayload->GetContentLength() : 0;
}

const TArray<uint8>& FWasmHttpRequest::GetContent() const
{
	static const TArray<uint8> EmptyContent;
	return RequestPayload.IsValid() ? RequestPayload->GetContent() : EmptyContent;
}

FString FWasmHttpRequest::GetVerb() const
{
	return Verb;
}

void FWasmHttpRequest::SetVerb(const FString& InVerb)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetVerb() - attempted to set verb on a request that is inflight");
		return;
	}
	Verb = InVerb.ToUpper();
}

void FWasmHttpRequest::SetOption(const FName Option, const FString& OptionValue)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetOption() - attempted to set option on a request that is inflight");
		return;
	}
	FHttpRequestCommon::SetOption(Option, OptionValue);
}

void FWasmHttpRequest::SetContent(const TArray<uint8>& ContentPayload)
{
	SetContent(CopyTemp(ContentPayload));
}

void FWasmHttpRequest::SetContent(TArray<uint8>&& ContentPayload)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetContent() - attempted to set content on a request that is inflight");
		return;
	}
	RequestPayload = MakeUnique<FRequestPayloadInMemory>(MoveTemp(ContentPayload));
	StreamSource.Reset();
	StreamedFilename.Reset();
}

void FWasmHttpRequest::SetContentAsString(const FString& ContentString)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetContentAsString() - attempted to set content on a request that is inflight");
		return;
	}
	const int32 Utf8Length = FPlatformString::ConvertedLength<UTF8CHAR>(*ContentString, ContentString.Len());
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(Utf8Length);
	FPlatformString::Convert((UTF8CHAR*)Buffer.GetData(), Buffer.Num(), *ContentString, ContentString.Len());
	RequestPayload = MakeUnique<FRequestPayloadInMemory>(MoveTemp(Buffer));
	StreamSource.Reset();
	StreamedFilename.Reset();
}

bool FWasmHttpRequest::SetContentAsStreamedFile(const FString& Filename)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetContentAsStreamedFile() - attempted to set content on a request that is inflight");
		return false;
	}
	// As on other platforms the file is opened when the request starts and closed when it ends (SetupRequest, CleanupRequest), so a
	// file that cannot be opened fails the request rather than sending an earlier body
	if (!SetContentAsStreamedFileDefaultImpl(Filename))
	{
		return false;
	}
	StreamSource.Reset();
	StreamedFilename = Filename;
	return true;
}

bool FWasmHttpRequest::SetContentFromStream(TSharedRef<FArchive, ESPMode::ThreadSafe> Stream)
{
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "FWasmHttpRequest::SetContentFromStream() - attempted to set content on a request that is inflight");
		return false;
	}
	RequestPayload = MakeUnique<FRequestPayloadInFileStream>(Stream);
	StreamSource = Stream;
	StreamedFilename.Reset();
	return true;
}

void FWasmHttpRequest::AppendToHeader(const FString& HeaderName, const FString& AdditionalHeaderValue)
{
	if (HeaderName.IsEmpty() || AdditionalHeaderValue.IsEmpty())
	{
		return;
	}
	const FString PreviousValue = GetHeader(HeaderName);
	SetHeader(HeaderName, PreviousValue.IsEmpty() ? AdditionalHeaderValue : PreviousValue + TEXT(", ") + AdditionalHeaderValue);
}

bool FWasmHttpRequest::ProcessRequest()
{
	// Refused before PreProcess, whose first step (ClearInCaseOfRetry) would reset the attempt in flight and whose refusal
	// would complete it
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		UE_LOGF(LogHttp, Warning, "ProcessRequest failed. Still processing last request.");
		return false;
	}
	if (!PreProcess())
	{
		return false;
	}

	SetStatus(EHttpRequestStatus::Processing);
	SetFailureReason(EHttpFailureReason::None);
	StartProcessTime = FPlatformTime::Seconds();
	InitResponse();

	FHttpModule::Get().GetHttpManager().AddThreadedRequest(SharedThis(this));
	UE_LOGF(LogHttp, Verbose, "%p: request has been added to threaded queue for processing", this);
	return true;
}

bool FWasmHttpRequest::SetupRequest()
{
	if (!StreamedFilename.IsEmpty())
	{
		// An archive this request keeps, so a read that fails part way is seen (StartThreadedRequest checks its error); the
		// payload closes it when the request ends
		TSharedPtr<FArchive, ESPMode::ThreadSafe> File(IFileManager::Get().CreateFileReader(*StreamedFilename));
		if (!File.IsValid())
		{
			UE_LOGF(LogHttp, Warning, "%p: could not open %ls for the request body: the request fails", this, *StreamedFilename);
			return false;
		}
		RequestPayload = MakeUnique<FRequestPayloadInFileStream>(File.ToSharedRef(), true);
		StreamSource = MoveTemp(File);
	}
	if (!OpenRequestPayloadDefaultImpl())
	{
		return false;
	}
	ResetAttempt();
	return true;
}

void FWasmHttpRequest::ResetAttempt()
{
	bEndedByAbort = false;
	bFetchSucceeded = false;
	FetchError = UE::WasmHttp::ErrorNone;
	bAnswered = false;
	AnsweredStatus = 0;
	BytesSent = 0;
	bStartActivityTimerAfterPoll = false;
	LastPhase = -1;
	CopyInFlight = ECopy::None;
	CopySeqSeen = 0;
	CopyBuffer.Reset();
	bHeadReceived = false;
	BodyConsumed = 0;
	BytesReceived = 0;
	LastReportedBytesReceived = 0;
	LastReportedBytesSent = 0;
	ElapsedTime = 0.0f;
	// Last: a queued AbortRequest that runs before this sees the old stage (one that runs after finds its cancel cleared)
	Stage = EStage::Idle;
}

void FWasmHttpRequest::ClearInCaseOfRetry()
{
	FHttpRequestCommon::ClearInCaseOfRetry();
	// An attempt in flight is never reset here (ProcessRequest refuses an overlapping call before PreProcess runs this)
	if (CompletionStatus == EHttpRequestStatus::Processing)
	{
		return;
	}
	ReleaseSlot();
	// Idle again with no state from the last attempt: a cancel while the retry system waits completes the request through
	// AbortRequest, and a request PreProcess refuses reports its own failure
	ResetAttempt();
}

bool FWasmHttpRequest::RefuseStart(EHttpFailureReason Reason)
{
	// The HTTP manager completes a request it could not start; Done keeps a later AbortRequest from completing it again
	SetFailureReason(Reason);
	Stage = EStage::Done;
	return false;
}

bool FWasmHttpRequest::StartThreadedRequest()
{
	if (bCanceled)
	{
		UE_LOGF(LogHttp, Verbose, "StartThreadedRequest ignored because request has been canceled. %ls url=%ls", *GetVerb(), *GetURL());
		return RefuseStart(EHttpFailureReason::Cancelled);
	}

	// The allowlist was checked (PreCheck) against the URL as it was given, which the browser can read as another host:
	// "https://a.example\@b.allowed.com/" goes to a.example. It is checked again against the URL fetch() gets. Here, on the HTTP
	// thread, so ProcessRequest does not pay for it (the filter is read as PreCheck reads it, from the thread that runs the check)
	FetchUrl.Reset();
	switch (UE::WasmHttp::ReadFetchUrl(GetURL(), FHttpModule::Get().GetHttpManager(), FetchUrl))
	{
	case UE::WasmHttp::EFetchUrl::Ok:
		break;
	case UE::WasmHttp::EFetchUrl::Unsupported:
		UE_LOGF(LogHttp, Warning, "%p: the URL has a scheme other than http or https, or no host: the request fails. url=%ls", this, *GetURL());
		return RefuseStart(EHttpFailureReason::Other);
	case UE::WasmHttp::EFetchUrl::TooLong:
		UE_LOGF(LogHttp, Warning, "%p: the URL is longer than libcurl takes (%d bytes): the request fails", this, UE::WasmHttp::MaxUrlBytes);
		return RefuseStart(EHttpFailureReason::Other);
	case UE::WasmHttp::EFetchUrl::Unreadable:
		UE_LOGF(LogHttp, Warning, "%p: the browser cannot read the URL (or it holds credentials, which fetch() refuses): the request fails. url=%ls", this, *GetURL());
		return RefuseStart(EHttpFailureReason::Other);
	case UE::WasmHttp::EFetchUrl::NotAllowed:
	default:
		UE_LOGF(LogHttp, Warning, "%p: URL '%ls' is not using an allowed domain (as the browser reads it: '%ls'): the request fails", this, *GetURL(), *FetchUrl);
		return RefuseStart(EHttpFailureReason::Other);
	}

	// The request body: fetch() takes it whole (a streamed file or archive is read here, on the HTTP thread)
	TArray<uint8> Body;
	if (RequestPayload.IsValid() && RequestPayload->GetContentLength() > 0)
	{
		if (RequestPayload->GetContentLength() > uint64(MAX_int32))
		{
			UE_LOGF(LogHttp, Warning, "%p: a request body of %llu bytes is larger than fetch() takes here (2 GiB)", this, RequestPayload->GetContentLength());
			return RefuseStart(EHttpFailureReason::Other);
		}
		// Zeroed: a source that fails mid-read without saying so leaves zeros, never stale heap bytes
		Body.SetNumZeroed(int32(RequestPayload->GetContentLength()));
		size_t Filled = 0;
		while (Filled < size_t(Body.Num()))
		{
			const size_t Read = RequestPayload->FillOutputBuffer(TArrayView<uint8>(Body.GetData() + Filled, Body.Num() - int32(Filled)), Filled);
			if (Read == 0)
			{
				break;
			}
			Filled += Read;
		}
		// The payload reports the full size even when its archive failed part way: the archive's error says so
		if (Filled != size_t(Body.Num()) || (StreamSource.IsValid() && StreamSource->IsError()))
		{
			UE_LOGF(LogHttp, Warning, "%p: could only read %llu of the %lld bytes of the request body", this, uint64(Filled), int64(Body.Num()));
			return RefuseStart(EHttpFailureReason::Other);
		}
	}

	// Each header as its UTF-8 name and value, each ending in a NUL byte (the bytes libcurl sends; WasmHttp_Start reads them back
	// byte for byte, so a value is never split or re-encoded)
	TArray<uint8> HeaderBytes;
	auto AddHeader = [&HeaderBytes](const FString& Name, const FString& Value)
	{
		for (const FString* Field : { &Name, &Value })
		{
			const FTCHARToUTF8 Utf8(**Field, Field->Len());
			HeaderBytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			HeaderBytes.Add(0);
		}
	};
	for (const TPair<FString, FString>& Header : RequestHeaders)
	{
		// A NUL inside a name or value would end its field early and shift the pairs: such a header is invalid in HTTP anyway
		auto HasNul = [](FStringView Text)
		{
			for (const TCHAR Char : Text)
			{
				if (Char == TEXT('\0'))
				{
					return true;
				}
			}
			return false;
		};
		if (HasNul(Header.Key) || HasNul(Header.Value))
		{
			UE_LOGF(LogHttp, Warning, "%p: a request header holds a NUL character: the request fails. url=%ls", this, *GetURL());
			return RefuseStart(EHttpFailureReason::Other);
		}
		// An empty value is not sent (libcurl drops a header set to nothing)
		if (!Header.Value.IsEmpty())
		{
			AddHeader(Header.Key, Header.Value);
		}
	}
	// A POST or DELETE body without a Content-Type goes out as libcurl sends it (CURLOPT_POST; fetch() would send none for raw
	// bytes); other verbs send none, as libcurl's uploads do
	if (Body.Num() > 0 && (Verb == TEXT("POST") || Verb == TEXT("DELETE")) && !RequestHeaders.Contains(TEXT("Content-Type")))
	{
		AddHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	}

	Stage = EStage::Fetching;
	const uint32 Attempt = ++AttemptSerial;
	BytesSent = uint64(Body.Num());

	TSharedRef<FFetchStart> Start = MakeShared<FFetchStart>();
	Start->Method = FUtf8String(Verb);
	Start->Url = FUtf8String(FetchUrl);
	Start->Headers = MoveTemp(HeaderBytes);
	Start->Body = MoveTemp(Body);
	// Cookies only with EnableCookies (credentials include, also cross-origin); otherwise none, not even same-origin ones, as libcurl
	// sends none without it
	Start->bIncludeCredentials = GetOption(HttpRequestOptions::EnableCookies).ToBool();
	PendingStart = Start;
	if (!TryStartFetch())
	{
		// Returning false fails the request: the HTTP manager completes it, and the completion delegate runs on the thread the
		// request's policy names
		FetchError = UE::WasmHttp::ErrorRequest;
		return RefuseStart(EHttpFailureReason::Other);
	}

	// fetch() shows nothing before the response head (no connect, no upload progress): until it arrives the connection timer
	// applies (also to a wait for a slot), and the activity timer starts with it (PollFetch)
	StartConnectionTimeoutTimer(Attempt);
	return FHttpRequestCommon::StartThreadedRequest();
}

bool FWasmHttpRequest::TryStartFetch()
{
	int32 Generation = 0;
	const int32 Index = UE::WasmHttp::AcquireSlot(Generation);
	if (Index == INDEX_NONE)
	{
		// Every slot is held by a fetch that runs or that the main thread has not dropped yet: PollFetch tries again (a dropped
		// fetch wakes the HTTP thread)
		UE_LOGF(LogHttp, Verbose, "%p: no free fetch slot (%d fetches are running or being dropped): the request waits for one", this, UE::WasmHttp::GNumSlots);
		return true;
	}
	TSharedRef<FFetchStart> Start = PendingStart.ToSharedRef();
	PendingStart.Reset();
	{
		FScopeLock Lock(&SlotLock);
		SlotIndex = Index;
		SlotGeneration = Generation;
	}
	const bool bQueued = UE::WasmHttp::RunOnMainThread([Start, Index, Generation]()
	{
		WasmHttp_Start(double(UPTRINT(&UE::WasmHttp::GSlots[Index])), Index, Generation, double(UPTRINT(*Start->Method)), double(UPTRINT(*Start->Url)),
			double(UPTRINT(Start->Headers.GetData())), double(Start->Headers.Num()), double(UPTRINT(Start->Body.GetData())), double(Start->Body.Num()),
			Start->bIncludeCredentials ? 1 : 0, UE::WasmHttp::GetWakeWord().GetAddressForJs());
	});
	if (!bQueued)
	{
		// The main thread never saw this fetch, so the slot is free at once
		UE_LOGF(LogHttp, Error, "%p: could not start fetch() on the browser's main thread: the request fails. %ls url=%ls", this, *GetVerb(), *GetURL());
		FScopeLock Lock(&SlotLock);
		UE::WasmHttp::FSlot& Slot = UE::WasmHttp::GSlots[Index];
		Slot.JsDone.store(1);
		Slot.Owner.store(0);
		SlotIndex = INDEX_NONE;
		return false;
	}
	return true;
}

void FWasmHttpRequest::StartConnectionTimeoutTimer(uint32 Attempt)
{
	// -NoTimeouts turns it off outside Shipping, as it turns off the common timers
#if !UE_BUILD_SHIPPING
	static const bool bNoTimeouts = FParse::Param(FCommandLine::Get(), TEXT("NoTimeouts"));
#else
	const bool bNoTimeouts = false;
#endif
	const float ConnectionTimeout = FHttpModule::Get().GetHttpConnectionTimeout();
	const float ActivityTimeout = GetActivityTimeoutOrDefault();
	// The connection timeout cannot tell a slow connect from a slow server or a long upload here, so it never cuts a request
	// shorter than its activity timeout would (a long poll with a raised activity timeout, for one)
	static std::atomic<bool> bLoggedShortConnectionTimeout = false;
	if (ConnectionTimeout > 0.0f && ConnectionTimeout < ActivityTimeout && !bLoggedShortConnectionTimeout.exchange(true))
	{
		UE_LOGF(LogHttp, Warning, "HttpConnectionTimeout (%.2f s) is less than an activity timeout (%.2f s): on this platform a request waits for its response head up to its activity timeout instead (logged once)",
			ConnectionTimeout, ActivityTimeout);
	}
	const float Timeout = FMath::Max(ConnectionTimeout, ActivityTimeout);
	if (bNoTimeouts || Timeout <= 0.0f)
	{
		return;
	}
	TWeakPtr<IHttpRequest, ESPMode::ThreadSafe> WeakThis(AsShared());
	ConnectionTimeoutHandle = FHttpModule::Get().GetHttpManager().AddHttpThreadTask([WeakThis, Attempt, Timeout]()
	{
		if (TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = WeakThis.Pin())
		{
			StaticCastSharedPtr<FWasmHttpRequest>(Request)->OnConnectionTimeout(Attempt, Timeout);
		}
	}, Timeout);
}

void FWasmHttpRequest::StopConnectionTimeoutTimer()
{
	if (ConnectionTimeoutHandle.IsValid())
	{
		FHttpModule::Get().GetHttpManager().RemoveHttpThreadTask(MoveTemp(ConnectionTimeoutHandle));
		ConnectionTimeoutHandle.Reset();
	}
}

void FWasmHttpRequest::OnConnectionTimeout(uint32 Attempt, float TimeoutSeconds)
{
	ConnectionTimeoutHandle.Reset();
	if (Attempt != AttemptSerial.load() || Stage != EStage::Fetching)
	{
		return;
	}
	// A request still waiting for a slot never reached the server: it is not started now only to be aborted at once
	{
		FScopeLock Lock(&SlotLock);
		if (PendingStart.IsValid())
		{
			PendingStart.Reset();
			UE_LOGF(LogHttp, Log, "Request [%ls] waited %.2f seconds for a fetch slot and was never sent", *GetURL(), TimeoutSeconds);
			FailFetch(UE::WasmHttp::ErrorConnectionTimeout);
		}
	}
	if (Stage != EStage::Fetching)
	{
		UE::WasmHttp::GetWakeWord().Wake(UE::WasmHttp::FetchWakeBit);
		return;
	}
	// What the main thread already reported counts: a head that arrived in time is not a timeout
	PollFetch();
	if (Stage != EStage::Fetching || bAnswered)
	{
		return;
	}
	const bool bHasBody = BytesSent.load() > 0;
	UE_LOGF(LogHttp, Log, "Request [%ls] got no response head in %.2f seconds (the longer of HttpConnectionTimeout and its activity timeout)%s",
		*GetURL(), TimeoutSeconds, bHasBody ? ": it had a body, so it fails as TimedOut" : "");
	{
		FScopeLock Lock(&SlotLock);
		FailFetch(bHasBody ? UE::WasmHttp::ErrorTimeoutWithBody : UE::WasmHttp::ErrorConnectionTimeout);
	}
	ReleaseSlot();
	// The HTTP thread completes the request once it looks at its requests again
	UE::WasmHttp::GetWakeWord().Wake(UE::WasmHttp::FetchWakeBit);
}

void FWasmHttpRequest::PollFetch()
{
	if (Stage == EStage::Fetching && PendingStart.IsValid() && !TryStartFetch())
	{
		FScopeLock Lock(&SlotLock);
		FailFetch(UE::WasmHttp::ErrorRequest);
	}
	// Progress resets the activity timer, outside SlotLock (the timer's task holds the timer lock and then takes SlotLock in
	// AbortRequest)
	bool bActivity = false;
	PollFetchLocked(bActivity);
	if (bStartActivityTimerAfterPoll)
	{
		// The server has answered: the connection timeout ends, and progress can be seen from now on
		bStartActivityTimerAfterPoll = false;
		StopConnectionTimeoutTimer();
		ConnectTime = FPlatformTime::Seconds() - StartProcessTime;
		if (Stage != EStage::Done)
		{
			StartActivityTimeoutTimer();
		}
	}
	else if (bActivity)
	{
		ResetActivityTimeoutTimer(TEXTVIEW("fetch progress"));
	}
	if (Stage == EStage::Done)
	{
		StopConnectionTimeoutTimer();
		StopActivityTimeoutTimer();
		// The HTTP thread reads the slot no more: hand it back now rather than when the request is completed
		ReleaseSlot();
	}
}

void FWasmHttpRequest::PollFetchLocked(bool& bOutActivity)
{
	FScopeLock Lock(&SlotLock);
	if (SlotIndex == INDEX_NONE || Stage == EStage::Done)
	{
		return;
	}
	UE::WasmHttp::FSlot& Slot = UE::WasmHttp::GSlots[SlotIndex];
	const int32 Phase = Slot.Phase.load();
	const int64 Received = Slot.BytesReceived.load();
	const int32 CopySeq = Slot.CopySeq.load();
	bOutActivity = (uint64(Received) != BytesReceived.load()) || (Phase != LastPhase) || (CopySeq != CopySeqSeen);
	LastPhase = Phase;
	BytesReceived = uint64(Received);
	if (!bAnswered && (Phase == 1 || Phase == 2 || Phase == 4))
	{
		// The server has answered (the main thread has its status), even before the head is copied over
		bAnswered = true;
		AnsweredStatus = Slot.Status;
		// The connection timeout ends here, and the activity timer takes over at once (not only once the head is copied).
		// SlotLock is held: PollFetch starts the timer after it is released (the timer's task takes SlotLock in AbortRequest)
		bStartActivityTimerAfterPoll = true;
	}

	if (Phase == 3)
	{
		// Failed or aborted on the main thread; a copy it had not run yet is dropped there (its task keeps its buffer)
		FailFetch(Slot.Error);
		return;
	}

	// A copy the main thread has finished
	if (CopyInFlight != ECopy::None && CopySeq != CopySeqSeen)
	{
		CopySeqSeen = CopySeq;
		const ECopy Finished = CopyInFlight;
		CopyInFlight = ECopy::None;
		TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> Buffer = MoveTemp(CopyBuffer);
		if (Slot.CopyResult != 0 || !Buffer.IsValid())
		{
			UE_LOGF(LogHttp, Warning, "%p: the browser's main thread did not have the data asked for: the request fails. url=%ls", this, *GetURL());
			FailFetch(UE::WasmHttp::ErrorRequest);
			return;
		}
		if (Finished == ECopy::Head)
		{
			ReadResponseHead(*Buffer, Slot.Status);
			if (Stage == EStage::Done)
			{
				return;
			}
		}
		else if (!DeliverBody(Buffer->GetData(), Buffer->Num()))
		{
			// A cancel detaches the receive stream at once, before its AbortRequest runs: then the piece is dropped because of
			// the cancel, not refused by the stream
			FailFetch(bCanceled ? UE::WasmHttp::ErrorAborted : UE::WasmHttp::ErrorRequest);
			return;
		}
	}
	if (CopyInFlight != ECopy::None)
	{
		return;
	}

	if (!bHeadReceived)
	{
		if (Phase >= 1)
		{
			// The head also holds the effective URL after a redirect, which libcurl does not count: the headers alone are checked once
			// copied over (ReadResponseHead)
			const int64 HeadBytes = Slot.HeaderBytes.load();
			if (HeadBytes > UE::WasmHttp::MaxResponseHeadBytes + UE::WasmHttp::MaxUrlBytes + 1)
			{
				UE_LOGF(LogHttp, Warning, "%p: a response head of %lld bytes is more than libcurl reads: the request fails. url=%ls", this, HeadBytes, *GetURL());
				FailFetch(UE::WasmHttp::ErrorResponseTooLarge);
				return;
			}
			StartCopy(ECopy::Head, HeadBytes);
		}
		return;
	}

	const int64 Available = Received - BodyConsumed;
	if (Available > 0)
	{
		const int64 Size = FMath::Min(Available, UE::WasmHttp::MaxCopyBytes);
		if (!bInitializedWithValidStream && BodyConsumed + Size > int64(MAX_int32))
		{
			UE_LOGF(LogHttp, Warning, "%p: a response body over 2 GiB does not fit a response payload (use a receive stream): the request fails. url=%ls", this, *GetURL());
			FailFetch(UE::WasmHttp::ErrorResponseTooLarge);
			return;
		}
		StartCopy(ECopy::Body, Size);
		return;
	}

	if (Phase == 4 && BodyConsumed == Slot.BodyBytes.load())
	{
		// Everything that arrived before the body failed has been delivered: now the request fails (Other, the response kept)
		FailFetch(UE::WasmHttp::ErrorAfterResponse);
		return;
	}
	if (Phase == 2 && BodyConsumed == Slot.BodyBytes.load())
	{
		TSharedPtr<FWasmHttpResponse> Response = StaticCastSharedPtr<FWasmHttpResponse>(ResponseCommon);
		if (Response.IsValid() && !Response->bContentLengthFromHeader)
		{
			Response->ContentLength = uint64(BodyConsumed);
		}
		bFetchSucceeded = Response.IsValid();
		FetchError = bFetchSucceeded ? UE::WasmHttp::ErrorNone : UE::WasmHttp::ErrorRequest;
		Stage = EStage::Done;
	}
}

void FWasmHttpRequest::FailFetch(int32 Error)
{
	FetchError = Error;
	bFetchSucceeded = false;
	CopyInFlight = ECopy::None;
	CopyBuffer.Reset();
	Stage = EStage::Done;
}

void FWasmHttpRequest::StartCopy(ECopy Kind, int64 Size)
{
	if (Size <= 0 || Size > int64(MAX_int32))
	{
		FailFetch(UE::WasmHttp::ErrorRequest);
		return;
	}
	CopyBuffer = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>();
	CopyBuffer->SetNumUninitialized(int32(Size));
	CopyInFlight = Kind;
	const int32 Index = SlotIndex;
	const int32 Generation = SlotGeneration;
	const int32 bHead = (Kind == ECopy::Head) ? 1 : 0;
	// The task keeps the buffer alive, so the copy never lands in freed memory even when the request is gone before it runs
	TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> Buffer = CopyBuffer;
	const bool bQueued = UE::WasmHttp::RunOnMainThread([Buffer, Index, Generation, bHead]()
	{
		WasmHttp_Copy(double(UPTRINT(&UE::WasmHttp::GSlots[Index])), Index, Generation, double(UPTRINT(Buffer->GetData())), double(Buffer->Num()), bHead,
			UE::WasmHttp::GetWakeWord().GetAddressForJs());
	});
	if (!bQueued)
	{
		// The stage is now Done, so PollFetch hands the slot back and asks the main thread to drop the fetch
		UE_LOGF(LogHttp, Error, "%p: could not copy the response from the browser's main thread: the request fails. url=%ls", this, *GetURL());
		FailFetch(UE::WasmHttp::ErrorRequest);
	}
}

void FWasmHttpRequest::ReadResponseHead(const TArray<uint8>& Head, int32 StatusCode)
{
	// The effective URL line (empty when it is the URL fetch() was given) does not count, as libcurl counts no URL
	const int32 UrlLineBytes = Head.Find(uint8('\n'));
	const int64 HeaderBytes = (UrlLineBytes == INDEX_NONE) ? 0 : int64(Head.Num() - UrlLineBytes - 1);
	if (HeaderBytes > UE::WasmHttp::MaxResponseHeadBytes)
	{
		// The response stays, with the status (FinishRequest sets it for a head that was not read)
		UE_LOGF(LogHttp, Warning, "%p: %lld bytes of response headers are more than libcurl reads (%lld): the request fails. url=%ls", this, HeaderBytes, UE::WasmHttp::MaxResponseHeadBytes, *GetURL());
		FailFetch(UE::WasmHttp::ErrorResponseTooLarge);
		return;
	}
	bHeadReceived = true;
	TSharedPtr<FWasmHttpResponse> Response = StaticCastSharedPtr<FWasmHttpResponse>(ResponseCommon);

	// The effective URL line (empty when it is the URL fetch() was given), then one "name: value" line per header (UTF-8)
	const FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Head.GetData()), Head.Num());
	const FString HeadText(Converter.Length(), Converter.Get());
	int32 UrlLineEnd = INDEX_NONE;
	if (!HeadText.FindChar(TEXT('\n'), UrlLineEnd))
	{
		UrlLineEnd = HeadText.Len();
	}
	const FString UrlLine = HeadText.Left(UrlLineEnd);
	TArray<FString> Lines;
	HeadText.RightChop(UrlLineEnd + 1).ParseIntoArray(Lines, TEXT("\n"), true);
	TMap<FString, FString> Headers;
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		FString Name, Value;
		if (Lines[Index].Split(TEXT(":"), &Name, &Value))
		{
			Value.TrimStartInline();
			if (FString* Existing = Headers.Find(Name))
			{
				*Existing += TEXT(", ") + Value;
			}
			else
			{
				Headers.Add(MoveTemp(Name), MoveTemp(Value));
			}
		}
	}
	SetEffectiveURL(UrlLine.IsEmpty() ? FetchUrl : UrlLine);
	if (Response.IsValid())
	{
		// The Content-Length header when the server sent one (and the browser shows it), else the bytes received (set at the
		// end), as libcurl reports it on other platforms
		if (const FString* ContentLengthHeader = Headers.Find(TEXT("Content-Length")))
		{
			int64 Value = 0;
			if (LexTryParseString(Value, **ContentLengthHeader) && Value >= 0)
			{
				Response->ContentLength = uint64(Value);
				Response->bContentLengthFromHeader = true;
				// A response without a body (HEAD, 204, 304) may name a large size: only a body that will arrive must fit
				const bool bNoBody = Verb == TEXT("HEAD") || StatusCode == 204 || StatusCode == 304;
				if (!bInitializedWithValidStream && !bNoBody && Value > int64(MAX_int32))
				{
					UE_LOGF(LogHttp, Warning, "%p: a response body of %lld bytes does not fit a response payload (use a receive stream): the request fails. url=%ls", this, Value, *GetURL());
					Response->Headers = MoveTemp(Headers);
					HandleStatusCodeReceived(StatusCode);
					FailFetch(UE::WasmHttp::ErrorResponseTooLarge);
					return;
				}
			}
		}
		// The browser gives header names in lower case; FString keys compare without case, so GetHeader(TEXT("Content-Type")) finds them
		Response->Headers = MoveTemp(Headers);
	}
	HandleStatusCodeReceived(StatusCode);

	if (DelegateThreadPolicy == EHttpRequestDelegateThreadPolicy::CompleteOnHttpThread)
	{
		BroadcastResponseHeadersReceived();
	}
	else if (OnHeaderReceived().IsBound())
	{
		FHttpModule::Get().GetHttpManager().AddGameThreadTask([this, StrongThis = AsShared()]()
		{
			BroadcastResponseHeadersReceived();
		});
	}
}

bool FWasmHttpRequest::DeliverBody(const uint8* Data, int32 Size)
{
	BodyConsumed += Size;
	if (bInitializedWithValidStream)
	{
		// Each piece goes to the receive stream as it arrives; a stream that refuses it fails the request (as libcurl's write error does)
		if (!PassReceivedDataToStream(const_cast<uint8*>(Data), Size))
		{
			if (!bCanceled)
			{
				UE_LOGF(LogHttp, Warning, "%p: the response body stream refused the body: the request fails", this);
			}
			return false;
		}
		return true;
	}
	TSharedPtr<FWasmHttpResponse> Response = StaticCastSharedPtr<FWasmHttpResponse>(ResponseCommon);
	if (!Response.IsValid())
	{
		return false;
	}
	Response->AppendToPayload(Data, Size);
	return true;
}

bool FWasmHttpRequest::IsThreadedRequestComplete()
{
	// A cancel or a timeout is not a completion here: as with libcurl, AbortRequest (queued by CancelRequest, called by the
	// timers) ends the request through the HTTP manager, so it is completed exactly once
	PollFetch();
	return Stage == EStage::Done && ElapsedTime >= FHttpModule::Get().GetHttpDelayTime();
}

void FWasmHttpRequest::TickThreadedRequest(float DeltaSeconds)
{
	ElapsedTime += DeltaSeconds;
	PollFetch();
	if (DelegateThreadPolicy == EHttpRequestDelegateThreadPolicy::CompleteOnHttpThread)
	{
		CheckProgressDelegate();
	}
}

void FWasmHttpRequest::Tick(float DeltaSeconds)
{
	if (DelegateThreadPolicy == EHttpRequestDelegateThreadPolicy::CompleteOnGameThread)
	{
		CheckProgressDelegate();
	}
}

void FWasmHttpRequest::CheckProgressDelegate()
{
	// fetch() reports no upload progress: the body counts as sent once the fetch has started (recorded then, so it survives the
	// payload being closed before the last report)
	const uint64 Received = BytesReceived.load();
	const uint64 Sent = BytesSent.load();
	if (CompletionStatus == EHttpRequestStatus::Processing && (Received != LastReportedBytesReceived || Sent != LastReportedBytesSent))
	{
		LastReportedBytesReceived = Received;
		LastReportedBytesSent = Sent;
		OnRequestProgress64().ExecuteIfBound(SharedThis(this), Sent, Received);
	}
}

void FWasmHttpRequest::AbortRequest()
{
	if (!bCanceled && !bTimedOut && !bActivityTimedOut)
	{
		// The abort a cancel queued for an attempt that completed before it ran: the request has been started again since
		// (ClearInCaseOfRetry cleared the cancel), and this attempt was not cancelled
		return;
	}
	if (!bCanceled)
	{
		// A timeout: what the HTTP thread already has comes first, so a fetch whose response was all copied over before the timer
		// ran succeeds
		PollFetch();
	}
	StopConnectionTimeoutTimer();
	StopActivityTimeoutTimer();
	if (Stage == EStage::Done)
	{
		// Already handed to completion (finished, failed or refused): the HTTP manager completes it as it is. So a cancel that
		// arrives once the whole response is in completes the request as Succeeded (bSucceeded true, the response kept), not as
		// Cancelled. With a receive stream that is rarer: the cancel detaches the stream at once, and a body piece still to
		// deliver then fails the request as Cancelled
		return;
	}
	// The outcome is fixed here: FinishRequest reports the abort (cancel or timeout) only for a request it ended
	Stage = EStage::Done;
	bEndedByAbort = true;
	ReleaseSlot();
	FHttpManager& HttpManager = FHttpModule::Get().GetHttpManager();
	if (HttpManager.IsValidRequest(this))
	{
		HttpManager.CancelThreadedRequest(SharedThis(this));
	}
	else
	{
		FinishRequestNotInHttpManager();
	}
}

void FWasmHttpRequest::ReleaseSlot()
{
	FScopeLock Lock(&SlotLock);
	// A fetch still waiting for a slot is never started
	PendingStart.Reset();
	if (SlotIndex == INDEX_NONE)
	{
		return;
	}
	UE::WasmHttp::FSlot& Slot = UE::WasmHttp::GSlots[SlotIndex];
	if (Slot.JsDone.load() == 1)
	{
		Slot.Owner.store(0);
	}
	else
	{
		// The main thread still runs the fetch or holds its body: drop it there, and let a later AcquireSlot take the slot
		// back once the main thread has marked it done
		Slot.Owner.store(2);
		UE::WasmHttp::AbortSlot(SlotIndex, SlotGeneration);
	}
	SlotIndex = INDEX_NONE;
}

void FWasmHttpRequest::CleanupRequest()
{
	ReleaseSlot();
	CloseRequestPayloadDefaultImpl();
	if (!StreamedFilename.IsEmpty())
	{
		// The payload has closed the file it was given (SetupRequest opens it again for a new attempt)
		StreamSource.Reset();
	}
}

void FWasmHttpRequest::FinishRequest()
{
	// Completed now, whatever path got here: a cancel that comes later does not complete it again
	Stage = EStage::Done;
	PostProcess();
	CheckProgressDelegate();

	TSharedPtr<FWasmHttpResponse> Response = StaticCastSharedPtr<FWasmHttpResponse>(ResponseCommon);
	StopActivityTimeoutTimer();
	// The outcome was fixed when the transfer ended (Stage Done): a cancel or timeout flag raised after a finished fetch does not
	// turn a complete response into a failure
	const bool bSucceeded = bFetchSucceeded && !bEndedByAbort && Response.IsValid() && Response->GetResponseCode() > 0;
	if (!bSucceeded)
	{
		// A reason set before (a refused start) stands; otherwise it comes from how the transfer ended, set once
		if (FailureReason == EHttpFailureReason::None)
		{
			EHttpFailureReason Reason = EHttpFailureReason::Other;
			if (bEndedByAbort)
			{
				// No progress for HttpActivityTimeout seconds is a ConnectionError, as the other platforms report it
				Reason = bTimedOut ? EHttpFailureReason::TimedOut : (bActivityTimedOut ? EHttpFailureReason::ConnectionError : EHttpFailureReason::Cancelled);
			}
			else if (FetchError == UE::WasmHttp::ErrorNetwork || FetchError == UE::WasmHttp::ErrorConnectionTimeout)
			{
				// No response reached the game: a network failure, a response the browser hid (CORS, a refused port or mixed
				// content), or no response head in time for a request without a body (StartConnectionTimeoutTimer)
				Reason = EHttpFailureReason::ConnectionError;
			}
			else if (FetchError == UE::WasmHttp::ErrorTimeoutWithBody)
			{
				// Not a ConnectionError: the browser does not say how much of the body went out, and FHttpRetrySystem never
				// sends a TimedOut request again
				Reason = EHttpFailureReason::TimedOut;
			}
			else if (FetchError == UE::WasmHttp::ErrorAborted)
			{
				Reason = EHttpFailureReason::Cancelled;
			}
			else if (FetchError == UE::WasmHttp::ErrorResponseTooLarge)
			{
				Reason = EHttpFailureReason::ResponseTooLarge;
			}
			// Otherwise Other: the request could not be made, or it failed after the server answered (kept apart from
			// ConnectionError, so the retry system does not send again a request the server already received)

			// Unlike libcurl, on purpose: fetch() does not tell a request that never reached the server from one the server
			// answered but whose response the browser hid (CORS, mixed content, a refused port), and an activity timeout cannot
			// tell either. FHttpRetrySystem always resends a ConnectionError, so only a verb that is safe to send again reports
			// one; any other (POST, PATCH, ...), which the server may already have processed, reports Other
			const bool bSafeToResend = Verb == TEXT("GET") || Verb == TEXT("HEAD") || Verb == TEXT("OPTIONS") || Verb == TEXT("PUT") || Verb == TEXT("DELETE");
			if (Reason == EHttpFailureReason::ConnectionError && !bSafeToResend)
			{
				Reason = EHttpFailureReason::Other;
			}
			SetFailureReason(Reason);
		}
		// The response stays whenever the server answered; only a request that got no answer has none
		if (!bAnswered)
		{
			ResponseCommon = nullptr;
		}
		else if (Response.IsValid())
		{
			if (!bHeadReceived)
			{
				// Answered, but the head was not copied over before the request ended: the status is known. Set directly, not
				// through HandleStatusCodeReceived, whose delegate would only reach the game thread after the completion
				Response->SetResponseCode(AnsweredStatus);
			}
			if (!Response->bContentLengthFromHeader)
			{
				// No Content-Length header: the bytes received, as on success
				Response->ContentLength = uint64(BodyConsumed);
			}
		}
	}

	OnFinishRequest(bSucceeded);
}

FHttpResponsePtr FWasmHttpRequest::CreateResponse()
{
	return MakeShared<FWasmHttpResponse>(*this);
}

void FWasmHttpRequest::MockResponseData()
{
	bFetchSucceeded = true;
	Stage = EStage::Done;
}

/****************************************************************************
 * FWasmHttpResponse
 ***************************************************************************/

FWasmHttpResponse::FWasmHttpResponse(const FWasmHttpRequest& InRequest)
	: FHttpResponseCommon(InRequest)
{
}

TArray<FString> FWasmHttpResponse::GetAllHeaders() const
{
	TArray<FString> Result;
	Result.Reserve(Headers.Num());
	for (const TPair<FString, FString>& Header : Headers)
	{
		Result.Emplace(FString::Printf(TEXT("%s: %s"), *Header.Key, *Header.Value));
	}
	return Result;
}

FString FWasmHttpResponse::GetContentType() const
{
	return GetHeader(TEXT("Content-Type"));
}

uint64 FWasmHttpResponse::GetContentLength() const
{
	return ContentLength.load();
}
