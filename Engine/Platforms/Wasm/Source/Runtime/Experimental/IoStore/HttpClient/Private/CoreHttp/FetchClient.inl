// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The IoStore HTTP client (IO/Http/Client.h) over the browser's fetch(), for the web platform. Http.cpp includes it in place of
// the socket client when IAS_HTTP_FETCH is set (IoStoreHttpClient_Wasm.Build.cs): the browser has no TCP sockets, and it owns
// name resolution, connections, TLS and HTTP/2.
//
// Threads: the event loop's thread (the caller of FEventLoop::Tick, a pthread Worker) never runs its own JavaScript event loop,
// so every fetch() runs on the browser's main thread through an asynchronous proxy, as the platform's FHttpModule does. The main
// thread reports progress through a slot in shared memory, which Tick() polls; when a body is complete, Tick() allocates its
// buffer and asks the main thread (asynchronously again) to copy the status text, headers and body into it. No thread waits for
// another. Requests to one host run at most FHost::MaxActive at once; the others wait in the loop.

#pragma once

#if !defined(NO_UE_INCLUDES)
#include <Containers/AnsiString.h>
#include <HAL/PlatformProcess.h>
#include <HAL/PlatformTime.h>
#include <Templates/Function.h>
#include <Templates/UniquePtr.h>
#endif

#include <emscripten/em_js.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

#include <atomic>
#include <cstring>

namespace UE::IoStore::HTTP::Fetch
{

/**
 * What the main thread reports about one fetch. The main thread writes it (JavaScript, at the offsets below) and the loop reads
 * it. Slots are static, so a fetch the main thread still runs never writes into freed memory: a slot is reused only after the
 * main thread has set JsDone.
 */
struct alignas(8) FSlot
{
	std::atomic<int32>	Phase;			// 0 running; 2 body complete (held by the main thread); 3 failed; 4 copied
	int32				Status;			// the HTTP status
	int32				Error;			// phase 3: 1 network error or a CORS refusal, 2 aborted, 3 the request could not be made
	std::atomic<int32>	JsDone;			// 1: the main thread no longer writes into this slot
	std::atomic<int64>	HeaderBytes;	// phase 2: the size of the status text line and the header lines
	std::atomic<int64>	BodyBytes;		// phase 2: the body size
	std::atomic<int64>	BytesReceived;	// body bytes received so far (the main thread writes all three with Atomics)
	std::atomic<int32>	Owner;			// loop side only: 0 free, 1 held, 2 given up (free once JsDone is set)
	int32				Generation;		// tells one use of the slot from the next
};
static_assert(offsetof(FSlot, Phase) == 0 && offsetof(FSlot, Status) == 4 && offsetof(FSlot, Error) == 8 && offsetof(FSlot, JsDone) == 12, "IasFetch_* read this layout");
static_assert(offsetof(FSlot, HeaderBytes) == 16 && offsetof(FSlot, BodyBytes) == 24 && offsetof(FSlot, BytesReceived) == 32, "IasFetch_* read this layout");
static_assert(sizeof(std::atomic<int64>) == 8 && std::atomic<int64>::is_always_lock_free, "the main thread writes these with Atomics on a BigInt64Array");

enum EPhase : int32 { PhaseRunning = 0, PhaseComplete = 2, PhaseFailed = 3, PhaseCopied = 4 };
enum EError : int32 { ErrorNone = 0, ErrorNetwork = 1, ErrorAborted = 2, ErrorRequest = 3 };

static constexpr int32 NumSlots = 256;
static FSlot GSlots[NumSlots];
static std::atomic<int32> GNextSlot{ 0 };

static void RetryPendingAborts();

static int32 AcquireSlot(int32& OutGeneration)
{
	RetryPendingAborts();
	const int32 Start = GNextSlot.fetch_add(1, std::memory_order_relaxed);
	for (int32 Offset = 0; Offset < NumSlots; ++Offset)
	{
		const int32 Index = (Start + Offset) & (NumSlots - 1);
		FSlot& Slot = GSlots[Index];
		int32 Expected = 0;
		bool bTaken = Slot.Owner.compare_exchange_strong(Expected, 1);
		if (!bTaken && Expected == 2 && Slot.JsDone.load() == 1)
		{
			bTaken = Slot.Owner.compare_exchange_strong(Expected, 1);
		}
		if (bTaken)
		{
			Slot.Status = 0;
			Slot.Error = ErrorNone;
			Slot.HeaderBytes.store(0);
			Slot.BodyBytes.store(0);
			Slot.BytesReceived.store(0);
			Slot.Generation = Slot.Generation + 1;
			Slot.JsDone.store(0);
			Slot.Phase.store(PhaseRunning);
			OutGeneration = Slot.Generation;
			return Index;
		}
	}
	return -1;
}

static double Address(const void* Pointer)
{
	return double(UPTRINT(Pointer));
}

/** Runs Function on the browser's main thread later; the caller never waits. False when it could not be queued */
[[nodiscard]] static bool RunOnMainThread(TUniqueFunction<void()>&& Function)
{
	using FTask = TUniqueFunction<void()>;
	FTask* Task = new FTask(MoveTemp(Function));
	auto Run = [] (void* Arg)
	{
		FTask* Task = static_cast<FTask*>(Arg);
		(*Task)();
		delete Task;
	};
	if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Run, Task))
	{
		delete Task;
		return false;
	}
	return true;
}

