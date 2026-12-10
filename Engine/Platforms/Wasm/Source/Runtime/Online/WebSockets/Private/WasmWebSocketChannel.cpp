// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmWebSocketChannel.h"

#include "Async/UniqueLock.h"
#include "Containers/Map.h"
#include "Containers/StringConv.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"

#include <emscripten/em_js.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

#if !defined(__EMSCRIPTEN_PTHREADS__)
#error "Wasm WebSockets proxy work to the browser main thread and need a -pthread build"
#endif

// The JavaScript side, on the browser main thread. Each socket lives in Module.ueWasmWebSockets.Sockets[Id]; its handlers copy
// every event into wasm memory through the UEWebSockets_* exports below. Addresses cross as doubles, as in the rest of the
// platform, so the same code serves wasm32 and wasm64. A handler that runs after the runtime has exited or aborted calls
// nothing in wasm. Nothing here logs a URL or a payload.

/** Opens socket Id; a socket that ends before it opened is an Error event, never Closed */
EM_JS(void, UEWebSockets_JsOpen, (int Id, double Url, double Protocols, int MaxReceiveBytes), {
	var Api = Module["ueWasmWebSockets"] || (Module["ueWasmWebSockets"] = { Sockets: {} });
	var Alive = function() { return !(typeof ABORT !== "undefined" && ABORT) && !(typeof runtimeExited !== "undefined" && runtimeExited); };
	var Encoder = new TextEncoder();
	// The UTF-8 size of Text without encoding it (a lone surrogate encodes as U+FFFD, 3 bytes)
	var Utf8Size = function(Text) {
		var Size = 0;
		for (var Index = 0; Index < Text.length; ++Index) {
			var Unit = Text.charCodeAt(Index);
			if (Unit < 0x80) { Size += 1; }
			else if (Unit < 0x800) { Size += 2; }
			else if (Unit >= 0xD800 && Unit <= 0xDBFF && Index + 1 < Text.length && (Text.charCodeAt(Index + 1) & 0xFC00) === 0xDC00) { Size += 4; ++Index; }
			else { Size += 3; }
		}
		return Size;
	};
	var Entry = { Ws: null, Opened: false, Aborted: false, Done: false, Timer: 0 };
	Api.Sockets[Id] = Entry;
	var Post = function(Kind, Bytes, Code, bClean) {
		if (!Alive()) { return false; }
		var Size = Bytes ? Bytes.length : 0;
		var At = _UEWebSockets_BeginEvent(Id, Kind, Size, Code, bClean ? 1 : 0);
		if (At < 0) { return false; }
		if (Size > 0) { HEAPU8.set(Bytes, At); }
		_UEWebSockets_CommitEvent(Id);
		return true;
	};
	// The engine refused an event (the socket was released, or a limit was hit): no more events from this socket
	var Stop = function() {
		Entry.Done = true;
		if (Entry.Timer) { clearTimeout(Entry.Timer); Entry.Timer = 0; }
		if (Entry.Ws && Entry.Ws.readyState < 2) { try { Entry.Ws.close(1000); } catch (Ignored) {} }
	};
	var UrlText = UTF8ToString(Url);
	var ProtocolText = UTF8ToString(Protocols);
	var Ws;
	try {
		Ws = ProtocolText ? new WebSocket(UrlText, ProtocolText.split(",")) : new WebSocket(UrlText);
	} catch (Failure) {
		Entry.Done = true;
		delete Api.Sockets[Id];
		Post(4, Encoder.encode("Invalid URL or subprotocols, or refused by the page (" + ((Failure && Failure.name) || "error") + ")"), 1006, false);
		return;
	}
	Entry.Ws = Ws;
	Ws.binaryType = "arraybuffer";
	Ws.onopen = function() {
		if (Entry.Done) { return; }
		Entry.Opened = true;
		if (!Post(1, Encoder.encode(Ws.protocol || ""), 0, false)) { Stop(); }
	};
	Ws.onmessage = function(Event) {
		if (Entry.Done) { return; }
		var bText = typeof Event.data === "string";
		// UTF-8 is never shorter than UTF-16, nor more than 3 bytes per UTF-16 unit: only a text between the two is measured
		var Size = bText ? Event.data.length : Event.data.byteLength;
		if (bText && Size <= MaxReceiveBytes && Size * 3 > MaxReceiveBytes) { Size = Utf8Size(Event.data); }
		var Bytes = null;
		if (Size <= MaxReceiveBytes) { Bytes = bText ? Encoder.encode(Event.data) : new Uint8Array(Event.data); }
		if (Bytes === null) {
			// The engine refuses the size, and fails the connection for the limit it is over
			if (Alive()) { _UEWebSockets_BeginEvent(Id, bText ? 2 : 3, Math.min(Size, 2147483647), 0, 0); }
			Stop();
			return;
		}
		if (!Post(bText ? 2 : 3, Bytes, 0, false)) { Stop(); }
	};
	// Every error is followed by close, which reports it
	Ws.onerror = function() {};
	Ws.onclose = function(Event) {
		if (Entry.Timer) { clearTimeout(Entry.Timer); Entry.Timer = 0; }
		if (Api.Sockets[Id] === Entry) { delete Api.Sockets[Id]; }
		if (Entry.Done) { return; }
		Entry.Done = true;
		if (Entry.Opened) {
			Post(5, Encoder.encode(Event.reason || ""), Event.code, Event.wasClean);
		} else {
			Post(4, Encoder.encode(Entry.Aborted ? "Closed before the connection opened" : ("Connection failed (close code " + Event.code + ")")), Event.code, false);
		}
	};
});

