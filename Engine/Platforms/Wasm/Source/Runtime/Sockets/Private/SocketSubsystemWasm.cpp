// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The browser has no BSD sockets (PLATFORM_HAS_BSD_SOCKETS 0).
// UE 5.9: the web socket subsystem. With no subsystem registered, ISocketSubsystem::Get() returns null, and the default plugins
// call it unchecked (OnlineSubsystemNull's identity and sessions, OnlineBase's LAN beacon, OnlineSubsystemUtils): a
// content-only project trapped at start-up (memory access out of bounds).
//
// Datagram sockets travel over a WebSocket relay (Engine/Platforms/Wasm/Build/Tools/web/ws_relay.py), by default on the
// browser's machine: every datagram a socket sends to ip:port is one binary message on a WebSocket to
// <relay>/udp?to=ip:port, and every message that WebSocket receives is a datagram from ip:port. The game's UDP net
// driver, sessions and travel then work unchanged, and the host is a stock UDP server. A browser can only open
// WebSockets on its main thread, and the game thread never returns to its event loop, so each socket hands datagrams
// across two rings of fixed slots in wasm memory: the game thread fills the send ring and asks the main thread to drain
// it (asynchronously, never waiting), and the main thread's WebSocket handlers fill the receive ring, which the game
// thread polls in RecvFrom. The relay is -WebRelay=host:port, else the page's host on port 8889 (wss:// on an https
// page). Stream sockets, listening and accepting stay unsupported.

#include "CoreMinimal.h"
#include "Containers/AnsiString.h"
#include "HAL/PlatformAtomics.h"
#include "IPAddress.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "SocketSubsystem.h"
#include "SocketSubsystemModule.h"
#include "Sockets.h"
#include "SocketTypes.h"

#include <atomic>
#include <stdlib.h>
#include <string.h>
#include <emscripten/em_js.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

namespace UE::Wasm::Sockets
{
	/** A ring of fixed slots in wasm memory, shared with the main thread's JS. Slot: u32 size, u32 IPv4 (host order), u32 port, data */
	struct FSlotRing
	{
		static constexpr uint32 SlotCount = 256;
		static constexpr uint32 SlotSize = 2048;
		static constexpr uint32 HeaderSize = 12;
		static constexpr uint32 MaxPayload = SlotSize - HeaderSize;

		/** [0] read index (consumer), [1] write index (producer), [2] datagrams dropped (ring full or too large), [3] unused */
		std::atomic<int32> State[4];
		alignas(16) uint8 Slots[SlotCount * SlotSize];

		static FSlotRing* Create()
		{
			FSlotRing* Ring = static_cast<FSlotRing*>(aligned_alloc(16, sizeof(FSlotRing)));
			for (std::atomic<int32>& Word : Ring->State)
			{
				Word.store(0, std::memory_order_relaxed);
			}
			return Ring;
		}

		bool IsEmpty() const
		{
			return State[0].load(std::memory_order_relaxed) == State[1].load(std::memory_order_acquire);
		}

		uint8* Slot(int32 Index)
		{
			return Slots + (uint32(Index) % SlotCount) * SlotSize;
		}
	};
}

/**
 * Main thread: registers socket Id's rings and installs the page's relay channel once. Datagrams written to the send ring
 * go out on one WebSocket per destination; messages arriving on those WebSockets land in the receive ring.
 */
