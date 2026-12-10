// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9: TraceLog's platform layer for the web. A browser opens no TCP sockets, so a trace connection (-tracehost=, the
// Trace.Send command) is a WebSocket to the WebSocket relay (Engine/Platforms/Wasm/Build/Tools/web/ws_relay.py, started
// with --tcp-port), which opens the TCP connection to the trace server: ws://<relay>/tcp?to=<ipv4>:<port>. The relay is
// -WebRelay=[ws://|wss://]host:port, as for the datagram sockets, else the page's host on port 8889 (wss:// on an https page).
//
// A browser can only use WebSockets on its main thread, and the trace worker (a pthread) never returns to its event loop,
// so, as the datagram sockets do, the worker hands each write to the main thread (emscripten_proxy_async, never waiting).
// The main thread queues the bytes until the socket is open and sends them while the socket's buffer has room. The worker
// waits only while too much is still queued, since a gap breaks the stream, and never without bound: when the queue makes
// no progress for StallSeconds (a relay or server that stopped reading, a main thread that is not running) or the page is
// closing, the connection is marked dead and the write fails, so the trace writer closes the connection instead of hanging
// the engine's exit. -tracefile= writes a file on the web file system. Listening (the trace control channel) is not possible
// in a browser; the target builds with UE_TRACE_ALLOW_TCP_CONTROL=0, and the listen functions below fail.

#include "Trace/Config.h"

#if TRACE_PRIVATE_MINIMAL_ENABLED && PLATFORM_WASM

#include <atomic>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <emscripten/em_js.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

namespace UE::Trace::Private::Wasm
{
	/** Shared with the main thread's JS: [0] status (0 connecting, 1 open, 2 failed or closed), [1] bytes queued, not yet sent */
	struct FSocketState
	{
		std::atomic<int32> Status;
		std::atomic<int32> Queued;
	};

	enum : int32 { StatusConnecting = 0, StatusOpen = 1, StatusDead = 2 };

	/** Socket handles carry this bit; file handles are a file descriptor plus one, far below it */
	static constexpr UPTRINT SocketTag = UPTRINT(1) << 30;
	/** Open sockets at once (a trace has one) */
	static constexpr uint32 MaxSockets = 64;
	/** The worker waits while more than this is queued on the main thread */
	static constexpr int32 MaxQueued = 8 << 20;
	/** A write that has waited this long without the queue shrinking gives up and marks the connection dead */
	static constexpr double StallSeconds = 5.0;

	static std::atomic<FSocketState*> GSockets[MaxSockets];
	static std::atomic<uint32> GNextSocket{0};
	/** Set by the main thread when the page is being closed (pagehide): writes stop waiting at once */
	static std::atomic<int32> GPageClosing{0};

	static bool IsSocket(UPTRINT Handle)
	{
		return (Handle & SocketTag) != 0;
	}

	/** False when the call could not be queued (the caller still owns Arg) */
	static bool RunOnMainThread(void (*Function)(void*), void* Arg)
	{
		return emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Function, Arg) != 0;
	}
}