/** Socket Id's readyState (0 connecting, 1 open, 2 closing, 3 closed); -1 when there is none */
EM_JS(int, UEWebSockets_JsState, (int Id), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	return Entry && Entry.Ws ? Entry.Ws.readyState : -1;
});

/** Bytes the browser has accepted for socket Id and not yet sent */
EM_JS(double, UEWebSockets_JsBuffered, (int Id), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	return Entry && Entry.Ws ? Entry.Ws.bufferedAmount : 0;
});

/** Sends Size bytes at Data as one text (UTF-8) or binary message; 0 when the browser refused it */
EM_JS(int, UEWebSockets_JsSend, (int Id, double Data, int Size, int bBinary), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	if (!Entry || !Entry.Ws || Entry.Ws.readyState !== 1) { return 0; }
	// A copy: the browser takes no view of shared memory (send() and TextDecoder refuse one)
	var Bytes = HEAPU8.slice(Data, Data + Size);
	try {
		// ignoreBOM keeps a leading U+FEFF, which is part of the message; fatal refuses text that is not UTF-8 instead of
		// sending U+FFFD in its place
		Entry.Ws.send(bBinary ? Bytes : (Api.SendDecoder || (Api.SendDecoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }))).decode(Bytes));
		return 1;
	} catch (Failure) {
		return 0;
	}
});

/** Starts socket Id's closing handshake with ReasonSize bytes of UTF-8 reason, or aborts it while it connects */
EM_JS(void, UEWebSockets_JsClose, (int Id, int Code, double Reason, int ReasonSize), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	if (!Entry || !Entry.Ws) { return; }
	if (Entry.Ws.readyState === 0) { Entry.Aborted = true; }
	try {
		// Decoded by its size, keeping a leading U+FEFF; unlike a message, a reason that is not UTF-8 is still sent (with U+FFFD)
		var ReasonText = (Api.Decoder || (Api.Decoder = new TextDecoder("utf-8", { ignoreBOM: true }))).decode(HEAPU8.slice(Reason, Reason + ReasonSize));
		Entry.Ws.close(Code, ReasonText);
	} catch (Failure) {
		try { Entry.Ws.close(); } catch (Ignored) {}
	}
});

/** Drains socket Id again after DelayMs (the browser's buffer was full) */
EM_JS(void, UEWebSockets_JsRetryDrain, (int Id, int DelayMs), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	if (!Entry || Entry.Timer) { return; }
	Entry.Timer = setTimeout(function() {
		Entry.Timer = 0;
		if (!Entry.Done && !(typeof ABORT !== "undefined" && ABORT) && !(typeof runtimeExited !== "undefined" && runtimeExited)) { _UEWebSockets_Drain(Id); }
	}, DelayMs);
});