/**
 * Aborts that could not be queued: their slots stay given up (Owner 2, JsDone 0) and cannot be reused until the main thread
 * drops them, so they are queued again before the next slot is taken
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
	FScopeLock _(&GPendingAbortsLock);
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
		FScopeLock _(&GPendingAbortsLock);
		GPendingAborts.Emplace(Index, Generation);
		GPendingAbortCount.store(GPendingAborts.Num(), std::memory_order_relaxed);
	}
}

} // namespace UE::IoStore::HTTP::Fetch

// The JavaScript side (the browser's main thread). Pointers are passed as doubles (wasm64-safe). Every write into a slot first
// checks that the fetch is still the slot's current one (ueIasFetch.live), so a fetch that was given up never writes again.
EM_JS(void, IasFetch_Start, (double SlotPtr, int SlotIndex, int Generation, double Method, double Url, double Headers, double BodyPtr, double BodyLength), {
	var State = Module.ueIasFetch || (Module.ueIasFetch = { live: {}, cancelled: {} });
	var Ints = function() { return new Int32Array(HEAP8.buffer, SlotPtr, 4); };
	var Longs = function() { return new BigInt64Array(HEAP8.buffer, SlotPtr + 16, 3); };
	var Entry = { gen: Generation, ctrl: null, head: null, body: null };
	var Fail = function(Kind) {
		if (State.live[SlotIndex] !== Entry) { return; }
		delete State.live[SlotIndex];
		var I = Ints(); I[2] = Kind; Atomics.store(I, 0, 3); Atomics.store(I, 3, 1);
	};
	State.live[SlotIndex] = Entry;
	if (State.cancelled[SlotIndex] === Generation) { delete State.cancelled[SlotIndex]; Fail(2); return; }
	var UrlText = UTF8ToString(Url);
	var Init = { method: UTF8ToString(Method), headers: [], mode: 'cors', cache: 'no-store', redirect: 'follow', credentials: 'same-origin' };
	UTF8ToString(Headers).split('\n').forEach(function(Line) {
		var Colon = Line.indexOf(':');
		if (Colon > 0) { Init.headers.push([Line.substring(0, Colon).trim(), Line.substring(Colon + 1).trim()]); }
	});
	if (BodyLength > 0) { Init.body = HEAPU8.slice(BodyPtr, BodyPtr + BodyLength); }
	if (typeof AbortController !== 'undefined') { Entry.ctrl = new AbortController(); Init.signal = Entry.ctrl.signal; }
	var Pending;
	try { Pending = fetch(UrlText, Init); } catch (Error) { Fail(3); return; }
	Pending.then(function(Response) {
		if (State.live[SlotIndex] !== Entry) { return; }
		Ints()[1] = Response.status;
		var Head = (Response.statusText || "") + '\n';
		Response.headers.forEach(function(Value, Name) { Head += Name + ': ' + Value + '\n'; });
		// The whole body is assembled here: the client hands content to its caller in one destination buffer, and its requests
		// are ranged reads of on-demand chunks (partition-sized), not open-ended downloads
		var Chunks = [];
		var Total = 0;
		var Finish = function() {
			if (State.live[SlotIndex] !== Entry) { return; }
			var Body = new Uint8Array(Total);
			var Offset = 0;
			Chunks.forEach(function(Chunk) { Body.set(Chunk, Offset); Offset += Chunk.length; });
			Entry.head = new TextEncoder().encode(Head);
			Entry.body = Body;
			var L = Longs();
			Atomics.store(L, 0, BigInt(Entry.head.length)); Atomics.store(L, 1, BigInt(Total)); Atomics.store(L, 2, BigInt(Total));
			Atomics.store(Ints(), 0, 2);
		};
		if (!Response.body || !Response.body.getReader) {
			return Response.arrayBuffer().then(function(Buffer) { Chunks.push(new Uint8Array(Buffer)); Total = Buffer.byteLength; Finish(); });
		}
		var Reader = Response.body.getReader();
		var Pump = function() {
			return Reader.read().then(function(Part) {
				if (State.live[SlotIndex] !== Entry) { Reader.cancel().catch(function() {}); return; }
				if (Part.done) { Finish(); return; }
				Chunks.push(Part.value);
				Total += Part.value.length;
				Atomics.store(Longs(), 2, BigInt(Total));
				return Pump();
			});
		};
		return Pump();
	}).catch(function(Error) {
		Fail(Error && Error.name === 'AbortError' ? 2 : (Error && Error.name === 'TypeError' ? 1 : 3));
	});
});

EM_JS(void, IasFetch_Copy, (double SlotPtr, int SlotIndex, int Generation, double Dest, double Size), {
	var State = Module.ueIasFetch;
	var Entry = State && State.live[SlotIndex];
	if (!Entry || Entry.gen !== Generation || !Entry.body) { return; } // given up meanwhile: the abort already marked the slot
	var I = new Int32Array(HEAP8.buffer, SlotPtr, 4);
	delete State.live[SlotIndex];
	if (Entry.head.length + Entry.body.length === Size) {
		HEAPU8.set(Entry.head, Dest);
		HEAPU8.set(Entry.body, Dest + Entry.head.length);
		Atomics.store(I, 0, 4);
	} else {
		I[2] = 3; Atomics.store(I, 0, 3);
	}
	Atomics.store(I, 3, 1);
});

EM_JS(void, IasFetch_Abort, (double SlotPtr, int SlotIndex, int Generation), {
	var State = Module.ueIasFetch || (Module.ueIasFetch = { live: {}, cancelled: {} });
	var Entry = State.live[SlotIndex];
	var I = new Int32Array(HEAP8.buffer, SlotPtr, 4);
	if (Entry && Entry.gen === Generation) {
		delete State.live[SlotIndex];
		if (Entry.ctrl) { try { Entry.ctrl.abort(); } catch (Error) {} }
		I[2] = 2; Atomics.store(I, 0, 3); Atomics.store(I, 3, 1);
	} else if (Atomics.load(I, 3) === 0) {
		State.cancelled[SlotIndex] = Generation; // the start has not run yet: it fails at once
	}
});

bool UE::IoStore::HTTP::Fetch::QueueAbort(int32 Index, int32 Generation)
{
	return RunOnMainThread([Index, Generation] ()
	{
		IasFetch_Abort(Address(&GSlots[Index]), Index, Generation);
	});
}

namespace UE::IoStore::HTTP
{

// {{{1 url ....................................................................

////////////////////////////////////////////////////////////////////////////////
struct FFetchUrl
{
	FAnsiStringView	HostName;
	uint32			Port = 0;
	int32			PathOffset = -1;
	bool			bTls = false;
};

////////////////////////////////////////////////////////////////////////////////
static bool ParseFetchUrl(FAnsiStringView Url, FFetchUrl& Out)
{
	Out = {};
	int32 Cursor;
	if (Url.StartsWith("http://"))
	{
		Cursor = 7;
	}
	else if (Url.StartsWith("https://"))
	{
		Cursor = 8;
		Out.bTls = true;
	}
	else
	{
		return false;
	}

	const int32 AuthorityStart = Cursor;
	while (Cursor < Url.Len() && Url[Cursor] != '/' && Url[Cursor] != '?' && Url[Cursor] != '#')
	{
		++Cursor;
	}
	FAnsiStringView Authority = Url.Mid(AuthorityStart, Cursor - AuthorityStart);
	if (int32 At; Authority.FindLastChar('@', At))
	{
		Authority = Authority.Mid(At + 1);
	}
	if (int32 Colon; Authority.FindLastChar(':', Colon) && !Authority.EndsWith("]"))
	{
		for (int32 Index = Colon + 1; Index < Authority.Len(); ++Index)
		{
			const char Char = Authority[Index];
			if (Char < '0' || Char > '9')
			{
				return false;
			}
			Out.Port = Out.Port * 10 + uint32(Char - '0');
		}
		Authority = Authority.Left(Colon);
	}
	if (Authority.IsEmpty() || Out.Port > 0xffff)
	{
		return false;
	}
	Out.HostName = Authority;
	Out.PathOffset = Cursor;
	return true;
}



// {{{1 cert-roots .............................................................

// The browser verifies certificates with its own store: the roots are only kept so the callers' checks pass
static FCertRoots GFetchDefaultCertRoots;
static const FCertRootsRef GFetchNoTls = 0;
static const FCertRootsRef GFetchDefaultTls = ~0ull;

FCertRoots::~FCertRoots()						{ Handle = 0; }
FCertRoots::FCertRoots(FMemoryView PemData)		{ Handle = 1; }
int32 FCertRoots::Num() const					{ return 0; }
void FCertRoots::SetDefault(FCertRoots&& Roots)	{ GFetchDefaultCertRoots = MoveTemp(Roots); }
FCertRootsRef FCertRoots::NoTls()				{ return GFetchNoTls; }
FCertRootsRef FCertRoots::Default()				{ return GFetchDefaultTls; }
FCertRootsRef FCertRoots::Explicit(const FCertRoots& Roots) { return Roots.IsValid() ? FCertRootsRef(Roots.Handle) : GFetchDefaultTls; }



// {{{1 host ...................................................................

////////////////////////////////////////////////////////////////////////////////
class FHost
{
public:
	FAnsiString		Origin;			// scheme://host[:port]
	FAnsiString		HostName;
	uint32			Port = 0;
	uint32			MaxActive = 1;	// fetches to this host at once
	uint32			Active = 0;		// the loop's thread only
};

////////////////////////////////////////////////////////////////////////////////
int32 FConnectionPool::FParams::SetHostFromUrl(FAnsiStringView Url)
{
	FFetchUrl Parsed;
	if (!ParseFetchUrl(Url, Parsed))
	{
		return -1;
	}
	HostName = Parsed.HostName;
	VerifyCert = Parsed.bTls ? FCertRoots::Default() : FCertRoots::NoTls();
	if (Parsed.Port)
	{
		Port = Parsed.Port;
	}
	return Parsed.PathOffset;
}

////////////////////////////////////////////////////////////////////////////////
FConnectionPool::FConnectionPool(const FParams& Params)
{
	const bool bTls = (Params.VerifyCert != GFetchNoTls);
	FHost* Host = new FHost();
	Host->HostName = FAnsiString(Params.HostName);
	Host->Port = Params.Port;
	TAnsiStringBuilder<256> Origin;
	Origin << (bTls ? "https://" : "http://") << Params.HostName;
	if (Params.Port != 0 && Params.Port != (bTls ? 443u : 80u))
	{
		Origin << ":" << Params.Port;
	}
	Host->Origin = FAnsiString(Origin.ToView());
	// The browser pools connections itself (HTTP/1.1: about six per origin; HTTP/2: one, multiplexed). This bounds how many
	// requests the loop gives it at once for this host, like the socket client's connections times requests per connection.
	const uint32 Requested = uint32(FMath::Max<int32>(Params.ConnectionCount, 1)) * uint32(FMath::Max<int32>(Params.MaxInflight, 1));
	Host->MaxActive = FMath::Clamp<uint32>(Requested, 1u, 32u);
	Ptr = Host;
}

////////////////////////////////////////////////////////////////////////////////
FConnectionPool::~FConnectionPool()
{
	delete Ptr;
}

bool FConnectionPool::Resolve()										{ return Ptr != nullptr; } // the browser resolves names
uint32 FConnectionPool::GetIps(uint32* Out, uint32 Count) const		{ return 0; }
bool FConnectionPool::IsValidHostUrl(FAnsiStringView Url)			{ FFetchUrl Parsed; return ParseFetchUrl(Url, Parsed); }

void FConnectionPool::Describe(FAnsiStringBuilderBase& Out) const
{
	if (Ptr != nullptr)
	{
		Out << Ptr->Origin << " (fetch, " << Ptr->MaxActive << " at once)";
	}
}



// {{{1 activity ...............................................................

////////////////////////////////////////////////////////////////////////////////
struct FActivityNode
{
	enum class EStage : uint8
	{
		Built,		// made by FEventLoop::Request, not sent
		Queued,		// sent; waiting for its host to have room
		Fetching,	// the main thread runs fetch()
		Copying,	// the main thread copies the response into Data
		Response,	// sink: the status and headers
		Content,	// sink: the content
		Cancelled,
		Failed,
	};

	FAnsiString			Method;
	FAnsiString			Url;
	FAnsiString			Headers;			// "name: value\n" lines
	TArray<uint8>		Body;				// the request body (rare: the on-demand client only reads)
	FHost*				Host = nullptr;		// null: a request by absolute URL (OwnHost)
	TUniquePtr<FHost>	OwnHost;
	FTicketSink			Sink;
	UPTRINT				SinkParam = 0;
	uint32				Slot = 0;			// the ticket's bit
	EStage				Stage = EStage::Built;

	int32				FetchSlot = -1;
	int32				FetchGeneration = 0;
	FIoBuffer			Data;				// the status text, the headers, then the body
	int64				HeaderBytes = 0;
	uint32				StatusCode = 0;
	int64				ContentLength = 0;
	FAnsiStringView		StatusMessage;
	TArray<TPair<FAnsiStringView, FAnsiStringView>> ResponseHeaders;
	FIoBuffer*			Dest = nullptr;
	const char*			ErrorReason = "";
	uint32				ErrorCode = 0;

	uint64				SentCycles = 0;
	uint64				StartCycles = 0;
	uint64				ProgressCycles = 0;	// the last time the fetch moved (phase or bytes)
	int32				LastPhase = -1;
	int64				LastBytesReceived = -1;
	uint64				ResponseCycles = 0;
	uint64				DoneCycles = 0;

	FHost&				GetHost() { return Host != nullptr ? *Host : *OwnHost; }
	static void			Destroy(FActivityNode* Activity) { delete Activity; }
};

////////////////////////////////////////////////////////////////////////////////
static void FetchStart(FActivityNode& Activity)
{
	int32 Generation = 0;
	const int32 Index = Fetch::AcquireSlot(Generation);
	if (Index < 0)
	{
		Activity.Stage = FActivityNode::EStage::Failed;
		Activity.ErrorReason = "No free fetch slot";
		return;
	}
	Activity.FetchSlot = Index;
	Activity.FetchGeneration = Generation;
	Activity.Stage = FActivityNode::EStage::Fetching;
	Activity.StartCycles = FPlatformTime::Cycles64();
	Activity.ProgressCycles = Activity.StartCycles;
	++Activity.GetHost().Active;

	struct FStart
	{
		FAnsiString Method;
		FAnsiString Url;
		FAnsiString Headers;
		TArray<uint8> Body;
	};
	TSharedRef<FStart> Start = MakeShared<FStart>();
	Start->Method = Activity.Method;
	Start->Url = Activity.Url;
	Start->Headers = Activity.Headers;
	Start->Body = Activity.Body;
	const bool bQueued = Fetch::RunOnMainThread([Start, Index, Generation] ()
	{
		IasFetch_Start(Fetch::Address(&Fetch::GSlots[Index]), Index, Generation, Fetch::Address(*Start->Method), Fetch::Address(*Start->Url),
			Fetch::Address(*Start->Headers), Fetch::Address(Start->Body.GetData()), double(Start->Body.Num()));
	});
	if (!bQueued)
	{
		// The main thread never saw this fetch: the slot is free at once and the request fails (the caller calls the sink)
		Fetch::FSlot& Slot = Fetch::GSlots[Index];
		Slot.JsDone.store(1);
		Slot.Owner.store(0);
		Activity.FetchSlot = -1;
		--Activity.GetHost().Active;
		Activity.Stage = FActivityNode::EStage::Failed;
		Activity.ErrorReason = "Could not start fetch() on the browser's main thread";
	}
}

////////////////////////////////////////////////////////////////////////////////
static void FetchRelease(FActivityNode& Activity)
{
	if (Activity.FetchSlot < 0)
	{
		return;
	}
	--Activity.GetHost().Active;
	Fetch::FSlot& Slot = Fetch::GSlots[Activity.FetchSlot];
	if (Slot.JsDone.load() == 1)
	{
		Slot.Owner.store(0);
	}
	else
	{
		// Still running on the main thread: drop it there; a later AcquireSlot takes the slot back once it is marked done
		Slot.Owner.store(2);
		Fetch::AbortSlot(Activity.FetchSlot, Activity.FetchGeneration);
	}
	Activity.FetchSlot = -1;
}

////////////////////////////////////////////////////////////////////////////////
static void ParseResponseHead(FActivityNode& Activity)
{
	const FMemoryView View = Activity.Data.GetView();
	const FAnsiStringView Head((const ANSICHAR*)View.GetData(), int32(Activity.HeaderBytes));
	int32 LineStart = 0;
	bool bFirst = true;
	while (LineStart < Head.Len())
	{
		int32 LineEnd = LineStart;
		while (LineEnd < Head.Len() && Head[LineEnd] != '\n')
		{
			++LineEnd;
		}
		const FAnsiStringView Line = Head.Mid(LineStart, LineEnd - LineStart);
		if (bFirst)
		{
			Activity.StatusMessage = Line;
			bFirst = false;
		}
		else if (int32 Colon; Line.FindChar(':', Colon))
		{
			Activity.ResponseHeaders.Emplace(Line.Left(Colon).TrimStartAndEnd(), Line.Mid(Colon + 1).TrimStartAndEnd());
		}
		LineStart = LineEnd + 1;
	}
	Activity.ContentLength = int64(View.GetSize()) - Activity.HeaderBytes;
}



// {{{1 request ................................................................

////////////////////////////////////////////////////////////////////////////////
static FAnsiStringView MimeTypeToString(EMimeType MimeType)
{
	switch (MimeType)
	{
	case EMimeType::Text:				return "text/html";
	case EMimeType::Binary:				return "application/octet-stream";
	case EMimeType::Json:				return "application/json";
	case EMimeType::Xml:				return "application/xml";
	case EMimeType::CbObject:			return "application/x-ue-cb";
	case EMimeType::CbPackage:			return "application/x-ue-pkg";
	case EMimeType::CompressedBuffer:	return "application/x-ue-comp";
	default:							break;
	}
	return {};
}

FRequest::FRequest(FRequest&& Rhs)					{ Swap(Ptr, Rhs.Ptr); }
FRequest& FRequest::operator = (FRequest&& Rhs)		{ Swap(Ptr, Rhs.Ptr); return *this; }
FRequest::~FRequest()								{ if (Ptr != nullptr) { FActivityNode::Destroy(Ptr); } }
void FRequest::Accept(EMimeType MimeType)			{ Accept(MimeTypeToString(MimeType)); }
void FRequest::Accept(FAnsiStringView MimeType)		{ if (!MimeType.IsEmpty()) { Header("Accept", MimeType); } }

////////////////////////////////////////////////////////////////////////////////
void FRequest::Header(FAnsiStringView Key, FAnsiStringView Value)
{
	// Headers the browser owns are not set (fetch() would drop them). "pragma" asks proxy caches for debug headers; for a
	// cross-origin host it would also add a CORS preflight to every request, so it is left out too.
	static const FAnsiStringView Skipped[] = { "host", "connection", "content-length", "user-agent", "accept-encoding", "pragma" };
	for (FAnsiStringView Name : Skipped)
	{
		if (Key.Equals(Name, ESearchCase::IgnoreCase))
		{
			return;
		}
	}
	Ptr->Headers.Append(Key);
	Ptr->Headers.Append(": ");
	Ptr->Headers.Append(Value);
	Ptr->Headers.AppendChar('\n');
}

////////////////////////////////////////////////////////////////////////////////
void FRequest::Content(const void* Data, SIZE_T Size, EMimeType MimeType)
{
	Content(Data, Size, MimeTypeToString(MimeType));
}

////////////////////////////////////////////////////////////////////////////////
void FRequest::Content(const void* Data, SIZE_T Size, FAnsiStringView MimeType)
{
	Ptr->Body.Append((const uint8*)Data, int32(Size));
	if (!MimeType.IsEmpty())
	{
		Header("Content-Type", MimeType);
	}
}



// {{{1 response ...............................................................

static const FActivityNode& AsActivity(const void* Self) { return *(const FActivityNode*)Self; }

EStatusCodeClass FResponse::GetStatus() const
{
	const uint32 Code = GetStatusCode();
	if (Code <= 199) return EStatusCodeClass::Informational;
	if (Code <= 299) return EStatusCodeClass::Successful;
	if (Code <= 399) return EStatusCodeClass::Redirection;
	if (Code <= 499) return EStatusCodeClass::ClientError;
	if (Code <= 599) return EStatusCodeClass::ServerError;
	return EStatusCodeClass::Unknown;
}

uint32 FResponse::GetStatusCode() const				{ return AsActivity(this).StatusCode; }
FAnsiStringView FResponse::GetStatusMessage() const	{ return AsActivity(this).StatusMessage; }
int64 FResponse::GetContentLength() const			{ return AsActivity(this).ContentLength; }

EContentStatus FResponse::GetContentStatus() const
{
	return GetContentLength() == 0 ? EContentStatus::NoContent : EContentStatus::KnownSize;
}

EMimeType FResponse::GetContentType() const
{
	FAnsiStringView Value;
	GetContentType(Value);
	if (Value == "text/html")					return EMimeType::Text;
	if (Value == "application/octet-stream")	return EMimeType::Binary;
	if (Value == "application/json")			return EMimeType::Json;
	if (Value == "application/xml")				return EMimeType::Xml;
	if (Value == "application/x-ue-cb")			return EMimeType::CbObject;
	if (Value == "application/x-ue-pkg")		return EMimeType::CbPackage;
	if (Value == "application/x-ue-comp")		return EMimeType::CompressedBuffer;
	return EMimeType::Unknown;
}

void FResponse::GetContentType(FAnsiStringView& Out) const
{
	Out = GetHeader("Content-Type");
	if (int32 SemiColon; Out.FindChar(';', SemiColon))
	{
		Out = Out.Left(SemiColon).TrimEnd();
	}
}

FAnsiStringView FResponse::GetHeader(FAnsiStringView Name) const
{
	// The browser gives header names in lower case
	for (const TPair<FAnsiStringView, FAnsiStringView>& Header : AsActivity(this).ResponseHeaders)
	{
		if (Header.Key.Equals(Name, ESearchCase::IgnoreCase))
		{
			return Header.Value;
		}
	}
	return {};
}

void FResponse::ReadHeaders(FHeaderSink Sink) const
{
	for (const TPair<FAnsiStringView, FAnsiStringView>& Header : AsActivity(this).ResponseHeaders)
	{
		if (!Sink(Header.Key, Header.Value))
		{
			break;
		}
	}
}

void FResponse::SetDestination(FIoBuffer* Buffer)
{
	const_cast<FActivityNode&>(AsActivity(this)).Dest = Buffer;
}



// {{{1 ticket-status ..........................................................

FTicketStatus::EId FTicketStatus::GetId() const
{
	switch (AsActivity(this).Stage)
	{
	case FActivityNode::EStage::Response:	return EId::Response;
	case FActivityNode::EStage::Content:	return EId::Content;
	case FActivityNode::EStage::Cancelled:	return EId::Cancelled;
	default:								break;
	}
	return EId::Error;
}

UPTRINT FTicketStatus::GetParam() const				{ return AsActivity(this).SinkParam; }
FTicket FTicketStatus::GetTicket() const			{ return 1ull << AsActivity(this).Slot; }
uint32 FTicketStatus::GetIndex() const				{ return AsActivity(this).Slot; }
FResponse& FTicketStatus::GetResponse() const		{ check(GetId() < EId::Content); return *(FResponse*)this; }
uint32 FTicketStatus::GetContentLength() const		{ return uint32(AsActivity(this).ContentLength); }
const FTicketPerf& FTicketStatus::GetPerf() const	{ return *(const FTicketPerf*)this; }

bool FTicketStatus::IsComplete() const
{
	const EId Id = GetId();
	if (Id == EId::Response)
	{
		return GetResponse().GetContentStatus() == EContentStatus::NoContent;
	}
	if (Id == EId::Content)
	{
		return GetContent().GetSize() == uint64(FMath::Max<int64>(AsActivity(this).ContentLength, 0));
	}
	return true;
}

const FIoBuffer& FTicketStatus::GetContent() const
{
	check(GetId() == EId::Content);
	return *AsActivity(this).Dest;
}

FTicketStatus::FError FTicketStatus::GetError() const
{
	check(GetId() == EId::Error);
	const FActivityNode& Activity = AsActivity(this);
	return { Activity.ErrorReason, Activity.ErrorCode };
}

#if IAS_HTTP_WITH_PERF
FTicketPerf::FSample FTicketPerf::GetSample() const
{
	const FActivityNode& Activity = AsActivity(this);
	auto ToMs = [] (uint64 From, uint64 To)
	{
		const double Ms = (To > From) ? FPlatformTime::ToMilliseconds64(To - From) : 0.0;
		return uint16(FMath::Min(Ms, 65535.0));
	};
	FSample Sample = {
		ToMs(Activity.SentCycles, Activity.StartCycles),
		ToMs(Activity.StartCycles, Activity.ResponseCycles),
		ToMs(Activity.ResponseCycles, Activity.DoneCycles),
		0,
	};
	uint64 Bps = ~0u;
	if (Sample.RecvMs)
	{
		Bps = (uint64(FMath::Max<int64>(Activity.ContentLength, 0)) * 1000ull) / Sample.RecvMs;
	}
	Sample.RecvKiBps = uint16(FMath::Min<uint64>(Bps >> 10, 0xffffu));
	return Sample;
}
#endif



// {{{1 perf ...................................................................

class FRecvStats
{
public:
	static void Fill(FLoopPerf& Out, uint64 TotalBytes, uint32 KiBps, uint32 TtfbMs)
	{
		Out.RecvKiB = uint32(TotalBytes >> 10);
		Out.TtfbSamples = 0;
		for (uint32 Index = 0; Index < 8; ++Index)
		{
			Out.TtfbSamples |= uint64(FMath::Min<uint32>(TtfbMs, 255u)) << (Index * 8);
		}
		for (uint16& Bucket : Out.RecvKiBps)
		{
			Bucket = uint16(FMath::Min<uint32>(KiBps, 0xffffu));
		}
	}
};

uint32 FLoopPerf::GetTotalRecvKiB() const		{ return RecvKiB; }
uint32 FLoopPerf::GetRecvKiBpsCount() const		{ return UE_ARRAY_COUNT(RecvKiBps); }
uint32 FLoopPerf::GetRecvKiBps(uint32 Index) const { check(Index < GetRecvKiBpsCount()); return RecvKiBps[Index]; }
uint32 FLoopPerf::GetRecvKiBps() const			{ return RecvKiBps[0]; }
uint32 FLoopPerf::GetTimeToFirstByteMs() const	{ return uint32(TtfbSamples & 0xff); }

void FLoopPerf::GetRecvKiBps(uint32 (&Out)[RecvBucketCount]) const
{
	for (uint32 Index = 0; Index < RecvBucketCount; ++Index)
	{
		Out[Index] = RecvKiBps[Index];
	}
}



// {{{1 loop ...................................................................

////////////////////////////////////////////////////////////////////////////////
class FEventLoop::FImpl
{
public:
	~FImpl();
	FTicket		Send(FActivityNode* Activity);
	uint32		Tick(int32 PollTimeoutMs);
	bool		IsIdle() const { return FreeSlots.load(std::memory_order_relaxed) == ~0ull; }
	void		Cancel(FTicket Ticket) { Cancels.fetch_or(Ticket, std::memory_order_relaxed); }
	void		SetFailTimeout(int32 TimeoutMs) { FailTimeoutMs = (TimeoutMs > 0) ? TimeoutMs : DefaultFailTimeoutMs; }
	void		SamplePerf(FLoopPerf& Out) const;

private:
	bool		Advance(FActivityNode& Activity, uint64 CancelMask, uint64 NowCycles);
	void		Deliver(FActivityNode& Activity);
	void		CallSink(FActivityNode& Activity);

	FCriticalSection			Lock;
	TArray<FActivityNode*>		Pending;		// sent, not yet seen by Tick (under Lock)
	TArray<FActivityNode*>		Activities;		// the loop's thread only
	std::atomic<uint64>			FreeSlots = ~0ull;
	std::atomic<uint64>			Cancels = 0;
	// As the socket client: a request that makes no progress for this long fails (its default is 50 s)
	static constexpr int32		DefaultFailTimeoutMs = 50'000;
	int32						FailTimeoutMs = DefaultFailTimeoutMs;
	uint64						TotalBytes = 0;
	uint32						LastKiBps = 0;
	uint32						LastTtfbMs = 0;
};

////////////////////////////////////////////////////////////////////////////////
FEventLoop::FImpl::~FImpl()
{
	for (FActivityNode* Activity : Pending)
	{
		FActivityNode::Destroy(Activity);
	}
	for (FActivityNode* Activity : Activities)
	{
		FetchRelease(*Activity);
		FActivityNode::Destroy(Activity);
	}
}

////////////////////////////////////////////////////////////////////////////////
FTicket FEventLoop::FImpl::Send(FActivityNode* Activity)
{
	FScopeLock _(&Lock);
	uint64 Slot = 0;
	for (;;)
	{
		uint64 FreeSlotsLoad = FreeSlots.load(std::memory_order_relaxed);
		check(FreeSlotsLoad != 0); // like the socket client: no oversubscription (callers keep under MaxActiveTickets)
		Slot = uint64(-int64(FreeSlotsLoad)) & FreeSlotsLoad;
		if (FreeSlots.compare_exchange_weak(FreeSlotsLoad, FreeSlotsLoad - Slot, std::memory_order_relaxed))
		{
			break;
		}
	}
	Activity->Slot = uint32(63 - FMath::CountLeadingZeros64(Slot));
	Activity->Stage = FActivityNode::EStage::Queued;
	Activity->SentCycles = FPlatformTime::Cycles64();
	Pending.Add(Activity);
	return Slot;
}

////////////////////////////////////////////////////////////////////////////////
void FEventLoop::FImpl::CallSink(FActivityNode& Activity)
{
	if (Activity.Sink)
	{
		Activity.Sink(*(const FTicketStatus*)&Activity);
	}
}

////////////////////////////////////////////////////////////////////////////////
void FEventLoop::FImpl::Deliver(FActivityNode& Activity)
{
	ParseResponseHead(Activity);
	Activity.ResponseCycles = FPlatformTime::Cycles64();
	TotalBytes += uint64(FMath::Max<int64>(Activity.ContentLength, 0));
	LastTtfbMs = uint32(FPlatformTime::ToMilliseconds64(Activity.ResponseCycles - Activity.StartCycles));

	// The status and headers; the sink gives a destination for the content
	Activity.Stage = FActivityNode::EStage::Response;
	FIoBuffer* PriorDest = Activity.Dest;
	CallSink(Activity);

	const bool bHasBody = Activity.ContentLength > 0 && !Activity.Method.Equals("HEAD", ESearchCase::IgnoreCase);
	if (!bHasBody)
	{
		return;
	}
	if (Activity.Dest == nullptr || Activity.Dest == PriorDest)
	{
		Activity.Stage = FActivityNode::EStage::Failed;
		Activity.ErrorReason = "User did not provide a destination buffer";
		CallSink(Activity);
		return;
	}

	const FMemoryView Body = Activity.Data.GetView().Mid(uint64(Activity.HeaderBytes));
	FIoBuffer& Dest = *Activity.Dest;
	Activity.DoneCycles = FPlatformTime::Cycles64();
	Activity.Stage = FActivityNode::EStage::Content;
	if (Dest.GetSize() == 0)
	{
		// The whole body, without a copy: a view that keeps the response buffer alive
		Dest = FIoBuffer(Body, Activity.Data);
		CallSink(Activity);
	}
	else if (Dest.GetSize() >= Body.GetSize())
	{
		FMemory::Memcpy(Dest.GetMutableView().GetData(), Body.GetData(), Body.GetSize());
		CallSink(Activity);
	}
	else
	{
		// The destination is smaller than the content: deliver it piecewise, then an empty destination ends it
		const uint64 PieceSize = Dest.GetSize();
		for (uint64 Offset = 0; Offset < Body.GetSize(); Offset += PieceSize)
		{
			const uint64 Size = FMath::Min(PieceSize, Body.GetSize() - Offset);
			FMemory::Memcpy(Dest.GetMutableView().GetData(), (const uint8*)Body.GetData() + Offset, Size);
			FIoBuffer Slice(Dest.GetView().Left(Size), Dest);
			Swap(Dest, Slice);
			CallSink(Activity);
			Swap(Dest, Slice);
		}
		Dest = FIoBuffer();
		CallSink(Activity);
	}
	LastKiBps = (Activity.DoneCycles > Activity.StartCycles)
		? uint32((uint64(Body.GetSize()) * 1000ull / FMath::Max<uint64>(uint64(FPlatformTime::ToMilliseconds64(Activity.DoneCycles - Activity.StartCycles)), 1ull)) >> 10)
		: 0u;
}

////////////////////////////////////////////////////////////////////////////////
bool FEventLoop::FImpl::Advance(FActivityNode& Activity, uint64 CancelMask, uint64 NowCycles)
{
	using EStage = FActivityNode::EStage;

	// Progress (a new phase or more bytes) restarts the fail timeout
	if (Activity.Stage >= EStage::Fetching && Activity.FetchSlot >= 0)
	{
		const Fetch::FSlot& Watched = Fetch::GSlots[Activity.FetchSlot];
		const int32 WatchedPhase = Watched.Phase.load();
		const int64 WatchedBytes = Watched.BytesReceived.load();
		if (WatchedPhase != Activity.LastPhase || WatchedBytes != Activity.LastBytesReceived)
		{
			Activity.LastPhase = WatchedPhase;
			Activity.LastBytesReceived = WatchedBytes;
			Activity.ProgressCycles = NowCycles;
		}
	}

	// Cancelled by the caller, or no progress for the fail timeout: drop the fetch
	const bool bCancelled = (CancelMask & (1ull << Activity.Slot)) != 0;
	const bool bTimedOut = Activity.Stage >= EStage::Fetching
		&& FPlatformTime::ToMilliseconds64(NowCycles - Activity.ProgressCycles) > double(FailTimeoutMs);
	if (bCancelled || bTimedOut)
	{
		FetchRelease(Activity);
		Activity.Stage = bCancelled ? EStage::Cancelled : EStage::Failed;
		Activity.ErrorReason = bCancelled ? "Cancelled" : "Timed out";
		CallSink(Activity);
		return true;
	}

	if (Activity.Stage == EStage::Queued)
	{
		if (Activity.GetHost().Active >= Activity.GetHost().MaxActive)
		{
			return false;
		}
		FetchStart(Activity);
		if (Activity.Stage == EStage::Failed)
		{
			CallSink(Activity);
			return true;
		}
		return false;
	}

	Fetch::FSlot& Slot = Fetch::GSlots[Activity.FetchSlot];
	const int32 Phase = Slot.Phase.load();
	if (Phase == Fetch::PhaseFailed)
	{
		const int32 Error = Slot.Error;
		FetchRelease(Activity);
		Activity.Stage = EStage::Failed;
		Activity.ErrorReason = (Error == Fetch::ErrorNetwork) ? "fetch() failed (network error or refused by CORS)"
			: (Error == Fetch::ErrorAborted) ? "fetch() aborted" : "fetch() could not make the request";
		Activity.ErrorCode = uint32(Error);
		CallSink(Activity);
		return true;
	}
	if (Activity.Stage == EStage::Fetching && Phase == Fetch::PhaseComplete)
	{
		Activity.StatusCode = uint32(Slot.Status);
		Activity.HeaderBytes = Slot.HeaderBytes.load();
		Activity.Data = FIoBuffer(uint64(Activity.HeaderBytes) + uint64(Slot.BodyBytes.load()));
		Activity.Stage = EStage::Copying;
		const int32 Index = Activity.FetchSlot;
		const int32 Generation = Activity.FetchGeneration;
		// The task holds a reference to the buffer, so the copy never lands in freed memory even when the activity is
		// cancelled before the main thread runs it
		const bool bQueued = Fetch::RunOnMainThread([Index, Generation, Buffer = Activity.Data] ()
		{
			IasFetch_Copy(Fetch::Address(&Fetch::GSlots[Index]), Index, Generation, Fetch::Address(Buffer.GetView().GetData()), double(Buffer.GetSize()));
		});
		if (!bQueued)
		{
			FetchRelease(Activity);
			Activity.Data = FIoBuffer();
			Activity.Stage = EStage::Failed;
			Activity.ErrorReason = "Could not copy the response from the browser's main thread";
			CallSink(Activity);
			return true;
		}
		return false;
	}
	if (Activity.Stage == EStage::Copying && Phase == Fetch::PhaseCopied)
	{
		FetchRelease(Activity);
		Deliver(Activity);
		return true;
	}
	return false;
}

////////////////////////////////////////////////////////////////////////////////
uint32 FEventLoop::FImpl::Tick(int32 PollTimeoutMs)
{
	const uint64 StartCycles = FPlatformTime::Cycles64();
	for (;;)
	{
		{
			FScopeLock _(&Lock);
			Activities.Append(Pending);
			Pending.Reset();
		}

		const uint64 CancelMask = Cancels.load(std::memory_order_relaxed);
		const uint64 NowCycles = FPlatformTime::Cycles64();
		uint64 ReturnedSlots = 0;
		for (int32 Index = 0; Index < Activities.Num(); ++Index)
		{
			FActivityNode* Activity = Activities[Index];
			if (Advance(*Activity, CancelMask, NowCycles))
			{
				ReturnedSlots |= 1ull << Activity->Slot;
				// The response buffer may outlive the activity (a destination view keeps it), but no fetch is pending on it now
				FActivityNode::Destroy(Activity);
				Activities.RemoveAt(Index--);
			}
		}

		if (ReturnedSlots != 0)
		{
			FreeSlots.fetch_add(ReturnedSlots, std::memory_order_relaxed);
			Cancels.fetch_and(~ReturnedSlots, std::memory_order_relaxed);
		}

		const uint32 Busy = uint32(Activities.Num());
		bool bHasPending;
		{
			FScopeLock _(&Lock);
			bHasPending = Pending.Num() > 0;
		}
		if (ReturnedSlots != 0 || bHasPending || PollTimeoutMs == 0 || (Busy == 0 && !bHasPending))
		{
			return Busy + uint32(bHasPending);
		}
		if (PollTimeoutMs > 0 && FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - StartCycles) >= double(PollTimeoutMs))
		{
			return Busy;
		}
		// Fetches are running on the main thread: look again shortly
		FPlatformProcess::SleepNoStats(0.002f);
	}
}

////////////////////////////////////////////////////////////////////////////////
void FEventLoop::FImpl::SamplePerf(FLoopPerf& Out) const
{
	FRecvStats::Fill(Out, TotalBytes, LastKiBps, LastTtfbMs);
}



// {{{1 api ....................................................................

FEventLoop::FEventLoop()							{ Impl = new FEventLoop::FImpl(); }
FEventLoop::~FEventLoop()							{ delete Impl; }
void FEventLoop::SamplePerf(FLoopPerf& Out) const	{ Impl->SamplePerf(Out); }
uint32 FEventLoop::Tick(int32 PollTimeoutMs)		{ return Impl->Tick(PollTimeoutMs); }
bool FEventLoop::IsIdle() const						{ return Impl->IsIdle(); }
void FEventLoop::Cancel(FTicket Ticket)				{ Impl->Cancel(Ticket); }
void FEventLoop::Throttle(uint32 KiBPerSec)			{ /* the browser schedules the downloads; there is no receive loop to pace */ }
void FEventLoop::SetFailTimeout(int32 TimeoutMs)	{ Impl->SetFailTimeout(TimeoutMs); }