/** Main thread: opens socket Id's WebSocket to the relay, which connects it to Host:Port over TCP */
EM_JS(void, WasmTrace_Open, (int Id, double State, double HostText, int Port, double PageClosing), {
	var Sockets = Module["ueTrace"] = Module["ueTrace"] || {};
	if (!Module["ueTraceHide"] && typeof addEventListener === "function") {
		// A closing page runs no more main-thread work: tell waiting writes to give up instead of stalling the exit
		Module["ueTraceHide"] = true;
		addEventListener("pagehide", function() { Atomics.store(new Int32Array(HEAP8.buffer, PageClosing, 1), 0, 1); });
	}
	var Relay = "";
	var Args = Module["arguments"] || [];
	for (var I = 0; I < Args.length; ++I) {
		var Arg = String(Args[I]);
		if (Arg.toLowerCase().indexOf("-webrelay=") === 0) { Relay = Arg.substring(10); }
	}
	var Scheme = location.protocol === "https:" ? "wss://" : "ws://";
	if (!Relay) {
		Relay = Scheme + location.hostname + ":8889";
	} else if (Relay.indexOf("://") < 0) {
		Relay = Scheme + Relay;
	}
	var Host = UTF8ToString(HostText);
	if (Host === "localhost") { Host = "127.0.0.1"; }
	var S = { State: State, Pending: [], Closing: false, Ws: null, Timer: 0, Sent: 0 };
	Sockets[Id] = S;
	var Url = Relay + "/tcp?to=" + Host + ":" + Port;
	try {
		S.Ws = new WebSocket(Url);
	} catch (Error) {
		console.log("WEB TRACE could not open " + Url + ": " + Error);
		Atomics.store(new Int32Array(HEAP8.buffer, State, 2), 0, 2);
		S.State = 0;
		delete Sockets[Id];
		return;
	}
	S.Ws.binaryType = "arraybuffer";
	S.Ws.onopen = function() {
		console.log("WEB TRACE connected to " + Host + ":" + Port + " through " + Relay);
		if (S.State) { Atomics.compareExchange(new Int32Array(HEAP8.buffer, S.State, 2), 0, 0, 1); }
		Module["ueTracePump"](Id);
	};
	S.Ws.onerror = function() { console.log("WEB TRACE relay error for " + Url); };
	S.Ws.onclose = function(Event) {
		console.log("WEB TRACE closed (code " + Event.code + ", " + S.Sent + " bytes sent)");
		if (S.State) { Atomics.store(new Int32Array(HEAP8.buffer, S.State, 2), 0, 2); }
		if (S.Timer) { clearTimeout(S.Timer); S.Timer = 0; }
		S.Pending = [];
		delete Sockets[Id];
	};
	if (!Module["ueTracePump"]) {
		// Sends what is queued while the WebSocket's own buffer has room, then closes a socket that was asked to close
		Module["ueTracePump"] = function(PumpId) {
			var P = Module["ueTrace"][PumpId];
			if (!P) { return; }
			P.Timer = 0;
			if (!P.Ws || P.Ws.readyState !== 1) { return; }
			while (P.Pending.length && P.Ws.bufferedAmount < (4 << 20)) {
				var Chunk = P.Pending.shift();
				try {
					P.Ws.send(Chunk);
				} catch (Error) {
					console.log("WEB TRACE send failed: " + Error);
					if (P.State) { Atomics.store(new Int32Array(HEAP8.buffer, P.State, 2), 0, 2); }
					P.Pending = [];
					P.Ws.close();
					return;
				}
				P.Sent += Chunk.length;
				if (P.State) { Atomics.sub(new Int32Array(HEAP8.buffer, P.State, 2), 1, Chunk.length); }
			}
			if (P.Pending.length) {
				P.Timer = setTimeout(function() { Module["ueTracePump"](PumpId); }, 2);
			} else if (P.Closing) {
				P.Ws.close();
			}
		};
	}
});

/** Main thread: queues Size bytes for socket Id in chunks the relay takes in one frame */
EM_JS(void, WasmTrace_Send, (int Id, double Data, int Size), {
	var S = Module["ueTrace"] && Module["ueTrace"][Id];
	if (!S || S.Closing) {
		return;  // gone: the worker sees the dead status (or its stall limit) and stops
	}
	for (var Offset = 0; Offset < Size; Offset += 60000) {
		var End = Math.min(Size, Offset + 60000);
		S.Pending.push(HEAPU8.slice(Data + Offset, Data + End));
	}
	if (!S.Timer) { Module["ueTracePump"](Id); }
});

/** Main thread: socket Id closes once its queue is sent; the state block is not touched afterwards */
EM_JS(void, WasmTrace_Close, (int Id), {
	var S = Module["ueTrace"] && Module["ueTrace"][Id];
	if (!S) {
		return;
	}
	S.State = 0;
	S.Closing = true;
	if (!S.Ws || S.Ws.readyState > 1) {
		delete Module["ueTrace"][Id];
	} else if (S.Ws.readyState === 1 && !S.Timer) {
		Module["ueTracePump"](Id);
	}
});

