// Copyright Epic Games, Inc. All Rights Reserved.

#include "SocketWebRTC.h"
#include "WasmWebRTCNetLog.h"
#include "SocketSubsystemWebRTC.h"

#include "Containers/Map.h"
#include "Containers/StringConv.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeLock.h"
#include "Templates/Function.h"

#include <atomic>

#if PLATFORM_WASM
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C" {
	int wasm_webrtc_open_client(int Handle, double TargetPeerPtr, uint32 TargetVirtualIp, int TargetPort);
	int wasm_webrtc_open_host(int Handle, double RoomIdPtr, int Port, int MaxBacklog);
	int wasm_webrtc_send_direct(int Handle, uint32 DestVirtualIp, double DataPtr, int Size);
	void wasm_webrtc_close_peer(int Handle, uint32 PeerVirtualIp);
	void wasm_webrtc_close_direct(int Handle);
}
#endif

namespace
{
	double WebRTCAddressOf(const void* Pointer)
	{
		return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
	}

	TArray<ANSICHAR> ToNullTerminatedUtf8(const FString& Text)
	{
		FTCHARToUTF8 Converted(*Text, Text.Len());
		TArray<ANSICHAR> Out;
		Out.Reserve(Converted.Length() + 1);
		Out.Append(Converted.Get(), Converted.Length());
		Out.Add('\0');
		return Out;
	}

	struct FWebRTCRxPacket
	{
		uint32 SourceVirtualIp = 0u;
		int32 SourcePort = 0;
		TArray<uint8> Data;
	};

	struct FWebRTCTxPacket
	{
		uint32 DestVirtualIp = 0u;
		TArray<uint8> Data;
	};

	/** Bounded ring buffer for inbound WebRTC datagrams. */
	struct FWebRTCRxRing
	{
		static constexpr int32 MaxPackets = 512;
		static constexpr int32 MaxBytes = 512 * 1024;

		FWebRTCRxPacket Packets[MaxPackets];
		int32 Head = 0;
		int32 Count = 0;
		int32 TotalBytes = 0;

		bool CanPush(int32 Size) const
		{
			return Count < MaxPackets && TotalBytes <= MaxBytes - Size;
		}

		bool PushMove(FWebRTCRxPacket&& Packet)
		{
			const int32 Size = Packet.Data.Num();
			if (!CanPush(Size))
			{
				return false;
			}
			const int32 Tail = (Head + Count) % MaxPackets;
			Packets[Tail] = MoveTemp(Packet);
			++Count;
			TotalBytes += Size;
			return true;
		}

		const FWebRTCRxPacket* Peek() const
		{
			return Count > 0 ? &Packets[Head] : nullptr;
		}

		void DropFront()
		{
			if (Count <= 0)
			{
				return;
			}
			TotalBytes -= Packets[Head].Data.Num();
			Packets[Head].Data.Reset();
			Head = (Head + 1) % MaxPackets;
			--Count;
		}

		void Clear()
		{
			for (int32 Index = 0; Index < MaxPackets; ++Index)
			{
				Packets[Index].Data.Reset();
			}
			Head = 0;
			Count = 0;
			TotalBytes = 0;
		}
	};

	/** Bounded ring buffer for outbound WebRTC datagrams (256 KiB backpressure budget). */
	struct FWebRTCTxRing
	{
		static constexpr int32 MaxPackets = 512;
		static constexpr int32 MaxBytes = 256 * 1024;

		FWebRTCTxPacket Packets[MaxPackets];
		int32 Head = 0;
		int32 Count = 0;
		int32 TotalBytes = 0;

		bool CanPush(int32 Size) const
		{
			return Count < MaxPackets && TotalBytes <= MaxBytes - Size;
		}

		bool HasWriteSpace() const
		{
			return Count < MaxPackets && TotalBytes < MaxBytes;
		}

		bool PushCopy(uint32 DestVirtualIp, const uint8* Data, int32 Size)
		{
			if (!CanPush(Size))
			{
				return false;
			}
			const int32 Tail = (Head + Count) % MaxPackets;
			Packets[Tail].DestVirtualIp = DestVirtualIp;
			Packets[Tail].Data.SetNumUninitialized(Size, EAllowShrinking::No);
			if (Size > 0)
			{
				FMemory::Memcpy(Packets[Tail].Data.GetData(), Data, Size);
			}
			++Count;
			TotalBytes += Size;
			return true;
		}

		bool Pop(FWebRTCTxPacket& OutPacket)
		{
			if (Count <= 0)
			{
				return false;
			}
			OutPacket = MoveTemp(Packets[Head]);
			TotalBytes -= OutPacket.Data.Num();
			Head = (Head + 1) % MaxPackets;
			--Count;
			return true;
		}

		void Clear()
		{
			for (int32 Index = 0; Index < MaxPackets; ++Index)
			{
				Packets[Index].Data.Reset();
			}
			Head = 0;
			Count = 0;
			TotalBytes = 0;
		}
	};