////////////////////////////////////////////////////////////////////////////////
FRequest FEventLoop::Request(FAnsiStringView Method, FAnsiStringView Url, const FRequestParams* Params)
{
	FFetchUrl Parsed;
	if (!ParseFetchUrl(Url, Parsed))
	{
		return FRequest();
	}

	FActivityNode* Activity = new FActivityNode();
	Activity->Method = FAnsiString(Method);
	Activity->Url = FAnsiString(Url);
	Activity->OwnHost = MakeUnique<FHost>();
	Activity->OwnHost->HostName = FAnsiString(Parsed.HostName);
	Activity->OwnHost->Port = Parsed.Port;
	Activity->OwnHost->MaxActive = 1;

	FRequest Request;
	Request.Ptr = Activity;
	return Request;
}

////////////////////////////////////////////////////////////////////////////////
FRequest FEventLoop::Request(FAnsiStringView Method, FAnsiStringView Path, FConnectionPool& Pool, const FRequestParams* Params)
{
	check(Pool.Ptr != nullptr);
	FActivityNode* Activity = new FActivityNode();
	Activity->Method = FAnsiString(Method);
	Activity->Url = Pool.Ptr->Origin;
	if (!Path.StartsWith("/"))
	{
		Activity->Url.AppendChar('/');
	}
	Activity->Url.Append(Path);
	Activity->Host = Pool.Ptr;

	FRequest Request;
	Request.Ptr = Activity;
	return Request;
}

////////////////////////////////////////////////////////////////////////////////
FTicket FEventLoop::Send(FRequest&& Request, FTicketSink Sink, UPTRINT SinkParam)
{
	FActivityNode* Activity = nullptr;
	Swap(Activity, Request.Ptr);
	check(Activity != nullptr);
	Activity->Sink = MoveTemp(Sink);
	Activity->SinkParam = SinkParam;
	// fetch() follows redirects itself (bAutoRedirect is always on here)
	return Impl->Send(Activity);
}

// }}}

} // namespace UE::IoStore::HTTP