namespace UE {
namespace Trace {
namespace Private {

////////////////////////////////////////////////////////////////////////////////
UPTRINT ThreadCreate(const ANSICHAR* Name, void (*Entry)())
{
	void* (*PthreadThunk)(void*) = [] (void* Param) -> void* {
		typedef void (*EntryType)(void);
		(EntryType(Param))();
		return nullptr;
	};

	pthread_t ThreadHandle;
	if (pthread_create(&ThreadHandle, nullptr, PthreadThunk, reinterpret_cast<void*>(Entry)) != 0)
	{
		return 0;
	}
	return static_cast<UPTRINT>(ThreadHandle);
}

////////////////////////////////////////////////////////////////////////////////
void ThreadSleep(uint32 Milliseconds)
{
	usleep(Milliseconds * 1000U);
}

////////////////////////////////////////////////////////////////////////////////
void ThreadJoin(UPTRINT Handle)
{
	pthread_join(static_cast<pthread_t>(Handle), nullptr);
}

////////////////////////////////////////////////////////////////////////////////
void ThreadDestroy(UPTRINT Handle)
{
	// no-op
}

////////////////////////////////////////////////////////////////////////////////
uint64 TimeGetFrequency()
{
	// Microseconds, as FPlatformTime::Cycles64() on this platform
	return 1000000ull;
}

////////////////////////////////////////////////////////////////////////////////
TRACELOG_API uint64 TimeGetTimestamp()
{
	// Must stay in sync with FPlatformTime::Cycles64() (WasmPlatformTime.h) or the timeline breaks
	return static_cast<uint64>(emscripten_get_now() * 1000.0);
}

////////////////////////////////////////////////////////////////////////////////
int TcpSocketNative(UPTRINT Socket)
{
	return -1;
}

////////////////////////////////////////////////////////////////////////////////
bool TcpSocketSetNonBlocking(UPTRINT Socket, bool bNonBlocking)
{
	return Wasm::IsSocket(Socket);
}

////////////////////////////////////////////////////////////////////////////////
UPTRINT TcpSocketConnect(const ANSICHAR* Host, uint16 Port)
{
	using namespace Wasm;

	// Ids are never reused (the main thread may still be sending a closed socket's queue); the slot is Id % MaxSockets
	const uint32 Id = GNextSocket.fetch_add(1) % uint32(SocketTag);
	FSocketState* State = static_cast<FSocketState*>(aligned_alloc(8, sizeof(FSocketState)));
	char* HostCopy = strdup(Host ? Host : "127.0.0.1");
	if (State == nullptr || HostCopy == nullptr)
	{
		free(State);
		free(HostCopy);
		errno = ENOMEM;
		return 0;
	}
	State->Status.store(StatusConnecting, std::memory_order_relaxed);
	State->Queued.store(0, std::memory_order_relaxed);

	FSocketState* Expected = nullptr;
	if (!GSockets[Id % MaxSockets].compare_exchange_strong(Expected, State))
	{
		free(State);
		free(HostCopy);
		errno = EMFILE;
		return 0;
	}

	struct FOpen { uint32 Id; FSocketState* State; char* Host; uint16 Port; };
	FOpen* Open = new FOpen{ Id, State, HostCopy, Port };
	const bool bQueued = RunOnMainThread([](void* Arg)
	{
		FOpen* Open = static_cast<FOpen*>(Arg);
		WasmTrace_Open(int(Open->Id), double(UPTRINT(Open->State)), double(UPTRINT(Open->Host)), int(Open->Port),
			double(UPTRINT(&GPageClosing)));
		free(Open->Host);
		delete Open;
	}, Open);
	if (!bQueued)
	{
		// Nothing on the main thread knows this socket: undo it here
		GSockets[Id % MaxSockets].store(nullptr);
		free(Open->Host);
		delete Open;
		free(State);
		errno = EAGAIN;
		return 0;
	}

	// The connection opens asynchronously: writes queue until it does, and fail once it has failed or closed
	return SocketTag | UPTRINT(Id);
}

////////////////////////////////////////////////////////////////////////////////
UPTRINT TcpSocketListen(uint16 Port)
{
	errno = EOPNOTSUPP;
	return 0;
}

////////////////////////////////////////////////////////////////////////////////
int32 TcpSocketAccept(UPTRINT Socket, UPTRINT& Out, bool bAsNonBlocking /* = false */)
{
	return -1;
}

////////////////////////////////////////////////////////////////////////////////
bool TcpSocketHasData(UPTRINT Socket)
{
	return false;
}

////////////////////////////////////////////////////////////////////////////////
bool TcpSocketPeerName(UPTRINT Socket, char* Name, uint32 NameSize)
{
	return false;
}

////////////////////////////////////////////////////////////////////////////////
bool IoWrite(UPTRINT Handle, const void* Data, uint32 Size)
{
	using namespace Wasm;

	if (!IsSocket(Handle))
	{
		// A file: write all of it (write() may write less, or be interrupted)
		const int Inner = int(Handle) - 1;
		const uint8* Cursor = static_cast<const uint8*>(Data);
		uint32 Left = Size;
		while (Left > 0)
		{
			const ssize_t Written = write(Inner, Cursor, Left);
			if (Written < 0 && errno == EINTR)
			{
				continue;
			}
			if (Written <= 0)
			{
				return false;
			}
			Cursor += Written;
			Left -= uint32(Written);
		}
		return true;
	}

	const uint32 Id = uint32(Handle & ~SocketTag);
	FSocketState* State = GSockets[Id % MaxSockets].load(std::memory_order_acquire);
	if (State == nullptr)
	{
		errno = EBADF;
		return false;
	}
	if (Size == 0)
	{
		return true;
	}

	// Wait while too much is queued, but never without bound: no progress for StallSeconds, or a closing page, ends the
	// connection, and the trace writer then stops sending (it closes the connection on a failed write)
	double LastProgress = emscripten_get_now();
	int32 LastQueued = State->Queued.load(std::memory_order_acquire);
	while (State->Status.load(std::memory_order_acquire) != StatusDead && LastQueued > MaxQueued)
	{
		if (GPageClosing.load(std::memory_order_relaxed) != 0)
		{
			State->Status.store(StatusDead, std::memory_order_release);
			break;
		}
		usleep(1000);
		const int32 Queued = State->Queued.load(std::memory_order_acquire);
		const double Now = emscripten_get_now();
		if (Queued < LastQueued)
		{
			LastProgress = Now;
		}
		else if (Now - LastProgress > StallSeconds * 1000.0)
		{
			State->Status.store(StatusDead, std::memory_order_release);
			break;
		}
		LastQueued = Queued;
	}
	if (State->Status.load(std::memory_order_acquire) == StatusDead)
	{
		errno = ECONNRESET;
		return false;
	}

	void* Copy = malloc(Size);
	if (Copy == nullptr)
	{
		errno = ENOMEM;
		return false;
	}
	memcpy(Copy, Data, Size);

	struct FSend { uint32 Id; void* Data; uint32 Size; };
	FSend* Send = new FSend{ Id, Copy, Size };
	State->Queued.fetch_add(int32(Size), std::memory_order_release);
	const bool bQueued = RunOnMainThread([](void* Arg)
	{
		FSend* Send = static_cast<FSend*>(Arg);
		WasmTrace_Send(int(Send->Id), double(UPTRINT(Send->Data)), int(Send->Size));
		free(Send->Data);
		delete Send;
	}, Send);
	if (!bQueued)
	{
		// The bytes cannot reach the socket: the stream has a gap now, so the connection ends here
		State->Queued.fetch_sub(int32(Size), std::memory_order_release);
		State->Status.store(StatusDead, std::memory_order_release);
		free(Copy);
		delete Send;
		errno = EAGAIN;
		return false;
	}
	return true;
}

////////////////////////////////////////////////////////////////////////////////
int32 IoRead(UPTRINT Handle, void* Data, uint32 Size)
{
	if (Wasm::IsSocket(Handle))
	{
		return -1;
	}
	const int Inner = int(Handle) - 1;
	return int32(read(Inner, Data, Size));
}

////////////////////////////////////////////////////////////////////////////////
void IoClose(UPTRINT Handle)
{
	using namespace Wasm;

	if (!IsSocket(Handle))
	{
		close(int(Handle) - 1);
		return;
	}

	const uint32 Id = uint32(Handle & ~SocketTag);
	FSocketState* State = GSockets[Id % MaxSockets].exchange(nullptr);
	if (State == nullptr)
	{
		return;
	}

	// The main thread runs the queued sends first (one queue, in order), then stops touching the state and frees it
	struct FClose { uint32 Id; FSocketState* State; };
	FClose* Close = new FClose{ Id, State };
	if (!RunOnMainThread([](void* Arg)
	{
		FClose* Close = static_cast<FClose*>(Arg);
		WasmTrace_Close(int(Close->Id));
		free(Close->State);
		delete Close;
	}, Close))
	{
		// The main thread's handlers may still write the state block, so it is left allocated (8 bytes) rather than freed
		delete Close;
	}
}

////////////////////////////////////////////////////////////////////////////////
UPTRINT FileOpen(const ANSICHAR* Path)
{
	const int Flags = O_CREAT | O_WRONLY | O_TRUNC;
	const int Mode = S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;

	const int Out = open(Path, Flags, Mode);
	if (Out < 0)
	{
		return 0;
	}

	return UPTRINT(Out + 1);
}

////////////////////////////////////////////////////////////////////////////////
int32 GetLastErrorCode()
{
	return errno;
}

////////////////////////////////////////////////////////////////////////////////
bool GetErrorMessage(char* OutBuffer, uint32 BufferSize, int32 ErrorCode)
{
	const char* ErrorMessage = std::strerror(ErrorCode);
	const bool bResult = strncpy(OutBuffer, ErrorMessage, BufferSize) != 0;
	OutBuffer[BufferSize - 1] = 0;
	return bResult;
}

} // namespace Private
} // namespace Trace
} // namespace UE

#endif // TRACE_PRIVATE_MINIMAL_ENABLED && PLATFORM_WASM