	std::atomic<int32> GNextWebRTCHandle{ 1 };
	FCriticalSection GWebRTCRegistryLock;
	TMap<int32, TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe>>& WebRTCRegistry()
	{
		static TMap<int32, TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe>> Registry;
		return Registry;
	}

	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> FindWebRTCChannel(int32 Handle)
	{
		FScopeLock Lock(&GWebRTCRegistryLock);
		return WebRTCRegistry().FindRef(Handle);
	}

	void RegisterWebRTCChannel(int32 Handle, const TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe>& Channel)
	{
		FScopeLock Lock(&GWebRTCRegistryLock);
		WebRTCRegistry().Add(Handle, Channel);
	}

	void UnregisterWebRTCChannel(int32 Handle)
	{
		FScopeLock Lock(&GWebRTCRegistryLock);
		WebRTCRegistry().Remove(Handle);
	}

	bool ProxyWebRTCAsync(TUniqueFunction<void()>&& Task)
	{
#if PLATFORM_WASM
		using FTask = TUniqueFunction<void()>;
		FTask* HeapTask = new FTask(MoveTemp(Task));
		const int Queued = emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				FTask* Run = static_cast<FTask*>(Arg);
				(*Run)();
				delete Run;
			},
			HeapTask);
		if (!Queued)
		{
			delete HeapTask;
			return false;
		}
		return true;
#else
		return false;
#endif
	}

	/** Event codes delivered from library_wasm_webrtc_net.js -> wasm_webrtc_on_peer_event. */
	constexpr int32 WebRTCEvent_FatalError       = -1;
	constexpr int32 WebRTCEvent_PeerConnected    = 1;
	constexpr int32 WebRTCEvent_PeerDisconnected = 2;
	constexpr int32 WebRTCEvent_SocketReady      = 3;
}

class FWebRTCSocketChannel final : public TSharedFromThis<FWebRTCSocketChannel, ESPMode::ThreadSafe>
{
public:
	explicit FWebRTCSocketChannel(int32 InHandle)
		: Handle(InHandle)
		, RxReadyEvent(FPlatformProcess::GetSynchEventFromPool(false))
		, TxDrainEvent(FPlatformProcess::GetSynchEventFromPool(false))
	{
	}

	~FWebRTCSocketChannel()
	{
		if (RxReadyEvent)
		{
			FPlatformProcess::ReturnSynchEventToPool(RxReadyEvent);
			RxReadyEvent = nullptr;
		}
		if (TxDrainEvent)
		{
			FPlatformProcess::ReturnSynchEventToPool(TxDrainEvent);
			TxDrainEvent = nullptr;
		}
	}

	int32 GetState() const { return State.load(std::memory_order_acquire); }