/** Forgets socket Id: detaches its handlers, closes it if needed, and reports once the browser has closed it */
EM_JS(void, UEWebSockets_JsRelease, (int Id), {
	var Api = Module["ueWasmWebSockets"];
	var Entry = Api && Api.Sockets[Id];
	var Finish = function() {
		if (!(typeof ABORT !== "undefined" && ABORT) && !(typeof runtimeExited !== "undefined" && runtimeExited)) { _UEWebSockets_Released(Id); }
	};
	if (!Entry) { Finish(); return; }
	delete Api.Sockets[Id];
	Entry.Done = true;
	if (Entry.Timer) { clearTimeout(Entry.Timer); Entry.Timer = 0; }
	if (!Entry.Ws || Entry.Ws.readyState === 3) { Finish(); return; }
	Entry.Ws.onopen = null;
	Entry.Ws.onmessage = null;
	// Node reports an aborted connecting socket as an error: a handler keeps it from being thrown
	Entry.Ws.onerror = function() {};
	Entry.Ws.onclose = Finish;
	if (Entry.Ws.readyState < 2) {
		try { Entry.Ws.close(1000, "released"); } catch (Ignored) {}
	}
});

namespace UE::WasmWebSockets::Private
{
	namespace
	{
		using FChannelPtr = TSharedPtr<FChannel, ESPMode::ThreadSafe>;

		constexpr int32 RetryDrainMs = 5;

		UE::FMutex GLimitsLock;
		FLimits GLimits;

		/** Browser WebSockets admitted and not yet closed by the browser after their release */
		std::atomic<int32> GAdmittedSockets{0};

		/** Main thread only: every opened channel until the browser has closed its socket after the release */
		TMap<int32, FChannelPtr>& Registry()
		{
			static TMap<int32, FChannelPtr> Channels;
			return Channels;
		}

		bool TryReserve(std::atomic<int32>& Counter, int32 Amount, int32 Limit)
		{
			int32 Value = Counter.load();
			while (Value <= Limit - Amount)
			{
				if (Counter.compare_exchange_weak(Value, Value + Amount))
				{
					return true;
				}
			}
			return false;
		}

		TArray<ANSICHAR> ToUtf8(const FString& Text)
		{
			FTCHARToUTF8 Converted(*Text, Text.Len());
			TArray<ANSICHAR> Result;
			Result.Reserve(Converted.Length() + 1);
			Result.Append(Converted.Get(), Converted.Length());
			Result.Add('\0');
			return Result;
		}

		double AddressOf(const void* Pointer)
		{
			return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
		}
	}

	FLimits GetLimits()
	{
		UE::TUniqueLock Lock(GLimitsLock);
		return GLimits;
	}

	void SetLimits(const FLimits& InLimits)
	{
		UE::TUniqueLock Lock(GLimitsLock);
		GLimits = InLimits;
	}

	const TCHAR* LexToString(EFailure Failure)
	{
		switch (Failure)
		{
		case EFailure::None:					return TEXT("None");
		case EFailure::MessageTooLarge:			return TEXT("a message is over [WebSockets.Wasm] MaxMessageBytes");
		case EFailure::ReceiveQueueFull:		return TEXT("received messages are over [WebSockets.Wasm] MaxQueuedMessages or MaxQueuedBytes");
		case EFailure::SendQueueFull:			return TEXT("queued sends are over [WebSockets.Wasm] MaxQueuedMessages or MaxQueuedBytes");
		case EFailure::TooManySockets:			return TEXT("[WebSockets.Wasm] MaxSockets WebSockets are open");
		case EFailure::MainThreadUnreachable:	return TEXT("the browser main thread is not reachable");
		case EFailure::SendRefused:				return TEXT("the browser refused a send");
		case EFailure::InvalidUrl:				return TEXT("Invalid URL");
		}
		return TEXT("Unknown");
	}

	FChannel::FChannel(int32 InId)
		: Id(InId)
		, Limits(GetLimits())
	{
	}

	FChannel::~FChannel()
	{
		// Normally ended on the main thread once the browser closed the socket; here only when the runtime is going away
		EndAdmission();
	}

	bool FChannel::TryAdmit()
	{
		if (!TryReserve(GAdmittedSockets, 1, Limits.MaxSockets))
		{
			return false;
		}
		bAdmitted.store(true);
		return true;
	}