EM_JS(void, WasmSockets_Open, (int Id, double SendRing, double RecvRing, double RelayText, double WtRelayText, double WtCertHashText, double TokenText, int SlotCount, int SlotSize), {
	var Sockets = Module["ueSockets"] = Module["ueSockets"] || {};
	var Relay = RelayText ? UTF8ToString(RelayText) : "";
	if (!Relay) {
		Relay = (location.protocol === "https:" ? "wss://" : "ws://") + location.hostname + ":8889";
	} else if (Relay.indexOf("://") < 0) {
		Relay = (location.protocol === "https:" ? "wss://" : "ws://") + Relay;
	}
	var WtRelay = WtRelayText ? UTF8ToString(WtRelayText) : "";
	if (WtRelay && WtRelay.indexOf("://") < 0) {
		WtRelay = "https://" + WtRelay;
	}
	var WtCertHash = WtCertHashText ? UTF8ToString(WtCertHashText) : (Module["ueWebTransportCertHash"] || "");
	var Token = TokenText ? UTF8ToString(TokenText) : (Module["ueWebRelayToken"] || "");
	var CertHashes = null;
	if (WtCertHash) {
		try {
			var bin = atob(WtCertHash.trim());
			var bytes = new Uint8Array(bin.length);
			for (var i = 0; i < bin.length; ++i) { bytes[i] = bin.charCodeAt(i); }
			CertHashes = [{ algorithm: "sha-256", value: bytes }];
		} catch (e) {
			console.warn("WEB SOCKETS invalid -WebTransportCertHash base64: " + e);
		}
	}
	Sockets[Id] = {
		Send: SendRing, Recv: RecvRing, Relay: Relay, WtRelay: WtRelay,
		CertHashes: CertHashes, Token: Token,
		Slots: SlotCount, SlotSize: SlotSize, Conns: new Map(), Closed: false
	};
	if (!Module["ueSocketsLogged"]) {
		Module["ueSocketsLogged"] = true;
		console.log("WEB SOCKETS relay=" + Relay + (WtRelay ? (" webtransport=" + WtRelay) : ""));
	}
});