	bool StartClient(const FInternetAddrWebRTC& TargetAddr)
	{
		FString TargetPeerId = TargetAddr.GetPeerId();
		if (TargetPeerId.IsEmpty())
		{
			TargetPeerId = TargetAddr.ToString(false);
		}
		const uint32 TargetIp = TargetAddr.GetVirtualIp();
		const int32 TargetPort = TargetAddr.GetPort();

		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				return false;
			}
			if (bOpenRequested)
			{
				return true;
			}
			bOpenRequested = true;
			bHostMode = false;
			State.store(1, std::memory_order_release);
			PeerIdByVirtualIp.Add(TargetIp, TargetPeerId);
		}

		TArray<ANSICHAR> PeerUtf8 = ToNullTerminatedUtf8(TargetPeerId);
		if (!ProxyWebRTCAsync([Self = AsShared(), PeerUtf8 = MoveTemp(PeerUtf8), TargetIp, TargetPort]()
			{
				Self->OpenClientOnMainThread(PeerUtf8, TargetIp, TargetPort);
			}))
		{
			MarkFailedLocal();
			return false;
		}
		return true;
	}

	bool StartHost(const FString& InRoomId, int32 Port, int32 MaxBacklog)
	{
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				return false;
			}
			if (bOpenRequested)
			{
				return bHostMode;
			}
			bOpenRequested = true;
			bHostMode = true;
			State.store(1, std::memory_order_release);
		}

		TArray<ANSICHAR> RoomUtf8 = ToNullTerminatedUtf8(InRoomId);
		if (!ProxyWebRTCAsync([Self = AsShared(), RoomUtf8 = MoveTemp(RoomUtf8), Port, MaxBacklog]()
			{
				Self->OpenHostOnMainThread(RoomUtf8, Port, MaxBacklog);
			}))
		{
			MarkFailedLocal();
			return false;
		}
		return true;
	}

	int32 EnqueueSend(uint32 DestVirtualIp, const uint8* Data, int32 Count)
	{
		if (!Data || Count <= 0 || Count > FSocketWebRTC::MaxDatagramSize)
		{
			return -3;
		}
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				return -1;
			}
			if (!TxRing.PushCopy(DestVirtualIp, Data, Count))
			{
				return -2;
			}
		}
		if (!bDrainQueued.exchange(true, std::memory_order_acq_rel))
		{
			if (!ProxyWebRTCAsync([Self = AsShared()]() { Self->DrainOnMainThread(); }))
			{
				bDrainQueued.store(false, std::memory_order_release);
				MarkFailedLocal();
				return -1;
			}
		}
		return Count;
	}

	int32 Receive(uint8* Data, int32 BufferSize, FInternetAddr& OutSource, bool bPeek)
	{
		if (!Data || BufferSize < 0)
		{
			return -3;
		}
		FScopeLock Lock(&QueueMutex);
		if (bClosed || State.load(std::memory_order_acquire) < 0)
		{
			return -1;
		}
		const FWebRTCRxPacket* Front = RxRing.Peek();
		if (!Front)
		{
			return -2;
		}
		const int32 PacketLen = Front->Data.Num();
		if (PacketLen > BufferSize)
		{
			if (!bPeek)
			{
				RxRing.DropFront();
			}
			return -3;
		}
		if (PacketLen > 0)
		{
			FMemory::Memcpy(Data, Front->Data.GetData(), PacketLen);
		}
		const uint32 SourceIp = Front->SourceVirtualIp;
		const int32 SourcePort = Front->SourcePort;
		const FString* KnownPeerId = PeerIdByVirtualIp.Find(SourceIp);

		if (OutSource.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
		{
			FInternetAddrWebRTC& WebRTCSource = static_cast<FInternetAddrWebRTC&>(OutSource);
			if (KnownPeerId && !KnownPeerId->IsEmpty())
			{
				WebRTCSource = FInternetAddrWebRTC(*KnownPeerId, SourceIp, SourcePort);
			}
			else
			{
				WebRTCSource.SetIp(SourceIp);
				WebRTCSource.SetPort(SourcePort);
			}
		}
		else
		{
			OutSource.SetIp(SourceIp);
			OutSource.SetPort(SourcePort);
		}

		if (!bPeek)
		{
			RxRing.DropFront();
		}
		return PacketLen;
	}

	int32 PendingBytes() const
	{
		FScopeLock Lock(&QueueMutex);
		if (bClosed || State.load(std::memory_order_acquire) < 0)
		{
			return -1;
		}
		const FWebRTCRxPacket* Front = RxRing.Peek();
		return Front ? Front->Data.Num() : 0;
	}

	bool IsReadable() const
	{
		FScopeLock Lock(&QueueMutex);
		return bClosed || State.load(std::memory_order_acquire) < 0 || RxRing.Count > 0;
	}

	bool IsWritable() const
	{
		FScopeLock Lock(&QueueMutex);
		return bClosed || State.load(std::memory_order_acquire) < 0 || TxRing.HasWriteSpace();
	}

	bool HasError() const
	{
		FScopeLock Lock(&QueueMutex);
		return bClosed || State.load(std::memory_order_acquire) < 0;
	}

	bool Wait(ESocketWaitConditions::Type Condition, FTimespan WaitTime)
	{
		auto IsSatisfied = [this, Condition]() -> bool
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				return true;
			}
			switch (Condition)
			{
			case ESocketWaitConditions::WaitForRead:
				return RxRing.Count > 0;
			case ESocketWaitConditions::WaitForWrite:
				return TxRing.HasWriteSpace();
			case ESocketWaitConditions::WaitForReadOrWrite:
				return RxRing.Count > 0 || TxRing.HasWriteSpace();
			}
			return false;
		};

		if (IsSatisfied())
		{
			return true;
		}
#if PLATFORM_WASM
		if (WaitTime.IsZero() || emscripten_is_main_runtime_thread())
#else
		if (WaitTime.IsZero())
#endif
		{
			return false;
		}

		const bool bInfinite = WaitTime.GetTicks() < 0;
		const double Deadline = bInfinite ? 0.0 : (FPlatformTime::Seconds() + WaitTime.GetTotalSeconds());
		FEvent* const TargetEvent = (Condition == ESocketWaitConditions::WaitForWrite) ? TxDrainEvent : RxReadyEvent;
		if (!TargetEvent)
		{
			return false;
		}

		struct FReadOrWriteScope
		{
			std::atomic<int32>& Counter;
			bool bActive;
			FReadOrWriteScope(std::atomic<int32>& InCounter, bool bInActive)
				: Counter(InCounter), bActive(bInActive)
			{
				if (bActive) { Counter.fetch_add(1, std::memory_order_acq_rel); }
			}
			~FReadOrWriteScope()
			{
				if (bActive) { Counter.fetch_sub(1, std::memory_order_acq_rel); }
			}
		} WaitScope(ReadOrWriteWaiters, Condition == ESocketWaitConditions::WaitForReadOrWrite);

		for (;;)
		{
			TargetEvent->Reset();
			if (IsSatisfied())
			{
				return true;
			}
			uint32 WaitMs = MAX_uint32;
			if (!bInfinite)
			{
				const double RemainingSec = Deadline - FPlatformTime::Seconds();
				if (RemainingSec <= 0.0)
				{
					return false;
				}
				WaitMs = static_cast<uint32>(FMath::Clamp<double>(
					FMath::CeilToDouble(RemainingSec * 1000.0),
					1.0,
					static_cast<double>(MAX_uint32 - 1)));
			}
			TargetEvent->Wait(WaitMs);
			if (IsSatisfied())
			{
				return true;
			}
			if (!bInfinite && FPlatformTime::Seconds() >= Deadline)
			{
				return false;
			}
		}
	}

	void ClosePeer(uint32 PeerVirtualIp)
	{
		if (PeerVirtualIp == 0u)
		{
			return;
		}
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed)
			{
				return;
			}
			PeerIdByVirtualIp.Remove(PeerVirtualIp);
		}
		const int32 LocalHandle = Handle;
		ProxyWebRTCAsync([LocalHandle, PeerVirtualIp]()
		{
#if PLATFORM_WASM
			wasm_webrtc_close_peer(LocalHandle, PeerVirtualIp);
#endif
		});
	}

	void Close()
	{
		bool bShouldNotifyJs = false;
		{
			FScopeLock Lock(&QueueMutex);
			if (!bClosed)
			{
				bClosed = true;
				State.store(-1, std::memory_order_release);
				TxRing.Clear();
				RxRing.Clear();
				PeerIdByVirtualIp.Empty();
				bShouldNotifyJs = true;
			}
		}
		if (bShouldNotifyJs)
		{
			UnregisterWebRTCChannel(Handle);
			SignalAllWaiters();
			const int32 ClosingHandle = Handle;
			ProxyWebRTCAsync([ClosingHandle]()
			{
#if PLATFORM_WASM
				wasm_webrtc_close_direct(ClosingHandle);
#endif
			});
		}
	}

	// --- Browser Main Thread handlers ---

	void OpenClientOnMainThread(const TArray<ANSICHAR>& PeerUtf8, uint32 TargetIp, int32 TargetPort)
	{
		RegisterWebRTCChannel(Handle, AsShared());
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				UnregisterWebRTCChannel(Handle);
				return;
			}
		}