	void FChannel::EndAdmission()
	{
		if (bAdmitted.exchange(false))
		{
			GAdmittedSockets.fetch_sub(1);
		}
	}

	bool FChannel::RunOnMainThread(TUniqueFunction<void()>&& Task)
	{
		using FTask = TUniqueFunction<void()>;
		FTask* HeapTask = new FTask(MoveTemp(Task));
		const int Queued = emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
		{
			FTask* Run = static_cast<FTask*>(Arg);
			(*Run)();
			delete Run;
		}, HeapTask);
		if (!Queued)
		{
			delete HeapTask;
			Fail(EFailure::MainThreadUnreachable);
			return false;
		}
		return true;
	}

	void FChannel::Fail(EFailure InFailure)
	{
		int32 Expected = static_cast<int32>(EFailure::None);
		Failure.compare_exchange_strong(Expected, static_cast<int32>(InFailure));
	}

	void FChannel::Open(TArray<ANSICHAR>&& InUrlUtf8, const TArray<FString>& Protocols)
	{
		if (!TryAdmit())
		{
			Fail(EFailure::TooManySockets);
			return;
		}
		if (!RunOnMainThread([Channel = AsShared(), UrlUtf8 = MoveTemp(InUrlUtf8), ProtocolsUtf8 = ToUtf8(FString::Join(Protocols, TEXT(",")))]()
			{
				Channel->OpenOnMainThread(UrlUtf8, ProtocolsUtf8);
			}))
		{
			EndAdmission();
		}
	}

	bool FChannel::Send(const uint8* Data, int32 Size, bool bBinary)
	{
		UE::TUniqueLock Lock(SendLock);
		if (bCloseCalled || bReleased.load() || GetFailure() != EFailure::None)
		{
			return false;
		}
		if (Size > Limits.MaxMessageBytes)
		{
			Fail(EFailure::MessageTooLarge);
			return false;
		}
		if (!TryReserve(OutgoingMessages, 1, Limits.MaxQueuedMessages))
		{
			Fail(EFailure::SendQueueFull);
			return false;
		}
		if (!TryReserve(OutgoingBytes, Size, Limits.MaxQueuedBytes))
		{
			OutgoingMessages.fetch_sub(1);
			Fail(EFailure::SendQueueFull);
			return false;
		}
		TUniquePtr<FOutMessage> Message = MakeUnique<FOutMessage>();
		Message->Data.Append(Data, Size);
		Message->bBinary = bBinary;
		Outgoing.Enqueue(MoveTemp(Message));
		if (!bDrainQueued.exchange(true))
		{
			return RunOnMainThread([Channel = AsShared()]()
			{
				Channel->DrainOnMainThread();
			});
		}
		return true;
	}

	void FChannel::Close(int32 Code, const FString& Reason)
	{
		const int32 BrowserCode = IsBrowserCloseCode(Code) ? Code : 1000;
		TArray<ANSICHAR> ReasonUtf8 = ToUtf8(Reason);
		if (ReasonUtf8.Num() - 1 > MaxCloseReasonBytes)
		{
			// Cut at a character boundary: the browser refuses a reason that is not valid UTF-8
			int32 Cut = MaxCloseReasonBytes;
			while (Cut > 0 && (static_cast<uint8>(ReasonUtf8[Cut]) & 0xC0) == 0x80)
			{
				--Cut;
			}
			ReasonUtf8.SetNum(Cut);
			ReasonUtf8.Add('\0');
		}
		{
			UE::TUniqueLock Lock(SendLock);
			bCloseCalled = true;
		}
		RunOnMainThread([Channel = AsShared(), BrowserCode, ReasonUtf8 = MoveTemp(ReasonUtf8)]() mutable
		{
			Channel->CloseOnMainThread(BrowserCode, MoveTemp(ReasonUtf8));
		});
	}

	void FChannel::Release()
	{
		if (bReleased.exchange(true))
		{
			return;
		}
		if (!RunOnMainThread([Channel = AsShared()]()
			{
				Channel->ReleaseOnMainThread();
			}))
		{
			EndAdmission();
		}
	}

	bool FChannel::PopEvent(TUniquePtr<FChannelEvent>& OutEvent)
	{
		if (!Incoming.Dequeue(OutEvent))
		{
			return false;
		}
		if (OutEvent->Kind == EEventKind::Text || OutEvent->Kind == EEventKind::Binary)
		{
			IncomingMessages.fetch_sub(1);
			IncomingBytes.fetch_sub(OutEvent->Data.Num());
		}
		return true;
	}

	void FChannel::OpenOnMainThread(const TArray<ANSICHAR>& UrlUtf8, const TArray<ANSICHAR>& ProtocolsUtf8)
	{
		// A failure latched while connecting (a send over a limit) ends the connection, so the browser never opens one
		if (bReleased.load() || GetFailure() != EFailure::None)
		{
			EndAdmission();
			return;
		}
		bOpenedOnMainThread = true;
		Registry().Add(Id, AsShared());
		if (bCloseRequested)
		{
			PostLocalEventOnMainThread(EEventKind::Error, 1006, TEXT("Closed before the connection opened"));
			return;
		}
		// A received message over MaxQueuedBytes is refused too, so it is not encoded first
		UEWebSockets_JsOpen(Id, AddressOf(UrlUtf8.GetData()), AddressOf(ProtocolsUtf8.GetData()), FMath::Min(Limits.MaxMessageBytes, Limits.MaxQueuedBytes));
	}

	void FChannel::CloseOnMainThread(int32 Code, TArray<ANSICHAR>&& ReasonUtf8)
	{
		if (bCloseRequested)
		{
			return;
		}
		bCloseRequested = true;
		CloseCode = Code;
		CloseReason = MoveTemp(ReasonUtf8);
		const int32 State = UEWebSockets_JsState(Id);
		if (State == 0)
		{
			// Still connecting: its queued messages could never go out
			bCloseSent = true;
			UEWebSockets_JsClose(Id, CloseCode, AddressOf(CloseReason.GetData()), CloseReason.Num() - 1);
		}
		else if (State == 1)
		{
			DrainOnMainThread();
		}
	}

	void FChannel::ReleaseOnMainThread()
	{
		if (!bOpenedOnMainThread)
		{
			EndAdmission();
			return;
		}
		UEWebSockets_JsRelease(Id);
	}

	void FChannel::FinishReleaseOnMainThread()
	{
		EndAdmission();
		// Last: the registry may hold the last reference
		Registry().Remove(Id);
	}

	void FChannel::DrainOnMainThread()
	{
		// Cleared before the queue is read, so a message queued from here on queues another drain
		bDrainQueued.store(false);
		if (bReleased.load() || GetFailure() != EFailure::None || UEWebSockets_JsState(Id) != 1)
		{
			// Connecting: the open event drains. Closing, closed or released: the messages go with the channel
			return;
		}
		while (TUniquePtr<FOutMessage>* Message = Outgoing.Peek())
		{
			const int32 Size = (*Message)->Data.Num();
			const double Buffered = UEWebSockets_JsBuffered(Id);
			// A message larger than MaxBufferedBytes still goes out once the browser's buffer is empty
			if (Buffered > 0.0 && Buffered + Size > Limits.MaxBufferedBytes)
			{
				UEWebSockets_JsRetryDrain(Id, RetryDrainMs);
				return;
			}
			if (!UEWebSockets_JsSend(Id, AddressOf((*Message)->Data.GetData()), Size, (*Message)->bBinary ? 1 : 0))
			{
				Fail(EFailure::SendRefused);
				return;
			}
			Outgoing.Pop();
			OutgoingMessages.fetch_sub(1);
			OutgoingBytes.fetch_sub(Size);
		}
		if (bCloseRequested && !bCloseSent)
		{
			bCloseSent = true;
			UEWebSockets_JsClose(Id, CloseCode, AddressOf(CloseReason.GetData()), CloseReason.Num() - 1);
		}
	}

	bool FChannel::BeginEventOnMainThread(EEventKind Kind, int32 Size, int32 Code, bool bWasClean, uint8*& OutData)
	{
		OutData = nullptr;
		if (bReleased.load() || GetFailure() != EFailure::None || PendingEvent.IsValid() || Size < 0)
		{
			return false;
		}
		// Only messages count against the queue bounds: open and the terminal event come once per connection
		if (Kind == EEventKind::Text || Kind == EEventKind::Binary)
		{
			if (Size > Limits.MaxMessageBytes)
			{
				Fail(EFailure::MessageTooLarge);
				return false;
			}
			if (IncomingMessages.load() >= Limits.MaxQueuedMessages || IncomingBytes.load() > Limits.MaxQueuedBytes - Size)
			{
				Fail(EFailure::ReceiveQueueFull);
				return false;
			}
		}
		PendingEvent = MakeUnique<FChannelEvent>();
		PendingEvent->Kind = Kind;
		PendingEvent->Code = Code;
		PendingEvent->bWasClean = bWasClean;
		PendingEvent->Data.SetNumUninitialized(Size);
		OutData = Size > 0 ? PendingEvent->Data.GetData() : nullptr;
		return true;
	}

	void FChannel::CommitEventOnMainThread()
	{
		if (!PendingEvent.IsValid())
		{
			return;
		}
		if (PendingEvent->Kind == EEventKind::Text || PendingEvent->Kind == EEventKind::Binary)
		{
			IncomingMessages.fetch_add(1);
			IncomingBytes.fetch_add(PendingEvent->Data.Num());
		}
		else if (PendingEvent->Kind == EEventKind::Error || PendingEvent->Kind == EEventKind::Closed)
		{
			// The browser has no socket for this channel any more. Ended before the event is queued, so a Connect from
			// OnClosed or OnConnectionError is not refused for MaxSockets
			EndAdmission();
		}
		Incoming.Enqueue(MoveTemp(PendingEvent));
	}

	void FChannel::PostLocalEventOnMainThread(EEventKind Kind, int32 Code, const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text, Text.Len());
		uint8* Data = nullptr;
		if (BeginEventOnMainThread(Kind, Utf8.Length(), Code, false, Data))
		{
			if (Data)
			{
				FMemory::Memcpy(Data, Utf8.Get(), Utf8.Length());
			}
			CommitEventOnMainThread();
		}
	}
}