/** Main thread: sends everything queued in socket Id's send ring, preferring WebTransport datagrams with WebSocket fallback */
EM_JS(void, WasmSockets_Drain, (int Id), {
	var S = Module["ueSockets"] && Module["ueSockets"][Id];
	if (!S || S.Closed) { return; }
	var Buffer = HEAP8.buffer;
	var State = new Int32Array(Buffer, S.Send, 4);
	var Base = S.Send + 16;
	var Read = Atomics.load(State, 0), Write = Atomics.load(State, 1);

	var PushRecv = function(Conn, RawBytes) {
		if (S.Closed) { return; }
		var Data = RawBytes;
		var FromIp = Conn.Ip >>> 0, FromPort = Conn.Port;
		if (Conn.Beacon) {
			if (Data.length < 6) { return; }
			var View = new DataView(Data.buffer, Data.byteOffset, Data.byteLength);
			FromIp = View.getUint32(0, false); FromPort = View.getUint16(4, false);
			Data = Data.subarray(6);
		}
		var RecvState = new Int32Array(HEAP8.buffer, S.Recv, 4);
		var RRead = Atomics.load(RecvState, 0), RWrite = Atomics.load(RecvState, 1);
		if (((RWrite - RRead) >>> 0) >= S.Slots || Data.length > S.SlotSize - 12) {
			Atomics.add(RecvState, 2, 1);
			return;
		}
		var Slot = S.Recv + 16 + ((RWrite >>> 0) % S.Slots) * S.SlotSize;
		var Header = new Uint32Array(HEAP8.buffer, Slot, 3);
		Header[0] = Data.length; Header[1] = FromIp; Header[2] = FromPort;
		new Uint8Array(HEAP8.buffer, Slot + 12, Data.length).set(Data);
		Atomics.store(RecvState, 1, (RWrite + 1) | 0);
	};

	var BuildEndpointPath = function(Beacon, Address, Port) {
		var Path = Beacon ? ("/beacon?port=" + Port) : ("/udp?to=" + Address + ":" + Port);
		if (S.Token) {
			Path += "&token=" + encodeURIComponent(S.Token);
		}
		return Path;
	};

	var OpenWebSocketFallback = function(Conn, Address, Port, Path) {
		if (S.Closed || Conn.Ws) { return; }
		try {
			Conn.Ws = new WebSocket(S.Relay + Path);
		} catch (Error) {
			console.log("WEB SOCKETS could not open " + S.Relay + " for " + Address + ":" + Port + ": " + Error);
			Conn.RetryAt = Date.now() + 2000;
			return;
		}
		Conn.Ws.binaryType = "arraybuffer";
		Conn.Ws.onopen = function() {
			console.log("WEB SOCKETS WebSocket relay connected for " + Address + ":" + Port);
			for (var I = 0; I < Conn.Pending.length; ++I) { Conn.Ws.send(Conn.Pending[I]); }
			Conn.Pending = [];
		};
		Conn.Ws.onmessage = function(Event) {
			PushRecv(Conn, new Uint8Array(Event.data));
		};
		Conn.Ws.onerror = function() { console.log("WEB SOCKETS WebSocket relay error for " + Address + ":" + Port + " (" + S.Relay + ")"); };
		Conn.Ws.onclose = function(Event) {
			console.log("WEB SOCKETS WebSocket relay closed for " + Address + ":" + Port + " (code " + Event.code + "); retrying in 2 s if still in use");
			Conn.RetryAt = Date.now() + 2000;
			Conn.Pending = [];
		};
	};

	var Deliver = function(Ip, Port, Bytes) {
		var Beacon = (Ip >>> 0) === 0xffffffff;
		var Key = (Beacon ? "beacon:" : Ip + ":") + Port;
		var Conn = S.Conns.get(Key);
		if (Conn && Conn.RetryAt) {
			if (Date.now() < Conn.RetryAt) { return; }
			S.Conns.delete(Key);
			Conn = null;
		}
		if (!Conn) {
			var Address = ((Ip >>> 24) & 255) + "." + ((Ip >>> 16) & 255) + "." + ((Ip >>> 8) & 255) + "." + (Ip & 255);
			var Path = BuildEndpointPath(Beacon, Address, Port);
			Conn = { Ip: Ip, Port: Port, Beacon: Beacon, Pending: [], Ws: null, Wt: null, WtWriter: null, WtReady: false, Failed: false };
			S.Conns.set(Key, Conn);

			if (S.WtRelay && typeof WebTransport === "function") {
				try {
					var WtOpts = S.CertHashes ? { serverCertificateHashes: S.CertHashes } : undefined;
					var Wt = new WebTransport(S.WtRelay + Path, WtOpts);
					Conn.Wt = Wt;
					Wt.ready.then(function() {
						if (S.Closed || Conn.Wt !== Wt) { return; }
						Conn.WtReady = true;
						Conn.WtWriter = Wt.datagrams.writable.getWriter();
						console.log("WEB SOCKETS WebTransport datagrams connected for " + Address + ":" + Port);
						for (var I = 0; I < Conn.Pending.length; ++I) {
							Conn.WtWriter.write(Conn.Pending[I]).catch(function() {});
						}
						Conn.Pending = [];
						var Reader = Wt.datagrams.readable.getReader();
						var Pump = function() {
							Reader.read().then(function(Res) {
								if (Res.done || S.Closed) { return; }
								if (Res.value) { PushRecv(Conn, Res.value); }
								Pump();
							}).catch(function() {});
						};
						Pump();
					}).catch(function(Err) {
						console.warn("WEB SOCKETS WebTransport failed for " + Address + ":" + Port + " (" + Err + "); falling back to WebSocket");
						Conn.Wt = null; Conn.WtWriter = null; Conn.WtReady = false;
						OpenWebSocketFallback(Conn, Address, Port, Path);
					});
					Wt.closed.then(function() {
						if (!S.Closed && Conn.Wt === Wt) {
							Conn.Wt = null; Conn.WtWriter = null; Conn.WtReady = false;
							Conn.RetryAt = Date.now() + 2000;
							Conn.Pending = [];
						}
					}).catch(function() {});
				} catch (Err) {
					console.warn("WEB SOCKETS WebTransport init threw (" + Err + "); falling back to WebSocket");
					OpenWebSocketFallback(Conn, Address, Port, Path);
				}
			} else {
				OpenWebSocketFallback(Conn, Address, Port, Path);
			}
		}
		if (Conn.RetryAt) { return; }
		if (Conn.WtReady && Conn.WtWriter) {
			Conn.WtWriter.write(Bytes).catch(function() {});
		} else if (Conn.Ws && Conn.Ws.readyState === 1) {
			Conn.Ws.send(Bytes);
		} else if (Conn.Wt || (Conn.Ws && Conn.Ws.readyState === 0)) {
			if (Conn.Pending.length < 64) { Conn.Pending.push(Bytes); }
		}
	};
	while (Read !== Write) {
		var Slot = Base + ((Read >>> 0) % S.Slots) * S.SlotSize;
		var Header = new Uint32Array(Buffer, Slot, 3);
		var Size = Header[0], Ip = Header[1], Port = Header[2];
		Deliver(Ip, Port, new Uint8Array(Buffer, Slot + 12, Size).slice());
		Read = (Read + 1) | 0;
	}
	Atomics.store(State, 0, Read);
});