#if PLATFORM_WASM
		if (!wasm_webrtc_open_client(Handle, WebRTCAddressOf(PeerUtf8.GetData()), TargetIp, TargetPort))
		{
			OnPeerEventOnMainThread(WebRTCEvent_FatalError, TargetIp, TargetPort, nullptr, 0);
		}
#else
		OnPeerEventOnMainThread(WebRTCEvent_FatalError, TargetIp, TargetPort, nullptr, 0);
#endif
	}

	void OpenHostOnMainThread(const TArray<ANSICHAR>& RoomUtf8, int32 Port, int32 MaxBacklog)
	{
		RegisterWebRTCChannel(Handle, AsShared());
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				UnregisterWebRTCChannel(Handle);
				return;
			}
		}
#if PLATFORM_WASM
		if (!wasm_webrtc_open_host(Handle, WebRTCAddressOf(RoomUtf8.GetData()), Port, MaxBacklog))
		{
			OnPeerEventOnMainThread(WebRTCEvent_FatalError, 0u, Port, nullptr, 0);
		}
#else
		OnPeerEventOnMainThread(WebRTCEvent_FatalError, 0u, Port, nullptr, 0);
#endif
	}

	void DrainOnMainThread()
	{
		bDrainQueued.store(false, std::memory_order_release);
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0)
			{
				return;
			}
		}
		bool bFreedTxSpace = false;
		for (;;)
		{
			if (PendingTx.Data.Num() == 0)
			{
				FScopeLock Lock(&QueueMutex);
				if (bClosed || State.load(std::memory_order_acquire) < 0)
				{
					break;
				}
				if (!TxRing.Pop(PendingTx))
				{
					break;
				}
				bFreedTxSpace = true;
			}
#if PLATFORM_WASM
			const int32 Code = wasm_webrtc_send_direct(
				Handle,
				PendingTx.DestVirtualIp,
				WebRTCAddressOf(PendingTx.Data.GetData()),
				PendingTx.Data.Num());
#else
			const int32 Code = -1;
#endif
			if (Code >= 0)
			{
				PendingTx.Data.Reset();
				continue;
			}
			if (Code == -2)
			{
				// DataChannel backpressure (> 256 KiB) or peer still opening; onbufferedamountlow/onopen resumes drain.
				break;
			}
			if (Code == -3 || Code == -4)
			{
				// Oversized datagram (-3) or unknown/closed remote peer in host mode (-4): drop unreliable datagram and continue.
				PendingTx.Data.Reset();
				continue;
			}
			// Terminal socket error (-1).
			PendingTx.Data.Reset();
			OnPeerEventOnMainThread(WebRTCEvent_FatalError, 0u, 0, nullptr, 0);
			break;
		}
		if (bFreedTxSpace)
		{
			SignalTxReady();
		}
	}

	double BeginRxOnMainThread(uint32 SourceVirtualIp, int32 SourcePort, int32 Size)
	{
		if (Size <= 0 || Size > FSocketWebRTC::MaxDatagramSize)
		{
			return -1.0;
		}
		{
			FScopeLock Lock(&QueueMutex);
			if (bClosed || State.load(std::memory_order_acquire) < 0 || !RxRing.CanPush(Size))
			{
				return -1.0;
			}
		}
		PendingRx.SourceVirtualIp = SourceVirtualIp;
		PendingRx.SourcePort = SourcePort;
		PendingRx.Data.SetNumUninitialized(Size, EAllowShrinking::No);
		return WebRTCAddressOf(PendingRx.Data.GetData());
	}

	void CommitRxOnMainThread()
	{
		bool bPushed = false;
		{
			FScopeLock Lock(&QueueMutex);
			if (!bClosed && State.load(std::memory_order_acquire) >= 0 && PendingRx.Data.Num() > 0)
			{
				bPushed = RxRing.PushMove(MoveTemp(PendingRx));
			}
			PendingRx.Data.Reset();
		}
		if (bPushed && RxReadyEvent)
		{
			RxReadyEvent->Trigger();
		}
	}

	double GetPeerIdBufOnMainThread(int32 Len)
	{
		if (Len <= 0 || Len > 256)
		{
			return -1.0;
		}
		ScratchPeerIdBuf.SetNumUninitialized(Len, EAllowShrinking::No);
		return WebRTCAddressOf(ScratchPeerIdBuf.GetData());
	}

	void OnPeerEventOnMainThread(int32 EventKind, uint32 PeerVirtualIp, int32 PeerPort, const ANSICHAR* PeerIdUtf8, int32 PeerIdLen)
	{
		if (EventKind == WebRTCEvent_FatalError)
		{
			{
				FScopeLock Lock(&QueueMutex);
				State.store(-1, std::memory_order_release);
				TxRing.Clear();
				RxRing.Clear();
			}
			PendingTx.Data.Reset();
			PendingRx.Data.Reset();
			UnregisterWebRTCChannel(Handle);
#if PLATFORM_WASM
			wasm_webrtc_close_direct(Handle);
#endif
			SignalAllWaiters();
			return;
		}

		if (EventKind == WebRTCEvent_PeerConnected)
		{
			FString PeerId;
			if (PeerIdUtf8 && PeerIdLen > 0)
			{
				const FUTF8ToTCHAR Converted(PeerIdUtf8, PeerIdLen);
				PeerId = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			}
			{
				FScopeLock Lock(&QueueMutex);
				if (bClosed || State.load(std::memory_order_acquire) < 0)
				{
					return;
				}
				if (PeerVirtualIp != 0u && !PeerId.IsEmpty())
				{
					PeerIdByVirtualIp.Add(PeerVirtualIp, PeerId);
				}
				State.store(2, std::memory_order_release);
			}
			UE_LOG(LogWasmWebRTCNet, Log, TEXT("WebRTC DataChannel 'ue-net' open for peer %s (virtual IP 0x%08X:%d)"),
				*PeerId, PeerVirtualIp, PeerPort);
			SignalTxReady();
			DrainOnMainThread();
			return;
		}

		if (EventKind == WebRTCEvent_PeerDisconnected)
		{
			bool bHost = false;
			{
				FScopeLock Lock(&QueueMutex);
				bHost = bHostMode;
				if (bHost)
				{
					PeerIdByVirtualIp.Remove(PeerVirtualIp);
				}
			}
			UE_LOG(LogWasmWebRTCNet, Log, TEXT("WebRTC peer disconnected (virtual IP 0x%08X:%d, host=%d)"),
				PeerVirtualIp, PeerPort, bHost ? 1 : 0);
			if (!bHost)
			{
				// In client mode, losing the host peer is terminal -> SE_ENOTCONN.
				OnPeerEventOnMainThread(WebRTCEvent_FatalError, PeerVirtualIp, PeerPort, nullptr, 0);
			}
			return;
		}

		if (EventKind == WebRTCEvent_SocketReady)
		{
			{
				FScopeLock Lock(&QueueMutex);
				if (bClosed || State.load(std::memory_order_acquire) < 0)
				{
					return;
				}
				State.store(2, std::memory_order_release);
			}
			SignalTxReady();
			DrainOnMainThread();
		}
	}