using UE::WasmWebSockets::Private::EEventKind;
using UE::WasmWebSockets::Private::FChannel;

/** Main thread (the JavaScript handlers): starts event Kind of socket Id. The address of its Size bytes (0 when Size is 0), or -1 when refused */
extern "C" EMSCRIPTEN_KEEPALIVE double UEWebSockets_BeginEvent(int32 Id, int32 Kind, int32 Size, int32 Code, int32 bWasClean)
{
	TSharedPtr<FChannel, ESPMode::ThreadSafe> Channel = UE::WasmWebSockets::Private::Registry().FindRef(Id);
	uint8* Data = nullptr;
	if (!Channel.IsValid() || !Channel->BeginEventOnMainThread(static_cast<EEventKind>(Kind), Size, Code, bWasClean != 0, Data))
	{
		return -1.0;
	}
	return UE::WasmWebSockets::Private::AddressOf(Data);
}

/** Main thread (the JavaScript handlers): publishes the event begun last. The open drains the messages queued meanwhile */
extern "C" EMSCRIPTEN_KEEPALIVE void UEWebSockets_CommitEvent(int32 Id)
{
	TSharedPtr<FChannel, ESPMode::ThreadSafe> Channel = UE::WasmWebSockets::Private::Registry().FindRef(Id);
	if (!Channel.IsValid())
	{
		return;
	}
	Channel->CommitEventOnMainThread();
	if (UEWebSockets_JsState(Id) == 1)
	{
		Channel->DrainOnMainThread();
	}
}

/** Main thread (the JavaScript retry timer): drains socket Id again */
extern "C" EMSCRIPTEN_KEEPALIVE void UEWebSockets_Drain(int32 Id)
{
	if (TSharedPtr<FChannel, ESPMode::ThreadSafe> Channel = UE::WasmWebSockets::Private::Registry().FindRef(Id))
	{
		Channel->DrainOnMainThread();
	}
}

/** Main thread (the JavaScript side): the browser has closed released socket Id */
extern "C" EMSCRIPTEN_KEEPALIVE void UEWebSockets_Released(int32 Id)
{
	if (TSharedPtr<FChannel, ESPMode::ThreadSafe> Channel = UE::WasmWebSockets::Private::Registry().FindRef(Id))
	{
		Channel->FinishReleaseOnMainThread();
	}
}