/** Main thread: closes socket Id's WebTransport and WebSocket connections; nothing writes to its rings afterwards */
EM_JS(void, WasmSockets_Close, (int Id), {
	var Sockets = Module["ueSockets"];
	var S = Sockets && Sockets[Id];
	if (!S) { return; }
	S.Closed = true;
	S.Conns.forEach(function(Conn) {
		if (Conn.WtWriter) {
			try { Conn.WtWriter.releaseLock(); } catch (Error) {}
		}
		if (Conn.Wt) {
			try { Conn.Wt.close(); } catch (Error) {}
		}
		if (Conn.Ws) {
			Conn.Ws.onmessage = null; Conn.Ws.onclose = null; Conn.Ws.onerror = null; Conn.Ws.onopen = null;
			try { Conn.Ws.close(); } catch (Error) {}
		}
	});
	delete Sockets[Id];
});

namespace UE::Wasm::Sockets
{
	/** The WebSocket relay from -WebRelay=host:port (empty: the page's host); read once, kept for the main thread */
	static const char* RelayText()
	{
		static FAnsiString Relay = []()
		{
			FString Value;
			FParse::Value(FCommandLine::Get(), TEXT("WebRelay="), Value);
			return FAnsiString(TCHAR_TO_UTF8(*Value));
		}();
		return Relay.IsEmpty() ? nullptr : *Relay;
	}

	/** Optional HTTP/3 WebTransport datagram relay from -WebTransportRelay=https://host:port */
	static const char* WtRelayText()
	{
		static FAnsiString Relay = []()
		{
			FString Value;
			FParse::Value(FCommandLine::Get(), TEXT("WebTransportRelay="), Value);
			return FAnsiString(TCHAR_TO_UTF8(*Value));
		}();
		return Relay.IsEmpty() ? nullptr : *Relay;
	}

	/** Optional base64 SHA-256 certificate hash for self-signed dev WebTransport certs (-WebTransportCertHash=...) */
	static const char* WtCertHashText()
	{
		static FAnsiString Hash = []()
		{
			FString Value;
			FParse::Value(FCommandLine::Get(), TEXT("WebTransportCertHash="), Value);
			return FAnsiString(TCHAR_TO_UTF8(*Value));
		}();
		return Hash.IsEmpty() ? nullptr : *Hash;
	}

	/** Optional authentication token passed as ?token= (-WebRelayToken=...) */
	static const char* RelayTokenText()
	{
		static FAnsiString Token = []()
		{
			FString Value;
			FParse::Value(FCommandLine::Get(), TEXT("WebRelayToken="), Value);
			return FAnsiString(TCHAR_TO_UTF8(*Value));
		}();
		return Token.IsEmpty() ? nullptr : *Token;
	}

	/** The socket subsystem's last error, per thread like errno: SE_EWOULDBLOCK after an empty receive */
	static thread_local ESocketErrors GLastError = SE_NO_ERROR;