private:
	void MarkFailedLocal()
	{
		{
			FScopeLock Lock(&QueueMutex);
			State.store(-1, std::memory_order_release);
			TxRing.Clear();
			RxRing.Clear();
		}
		UnregisterWebRTCChannel(Handle);
		SignalAllWaiters();
	}

	void SignalTxReady()
	{
		if (TxDrainEvent)
		{
			TxDrainEvent->Trigger();
		}
		if (ReadOrWriteWaiters.load(std::memory_order_acquire) > 0 && RxReadyEvent)
		{
			RxReadyEvent->Trigger();
		}
	}

	void SignalAllWaiters()
	{
		if (RxReadyEvent)
		{
			RxReadyEvent->Trigger();
		}
		if (TxDrainEvent)
		{
			TxDrainEvent->Trigger();
		}
	}

	const int32 Handle;
	mutable FCriticalSection QueueMutex;
	FWebRTCTxRing TxRing;
	FWebRTCRxRing RxRing;
	TMap<uint32, FString> PeerIdByVirtualIp;
	bool bOpenRequested = false;
	bool bHostMode = false;
	bool bClosed = false;

	std::atomic<int32> State{ 0 };
	std::atomic<bool> bDrainQueued{ false };
	std::atomic<int32> ReadOrWriteWaiters{ 0 };

	FEvent* RxReadyEvent = nullptr;
	FEvent* TxDrainEvent = nullptr;

	// Browser main thread only.
	FWebRTCTxPacket PendingTx;
	FWebRTCRxPacket PendingRx;
	TArray<uint8> ScratchPeerIdBuf;
};

#if PLATFORM_WASM
extern "C" EMSCRIPTEN_KEEPALIVE double wasm_webrtc_peer_id_buf(int32 Handle, int32 Len)
{
	if (TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel = FindWebRTCChannel(Handle))
	{
		return Channel->GetPeerIdBufOnMainThread(Len);
	}
	return -1.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE double wasm_webrtc_begin_rx(int32 Handle, uint32 SourceVirtualIp, int32 SourcePort, int32 Size)
{
	if (TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel = FindWebRTCChannel(Handle))
	{
		return Channel->BeginRxOnMainThread(SourceVirtualIp, SourcePort, Size);
	}
	return -1.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void wasm_webrtc_commit_rx(int32 Handle)
{
	if (TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel = FindWebRTCChannel(Handle))
	{
		Channel->CommitRxOnMainThread();
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void wasm_webrtc_on_peer_event(int32 Handle, int32 EventKind, uint32 PeerVirtualIp, int32 PeerPort, double PeerIdPtr, int32 PeerIdLen)
{
	if (TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel = FindWebRTCChannel(Handle))
	{
		const ANSICHAR* PeerIdUtf8 = PeerIdPtr > 0.0 ? reinterpret_cast<const ANSICHAR*>(static_cast<UPTRINT>(PeerIdPtr)) : nullptr;
		Channel->OnPeerEventOnMainThread(EventKind, PeerVirtualIp, PeerPort, PeerIdUtf8, PeerIdLen);
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void wasm_webrtc_on_tx_ready(int32 Handle)
{
	if (TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel = FindWebRTCChannel(Handle))
	{
		Channel->DrainOnMainThread();
	}
}
#endif

// --- FSocketWebRTC ---

FSocketWebRTC::FSocketWebRTC(FSocketSubsystemWebRTC& InSubsystem, const FString& InSocketDescription)
	: FSocket(SOCKTYPE_Datagram, InSocketDescription, FInternetAddrWebRTC::GetWebRTCProtocolName())
	, SocketSubsystem(InSubsystem)
	, Handle(GNextWebRTCHandle.fetch_add(1, std::memory_order_relaxed))
{
	Channel = MakeShared<FWebRTCSocketChannel, ESPMode::ThreadSafe>(Handle);
	LocalAddress.SetAnyAddress();
}

FSocketWebRTC::~FSocketWebRTC()
{
	Close();
}

bool FSocketWebRTC::ApplyResult(int32 Code)
{
	// Terminal WebRTC disconnect/failure returns SE_ENOTCONN (never SE_ECONNRESET)
	// so UIpNetDriver::TickDispatch does not spin in an infinite receive-drain loop.
	if (Code == -1 && Channel.IsValid())
	{
		Channel->Close();
		Channel.Reset();
	}
	FSocketSubsystemWebRTC::SetLastError(
		Code >= 0 ? SE_NO_ERROR :
		Code == -2 ? SE_EWOULDBLOCK :
		Code == -3 ? SE_EMSGSIZE :
		SE_ENOTCONN);
	return Code >= 0;
}

bool FSocketWebRTC::Close()
{
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	int32 PortToRelease = 0;
	{
		FScopeLock Lock(&Mutex);
		LocalChannel = MoveTemp(Channel);
		if (bClaimedExplicitPort)
		{
			PortToRelease = BoundPort;
			bClaimedExplicitPort = false;
		}
		BoundPort = 0;
		bIsListening = false;
		ConnectedPeer.Reset();
	}
	if (PortToRelease > 0)
	{
		SocketSubsystem.ReleasePort(PortToRelease);
	}
	if (LocalChannel.IsValid())
	{
		LocalChannel->Close();
	}
	return true;
}

bool FSocketWebRTC::Bind(const FInternetAddr& Addr)
{
	FScopeLock Lock(&Mutex);
	if (!Channel.IsValid())
	{
		FSocketSubsystemWebRTC::SetLastError(SE_ENOTCONN);
		return false;
	}

	const int32 RequestedPort = Addr.GetPort();
	if (RequestedPort < 0 || RequestedPort > 65535)
	{
		FSocketSubsystemWebRTC::SetLastError(SE_EINVAL);
		return false;
	}

	if (bClaimedExplicitPort && BoundPort > 0)
	{
		SocketSubsystem.ReleasePort(BoundPort);
		bClaimedExplicitPort = false;
	}

	if (RequestedPort > 0)
	{
		if (!SocketSubsystem.ClaimPort(RequestedPort))
		{
			FSocketSubsystemWebRTC::SetLastError(SE_EADDRINUSE);
			return false;
		}
		BoundPort = RequestedPort;
		bClaimedExplicitPort = true;
	}
	else
	{
		BoundPort = 49152 + (Handle % 16384);
	}

	if (Addr.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
	{
		LocalAddress = static_cast<const FInternetAddrWebRTC&>(Addr);
		if (!LocalAddress.IsValid())
		{
			LocalAddress.SetAnyAddress();
		}
	}
	else
	{
		LocalAddress.SetAnyAddress();
	}
	LocalAddress.SetPort(BoundPort);

	FSocketSubsystemWebRTC::SetLastError(SE_NO_ERROR);
	return true;
}

bool FSocketWebRTC::Connect(const FInternetAddr& Addr)
{
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	FInternetAddrWebRTC TargetAddr;
	{
		FScopeLock Lock(&Mutex);
		if (!Channel.IsValid() || bIsListening)
		{
			FSocketSubsystemWebRTC::SetLastError(bIsListening ? SE_EISCONN : SE_ENOTCONN);
			return false;
		}
		if (Addr.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
		{
			TargetAddr = static_cast<const FInternetAddrWebRTC&>(Addr);
		}
		else
		{
			uint32 RawIp = 0u;
			Addr.GetIp(RawIp);
			TargetAddr.SetIp(RawIp);
			TargetAddr.SetPort(Addr.GetPort());
		}
		if (!TargetAddr.IsValid())
		{
			FSocketSubsystemWebRTC::SetLastError(SE_EADDRNOTAVAIL);
			return false;
		}
		ConnectedPeer = MakeShared<FInternetAddrWebRTC>(TargetAddr);
		LocalChannel = Channel;
	}

	if (!LocalChannel->StartClient(TargetAddr))
	{
		FSocketSubsystemWebRTC::SetLastError(SE_ENOTCONN);
		return false;
	}
	FSocketSubsystemWebRTC::SetLastError(SE_NO_ERROR);
	return true;
}

bool FSocketWebRTC::Listen(int32 MaxBacklog)
{
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	FString HostRoomId;
	int32 ListenPort = 0;
	{
		FScopeLock Lock(&Mutex);
		if (!Channel.IsValid())
		{
			FSocketSubsystemWebRTC::SetLastError(SE_ENOTCONN);
			return false;
		}
		if (BoundPort <= 0)
		{
			BoundPort = 7777;
			LocalAddress.SetPort(BoundPort);
		}
		bIsListening = true;
		ListenPort = BoundPort;
		HostRoomId = RoomId;
		LocalChannel = Channel;
	}

	if (!LocalChannel->StartHost(HostRoomId, ListenPort, FMath::Max(1, MaxBacklog)))
	{
		FSocketSubsystemWebRTC::SetLastError(SE_ENOTCONN);
		return false;
	}
	UE_LOG(LogWasmWebRTCNet, Log, TEXT("WasmWebRTCNet browser P2P listen server registered on virtual port %d (room='%s')"),
		ListenPort, *HostRoomId);
	FSocketSubsystemWebRTC::SetLastError(SE_NO_ERROR);
	return true;
}

bool FSocketWebRTC::WaitForPendingConnection(bool& bHasPendingConnection, const FTimespan& WaitTime)
{
	bHasPendingConnection = false;
	return false;
}

bool FSocketWebRTC::HasPendingData(uint32& PendingDataSize)
{
	FScopeLock Lock(&Mutex);
	PendingDataSize = 0;
	const int32 Bytes = Channel.IsValid() ? Channel->PendingBytes() : -1;
	if (!ApplyResult(Bytes))
	{
		return false;
	}
	PendingDataSize = static_cast<uint32>(Bytes);
	return Bytes > 0;
}

bool FSocketWebRTC::SendTo(const uint8* Data, int32 Count, int32& BytesSent, const FInternetAddr& Destination)
{
	BytesSent = 0;
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	uint32 DestVirtualIp = 0u;
	bool bNeedClientStart = false;
	FInternetAddrWebRTC StartTarget;

	{
		FScopeLock Lock(&Mutex);
		if (!Channel.IsValid())
		{
			return ApplyResult(-1);
		}
		LocalChannel = Channel;
		if (Destination.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
		{
			const FInternetAddrWebRTC& DestWebRTC = static_cast<const FInternetAddrWebRTC&>(Destination);
			DestVirtualIp = DestWebRTC.GetVirtualIp();
			if (!bIsListening && !ConnectedPeer.IsValid())
			{
				StartTarget = DestWebRTC;
				ConnectedPeer = MakeShared<FInternetAddrWebRTC>(DestWebRTC);
				bNeedClientStart = true;
			}
		}
		else
		{
			Destination.GetIp(DestVirtualIp);
			if (!bIsListening && !ConnectedPeer.IsValid())
			{
				StartTarget.SetIp(DestVirtualIp);
				StartTarget.SetPort(Destination.GetPort());
				ConnectedPeer = MakeShared<FInternetAddrWebRTC>(StartTarget);
				bNeedClientStart = true;
			}
		}
		if (DestVirtualIp == 0u)
		{
			FSocketSubsystemWebRTC::SetLastError(SE_EADDRNOTAVAIL);
			return false;
		}
	}

	if (bNeedClientStart && !LocalChannel->StartClient(StartTarget))
	{
		FScopeLock Lock(&Mutex);
		return ApplyResult(-1);
	}

	const int32 Code = LocalChannel->EnqueueSend(DestVirtualIp, Data, Count);
	{
		FScopeLock Lock(&Mutex);
		if (!ApplyResult(Code))
		{
			return false;
		}
	}
	BytesSent = Code;
	return true;
}

bool FSocketWebRTC::Send(const uint8* Data, int32 Count, int32& BytesSent)
{
	BytesSent = 0;
	TSharedPtr<FInternetAddrWebRTC> PeerCopy;
	{
		FScopeLock Lock(&Mutex);
		PeerCopy = ConnectedPeer;
	}
	if (!PeerCopy.IsValid())
	{
		FScopeLock Lock(&Mutex);
		return ApplyResult(-1);
	}
	return SendTo(Data, Count, BytesSent, *PeerCopy);
}

bool FSocketWebRTC::RecvFrom(uint8* Data, int32 BufferSize, int32& BytesRead, FInternetAddr& Source, ESocketReceiveFlags::Type Flags)
{
	BytesRead = 0;
	if (Flags != ESocketReceiveFlags::None && Flags != ESocketReceiveFlags::Peek)
	{
		FSocketSubsystemWebRTC::SetLastError(SE_EOPNOTSUPP);
		return false;
	}

	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	{
		FScopeLock Lock(&Mutex);
		if (!Channel.IsValid())
		{
			return ApplyResult(-1);
		}
		LocalChannel = Channel;
	}

	const int32 Code = LocalChannel->Receive(Data, BufferSize, Source, Flags == ESocketReceiveFlags::Peek);
	{
		FScopeLock Lock(&Mutex);
		if (!ApplyResult(Code))
		{
			return false;
		}
	}
	BytesRead = Code;
	return true;
}

bool FSocketWebRTC::Recv(uint8* Data, int32 BufferSize, int32& BytesRead, ESocketReceiveFlags::Type Flags)
{
	FInternetAddrWebRTC Source;
	return RecvFrom(Data, BufferSize, BytesRead, Source, Flags);
}

bool FSocketWebRTC::Wait(ESocketWaitConditions::Type Condition, FTimespan WaitTime)
{
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	{
		FScopeLock Lock(&Mutex);
		LocalChannel = Channel;
	}
	if (!LocalChannel.IsValid())
	{
		FSocketSubsystemWebRTC::SetLastError(SE_ENOTCONN);
		return true;
	}
	return LocalChannel->Wait(Condition, WaitTime);
}

ESocketConnectionState FSocketWebRTC::GetConnectionState()
{
	FScopeLock Lock(&Mutex);
	if (!Channel.IsValid())
	{
		return SCS_ConnectionError;
	}
	const int32 CurrentState = Channel->GetState();
	if (CurrentState < 0)
	{
		Channel->Close();
		Channel.Reset();
		return SCS_ConnectionError;
	}
	return CurrentState == 2 ? SCS_Connected : SCS_NotConnected;
}

void FSocketWebRTC::GetAddress(FInternetAddr& OutAddr)
{
	FScopeLock Lock(&Mutex);
	if (OutAddr.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
	{
		static_cast<FInternetAddrWebRTC&>(OutAddr) = LocalAddress;
	}
	else
	{
		OutAddr.SetIp(LocalAddress.GetVirtualIp());
		OutAddr.SetPort(BoundPort);
	}
}

bool FSocketWebRTC::GetPeerAddress(FInternetAddr& OutAddr)
{
	FScopeLock Lock(&Mutex);
	if (!ConnectedPeer.IsValid())
	{
		return false;
	}
	if (OutAddr.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
	{
		static_cast<FInternetAddrWebRTC&>(OutAddr) = *ConnectedPeer;
	}
	else
	{
		OutAddr.SetIp(ConnectedPeer->GetVirtualIp());
		OutAddr.SetPort(ConnectedPeer->GetPort());
	}
	return true;
}

int32 FSocketWebRTC::GetPortNo()
{
	FScopeLock Lock(&Mutex);
	return BoundPort;
}

void FSocketWebRTC::SetRoomId(const FString& InRoomId)
{
	FScopeLock Lock(&Mutex);
	RoomId = InRoomId;
}

bool FSocketWebRTC::ClosePeer(const FInternetAddr& RemoteAddr)
{
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> LocalChannel;
	uint32 PeerVirtualIp = 0u;
	bool bHost = false;
	{
		FScopeLock Lock(&Mutex);
		LocalChannel = Channel;
		bHost = bIsListening;
	}
	if (!LocalChannel.IsValid())
	{
		return false;
	}
	if (RemoteAddr.GetProtocolType() == FInternetAddrWebRTC::GetWebRTCProtocolName())
	{
		PeerVirtualIp = static_cast<const FInternetAddrWebRTC&>(RemoteAddr).GetVirtualIp();
	}
	else
	{
		RemoteAddr.GetIp(PeerVirtualIp);
	}
	if (bHost)
	{
		LocalChannel->ClosePeer(PeerVirtualIp);
	}
	else
	{
		Close();
	}
	return true;
}

bool FSocketWebRTC::IsReadable() const
{
	FScopeLock Lock(&Mutex);
	return !Channel.IsValid() || Channel->IsReadable();
}

bool FSocketWebRTC::IsWritable() const
{
	FScopeLock Lock(&Mutex);
	return !Channel.IsValid() || Channel->IsWritable();
}

bool FSocketWebRTC::HasError() const
{
	FScopeLock Lock(&Mutex);
	return !Channel.IsValid() || Channel->HasError();
}