	/** An IPv4 address and port */
	class FInternetAddrWasm : public FInternetAddr
	{
	public:
		virtual void SetIp(uint32 InAddr) override { Addr = InAddr; }
		virtual void SetIp(const TCHAR* InAddr, bool& bIsValid) override
		{
			TArray<FString> Parts;
			FString(InAddr).Replace(TEXT(":"), TEXT(".")).ParseIntoArray(Parts, TEXT("."));
			bIsValid = Parts.Num() == 4 || Parts.Num() == 5;
			uint32 Result = 0;
			for (int32 Index = 0; bIsValid && Index < 4; ++Index)
			{
				const int32 Byte = FCString::Atoi(*Parts[Index]);
				bIsValid = Parts[Index].IsNumeric() && Byte >= 0 && Byte <= 255;
				Result = (Result << 8) | uint32(Byte);
			}
			if (bIsValid)
			{
				Addr = Result;
				if (Parts.Num() == 5)
				{
					Port = FCString::Atoi(*Parts[4]);
				}
			}
		}
		virtual void GetIp(uint32& OutAddr) const override { OutAddr = Addr; }
		virtual void SetPort(int32 InPort) override { Port = InPort; }
		virtual int32 GetPort() const override { return Port; }
		virtual void SetRawIp(const TArray<uint8>& RawAddr) override
		{
			if (RawAddr.Num() == 4)
			{
				Addr = (uint32(RawAddr[0]) << 24) | (uint32(RawAddr[1]) << 16) | (uint32(RawAddr[2]) << 8) | uint32(RawAddr[3]);
			}
		}
		virtual TArray<uint8> GetRawIp() const override
		{
			return { uint8(Addr >> 24), uint8(Addr >> 16), uint8(Addr >> 8), uint8(Addr) };
		}
		virtual void SetAnyAddress() override { Addr = 0; }
		virtual void SetBroadcastAddress() override { Addr = 0xffffffff; }
		virtual void SetLoopbackAddress() override { Addr = 0x7f000001; }
		virtual FString ToString(bool bAppendPort) const override
		{
			FString Result = FString::Printf(TEXT("%u.%u.%u.%u"), (Addr >> 24) & 0xff, (Addr >> 16) & 0xff, (Addr >> 8) & 0xff, Addr & 0xff);
			if (bAppendPort)
			{
				Result += FString::Printf(TEXT(":%d"), Port);
			}
			return Result;
		}
		virtual uint32 GetTypeHash() const override { return HashCombine(::GetTypeHash(Addr), ::GetTypeHash(Port)); }
		virtual bool IsValid() const override { return Addr != 0; }
		virtual FName GetProtocolType() const override { return FNetworkProtocolTypes::IPv4; }
		virtual TSharedRef<FInternetAddr> Clone() const override { return MakeShared<FInternetAddrWasm>(*this); }

	private:
		uint32 Addr = 0;
		int32 Port = 0;
	};

	/** A datagram socket whose datagrams go through the WebSocket relay (file comment) */
	class FSocketWasmDatagram : public FSocket
	{
	public:
		FSocketWasmDatagram(const FString& InDescription, const FName& InProtocol)
			: FSocket(SOCKTYPE_Datagram, InDescription, InProtocol)
			, Id(NextId.fetch_add(1))
			, SendRing(FSlotRing::Create())
			, RecvRing(FSlotRing::Create())
		{
			struct FOpen { int32 Id; FSlotRing* Send; FSlotRing* Recv; };
			emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
			{
				FOpen* Open = static_cast<FOpen*>(Arg);
				WasmSockets_Open(Open->Id, double(UPTRINT(Open->Send)), double(UPTRINT(Open->Recv)),
					double(UPTRINT(RelayText())), double(UPTRINT(WtRelayText())), double(UPTRINT(WtCertHashText())), double(UPTRINT(RelayTokenText())),
					int32(FSlotRing::SlotCount), int32(FSlotRing::SlotSize));
				delete Open;
			}, new FOpen{ Id, SendRing, RecvRing });
		}

		virtual ~FSocketWasmDatagram() override
		{
			Close();
		}

		virtual bool Shutdown(ESocketShutdownMode Mode) override { return true; }

		virtual bool Close() override
		{
			if (!SendRing)
			{
				return true;
			}
			// The main thread closes the WebSockets first, so no handler writes to the rings once they are freed there
			struct FClose { int32 Id; FSlotRing* Send; FSlotRing* Recv; };
			emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
			{
				FClose* Closing = static_cast<FClose*>(Arg);
				WasmSockets_Close(Closing->Id);
				free(Closing->Send);
				free(Closing->Recv);
				delete Closing;
			}, new FClose{ Id, SendRing, RecvRing });
			SendRing = nullptr;
			RecvRing = nullptr;
			return true;
		}

		virtual bool Bind(const FInternetAddr& Addr) override
		{
			// A browser can't listen, so a fixed port binds only for the LAN beacon, whose replies the relay's /beacon channel
			// brings back; any other fixed port is refused, so hosting checks (CommonUser's CanHostOnlineMode) answer false.
			// Port 0 asks for an ephemeral port, as a BSD socket would get (BindNextPort treats 0 as a failed bind); the local
			// port is never on the wire, since the relay's UDP socket for each WebSocket has its own
			const int32 Port = Addr.GetPort();
			if (Port != 0 && Port != LanBeaconPort())
			{
				GLastError = SE_EADDRNOTAVAIL;
				return false;
			}
			BoundPort = Port != 0 ? Port : 49152 + (Id % 16384);
			return true;
		}

		/** OnlineSubsystemNull's LAN beacon port ([LANSession] LanAnnouncePort, 14001 by default) */
		static int32 LanBeaconPort()
		{
			static const int32 Port = []()
			{
				int32 Value = 14001;
				if (GConfig)
				{
					GConfig->GetInt(TEXT("LANSession"), TEXT("LanAnnouncePort"), Value, GEngineIni);
				}
				return Value;
			}();
			return Port;
		}

		virtual bool Connect(const FInternetAddr& Addr) override
		{
			ConnectedAddr = Addr.Clone();
			return true;
		}

		virtual bool Listen(int32 MaxBacklog) override { return false; }
		virtual bool WaitForPendingConnection(bool& bHasPendingConnection, const FTimespan& WaitTime) override
		{
			bHasPendingConnection = false;
			return false;
		}

		virtual bool HasPendingData(uint32& PendingDataSize) override
		{
			PendingDataSize = 0;
			if (!RecvRing || RecvRing->IsEmpty())
			{
				return false;
			}
			uint32 Size = 0;
			FMemory::Memcpy(&Size, RecvRing->Slot(RecvRing->State[0].load(std::memory_order_relaxed)), sizeof(Size));
			PendingDataSize = Size;
			return true;
		}

		virtual FSocket* Accept(const FString& InSocketDescription) override { return nullptr; }
		virtual FSocket* Accept(FInternetAddr& OutAddr, const FString& InSocketDescription) override { return nullptr; }

		virtual bool SendTo(const uint8* Data, int32 Count, int32& BytesSent, const FInternetAddr& Destination) override
		{
			BytesSent = 0;
			if (!SendRing || Count < 0 || uint32(Count) > FSlotRing::MaxPayload)
			{
				GLastError = SendRing ? SE_EMSGSIZE : SE_ENOTSOCK;
				return false;
			}
			uint32 Ip = 0;
			Destination.GetIp(Ip);
			{
				FScopeLock Lock(&SendLock);   // the net driver may send from more than one thread
				const int32 Read = SendRing->State[0].load(std::memory_order_acquire);
				const int32 Write = SendRing->State[1].load(std::memory_order_relaxed);
				if (uint32(Write - Read) >= FSlotRing::SlotCount)
				{
					SendRing->State[2].fetch_add(1, std::memory_order_relaxed);
					GLastError = SE_EWOULDBLOCK;
					return false;
				}
				uint8* Slot = SendRing->Slot(Write);
				const uint32 Header[3] = { uint32(Count), Ip, uint32(Destination.GetPort()) };
				FMemory::Memcpy(Slot, Header, sizeof(Header));
				FMemory::Memcpy(Slot + FSlotRing::HeaderSize, Data, Count);
				SendRing->State[1].store(Write + 1, std::memory_order_release);
			}
			emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
				[](void* Arg) { WasmSockets_Drain(int32(UPTRINT(Arg))); }, reinterpret_cast<void*>(UPTRINT(Id)));
			BytesSent = Count;
			GLastError = SE_NO_ERROR;
			return true;
		}

		virtual bool Send(const uint8* Data, int32 Count, int32& BytesSent) override
		{
			if (!ConnectedAddr.IsValid())
			{
				BytesSent = 0;
				GLastError = SE_ENOTCONN;
				return false;
			}
			return SendTo(Data, Count, BytesSent, *ConnectedAddr);
		}

		virtual bool RecvFrom(uint8* Data, int32 BufferSize, int32& BytesRead, FInternetAddr& Source,
			ESocketReceiveFlags::Type Flags = ESocketReceiveFlags::None) override
		{
			BytesRead = 0;
			if (!RecvRing || RecvRing->IsEmpty())
			{
				GLastError = SE_EWOULDBLOCK;
				return false;
			}
			const int32 Read = RecvRing->State[0].load(std::memory_order_relaxed);
			const uint8* Slot = RecvRing->Slot(Read);
			uint32 Header[3];
			FMemory::Memcpy(Header, Slot, sizeof(Header));
			const int32 Size = int32(FMath::Min<uint32>(Header[0], FSlotRing::MaxPayload));
			BytesRead = FMath::Min(Size, BufferSize);
			FMemory::Memcpy(Data, Slot + FSlotRing::HeaderSize, BytesRead);
			Source.SetIp(Header[1]);
			Source.SetPort(int32(Header[2]));
			if (Flags != ESocketReceiveFlags::Peek)
			{
				RecvRing->State[0].store(Read + 1, std::memory_order_release);
			}
			GLastError = SE_NO_ERROR;
			return true;
		}

		virtual bool Recv(uint8* Data, int32 BufferSize, int32& BytesRead, ESocketReceiveFlags::Type Flags = ESocketReceiveFlags::None) override
		{
			FInternetAddrWasm Ignored;
			return RecvFrom(Data, BufferSize, BytesRead, Ignored, Flags);
		}

		virtual bool Wait(ESocketWaitConditions::Type Condition, FTimespan WaitTime) override
		{
			if (Condition == ESocketWaitConditions::WaitForWrite)
			{
				return SendRing != nullptr;
			}
			uint32 Size = 0;
			return HasPendingData(Size);
		}

		virtual ESocketConnectionState GetConnectionState() override
		{
			return SendRing ? SCS_Connected : SCS_ConnectionError;
		}

		virtual void GetAddress(FInternetAddr& OutAddr) override
		{
			OutAddr.SetAnyAddress();
			OutAddr.SetPort(BoundPort);
		}

		virtual bool GetPeerAddress(FInternetAddr& OutAddr) override
		{
			if (!ConnectedAddr.IsValid())
			{
				return false;
			}
			OutAddr.SetRawIp(ConnectedAddr->GetRawIp());
			OutAddr.SetPort(ConnectedAddr->GetPort());
			return true;
		}

		virtual bool SetNonBlocking(bool bIsNonBlocking = true) override { return bIsNonBlocking; }
		virtual bool SetBroadcast(bool bAllowBroadcast = true) override { return true; }
		virtual bool SetNoDelay(bool bIsNoDelay = true) override { return true; }
		virtual bool JoinMulticastGroup(const FInternetAddr& GroupAddress) override { return false; }
		virtual bool JoinMulticastGroup(const FInternetAddr& GroupAddress, const FInternetAddr& InterfaceAddress) override { return false; }
		virtual bool LeaveMulticastGroup(const FInternetAddr& GroupAddress) override { return false; }
		virtual bool LeaveMulticastGroup(const FInternetAddr& GroupAddress, const FInternetAddr& InterfaceAddress) override { return false; }
		virtual bool SetMulticastLoopback(bool bLoopback) override { return false; }
		virtual bool SetMulticastTtl(uint8 TimeToLive) override { return false; }
		virtual bool SetMulticastInterface(const FInternetAddr& InterfaceAddress) override { return false; }
		virtual bool SetReuseAddr(bool bAllowReuse = true) override { return true; }
		virtual bool SetLinger(bool bShouldLinger = true, int32 Timeout = 0) override { return true; }
		virtual bool SetRecvErr(bool bUseErrorQueue = true) override { return true; }

		virtual bool SetSendBufferSize(int32 Size, int32& NewSize) override
		{
			NewSize = int32(FSlotRing::SlotCount * FSlotRing::MaxPayload);
			return true;
		}

		virtual bool SetReceiveBufferSize(int32 Size, int32& NewSize) override
		{
			NewSize = int32(FSlotRing::SlotCount * FSlotRing::MaxPayload);
			return true;
		}

		virtual int32 GetPortNo() override { return BoundPort; }

	private:
		static inline std::atomic<int32> NextId{ 1 };

		const int32 Id;
		FSlotRing* SendRing;
		FSlotRing* RecvRing;
		FCriticalSection SendLock;
		int32 BoundPort = 0;
		TSharedPtr<FInternetAddr> ConnectedAddr;
	};

	class FSocketSubsystemWasm : public ISocketSubsystem
	{
	public:
		virtual bool Init(FString& Error) override { return true; }
		virtual void Shutdown() override {}
		virtual FSocket* CreateSocket(const FName& SocketType, const FString& SocketDescription, const FName& ProtocolName) override
		{
			if (SocketType == NAME_DGram)
			{
				GLastError = SE_NO_ERROR;
				return new FSocketWasmDatagram(SocketDescription, ProtocolName.IsNone() ? FNetworkProtocolTypes::IPv4 : ProtocolName);
			}
			GLastError = SE_EPROTONOSUPPORT;   // no stream sockets in the browser
			return nullptr;
		}
		virtual void DestroySocket(FSocket* Socket) override
		{
			delete Socket;
		}
		virtual FAddressInfoResult GetAddressInfo(const TCHAR* HostName, const TCHAR* ServiceName, EAddressInfoFlags QueryFlags,
			const FName ProtocolTypeName, ESocketType SocketType) override
		{
			FAddressInfoResult Result(HostName, ServiceName);
			bool bIsValid = false;
			TSharedRef<FInternetAddr> Addr = CreateInternetAddr();
			if (HostName == nullptr || FCString::Stricmp(HostName, TEXT("localhost")) == 0)
			{
				Addr->SetLoopbackAddress();
				bIsValid = true;
			}
			else
			{
				Addr->SetIp(HostName, bIsValid);
			}
			if (bIsValid)
			{
				if (ServiceName != nullptr)
				{
					Addr->SetPort(FCString::Atoi(ServiceName));
				}
				Result.ReturnCode = SE_NO_ERROR;
				Result.Results.Emplace(Addr, sizeof(uint32), FNetworkProtocolTypes::IPv4, SocketType);
			}
			else
			{
				Result.ReturnCode = SE_HOST_NOT_FOUND;
			}
			return Result;
		}
		virtual TSharedPtr<FInternetAddr> GetAddressFromString(const FString& InAddress) override
		{
			TSharedRef<FInternetAddr> Addr = CreateInternetAddr();
			bool bIsValid = false;
			Addr->SetIp(*InAddress, bIsValid);
			return bIsValid ? TSharedPtr<FInternetAddr>(Addr) : nullptr;
		}
		virtual bool RequiresChatDataBeSeparate() override { return false; }
		virtual bool RequiresEncryptedPackets() override { return false; }
		virtual bool GetHostName(FString& HostName) override
		{
			HostName = TEXT("localhost");
			return true;
		}
		virtual TSharedRef<FInternetAddr> CreateInternetAddr() override { return MakeShared<FInternetAddrWasm>(); }
		virtual bool HasNetworkDevice() override { return true; }
		virtual const TCHAR* GetSocketAPIName() const override { return TEXT("Wasm (datagrams over a WebSocket relay)"); }
		virtual ESocketErrors GetLastErrorCode() override { return GLastError; }
		virtual ESocketErrors TranslateErrorCode(int32 Code) override { return ESocketErrors(Code); }
		virtual bool GetLocalAdapterAddresses(TArray<TSharedPtr<FInternetAddr>>& OutAddresses) override
		{
			TSharedRef<FInternetAddr> Addr = CreateInternetAddr();
			Addr->SetLoopbackAddress();
			OutAddresses.Add(Addr);
			return true;
		}
		virtual bool IsSocketWaitSupported() const override { return false; }
	};

	static FSocketSubsystemWasm* GSocketSubsystem = nullptr;
}

FName CreateSocketSubsystem(FSocketSubsystemModule& SocketSubsystemModule)
{
	using namespace UE::Wasm::Sockets;
	const FName SubsystemName(TEXT("Wasm"));
	GSocketSubsystem = new FSocketSubsystemWasm();
	FString Error;
	GSocketSubsystem->Init(Error);
	SocketSubsystemModule.RegisterSocketSubsystem(SubsystemName, GSocketSubsystem);
	return SubsystemName;
}

void DestroySocketSubsystem(FSocketSubsystemModule& SocketSubsystemModule)
{
	using namespace UE::Wasm::Sockets;
	SocketSubsystemModule.UnregisterSocketSubsystem(FName(TEXT("Wasm")));
	delete GSocketSubsystem;
	GSocketSubsystem = nullptr;
}
