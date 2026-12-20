// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "InternetAddrWebRTC.h"
#include "Sockets.h"
#include "Templates/SharedPointer.h"

class FSocketSubsystemWebRTC;
class FWebRTCSocketChannel;

/**
 * FSocket backed by unreliable, unordered WebRTC RTCDataChannel ("ue-net", { ordered: false, maxRetransmits: 0 }).
 *
 * Supports both:
 * - Client mode: connects to a remote room/peer via signaling and exchanges unreliable datagrams.
 * - Browser P2P Listen Server mode: Bind(Port) accepts non-zero ports and Listen(MaxBacklog) registers
 *   as host on the signaling service, accepting multiple remote browser clients whose incoming packets
 *   multiplex into the bound RX ring tagged with each client's FInternetAddrWebRTC.
 */
class FSocketWebRTC final : public FSocket
{
public:
	static constexpr int32 MaxDatagramSize = 16384;

	FSocketWebRTC(FSocketSubsystemWebRTC& InSubsystem, const FString& InSocketDescription);
	virtual ~FSocketWebRTC() override;

	//~ Begin FSocket Interface
	virtual bool Shutdown(ESocketShutdownMode Mode) override { return Close(); }
	virtual bool Close() override;
	virtual bool Bind(const FInternetAddr& Addr) override;
	virtual bool Connect(const FInternetAddr& Addr) override;
	virtual bool Listen(int32 MaxBacklog) override;
	virtual bool WaitForPendingConnection(bool& bHasPendingConnection, const FTimespan& WaitTime) override;
	virtual bool HasPendingData(uint32& PendingDataSize) override;
	virtual FSocket* Accept(const FString& InSocketDescription) override { return nullptr; }
	virtual FSocket* Accept(FInternetAddr& OutAddr, const FString& InSocketDescription) override { return nullptr; }
	virtual bool SendTo(const uint8* Data, int32 Count, int32& BytesSent, const FInternetAddr& Destination) override;
	virtual bool Send(const uint8* Data, int32 Count, int32& BytesSent) override;
	virtual bool RecvFrom(uint8* Data, int32 BufferSize, int32& BytesRead, FInternetAddr& Source, ESocketReceiveFlags::Type Flags = ESocketReceiveFlags::None) override;
	virtual bool Recv(uint8* Data, int32 BufferSize, int32& BytesRead, ESocketReceiveFlags::Type Flags = ESocketReceiveFlags::None) override;
	virtual bool Wait(ESocketWaitConditions::Type Condition, FTimespan WaitTime) override;
	virtual ESocketConnectionState GetConnectionState() override;
	virtual void GetAddress(FInternetAddr& OutAddr) override;
	virtual bool GetPeerAddress(FInternetAddr& OutAddr) override;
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
	virtual bool SetLinger(bool bShouldLinger = true, int32 Timeout = 0) override { return false; }
	virtual bool SetRecvErr(bool bUseErrorQueue = true) override { return false; }
	virtual bool SetSendBufferSize(int32 Size, int32& NewSize) override { NewSize = 256 * 1024; return true; }
	virtual bool SetReceiveBufferSize(int32 Size, int32& NewSize) override { NewSize = 256 * 1024; return true; }
	virtual int32 GetPortNo() override;
	//~ End FSocket Interface

	/** Sets the room identifier advertised when Listen() registers as a browser P2P host. */
	void SetRoomId(const FString& InRoomId);

	/** Closes one remote client's RTCPeerConnection (Host mode) or disconnects the client peer. */
	bool ClosePeer(const FInternetAddr& RemoteAddr);

	/** Readiness helpers for FSocketSubsystemWebRTC::QuerySocketStateMany. */
	bool IsReadable() const;
	bool IsWritable() const;
	bool HasError() const;

private:
	bool ApplyResult(int32 Code);

	FSocketSubsystemWebRTC& SocketSubsystem;
	mutable FCriticalSection Mutex;
	TSharedPtr<FWebRTCSocketChannel, ESPMode::ThreadSafe> Channel;
	int32 Handle = 0;
	int32 BoundPort = 0;
	bool bClaimedExplicitPort = false;
	bool bIsListening = false;
	FString RoomId;
	FInternetAddrWebRTC LocalAddress;
	TSharedPtr<FInternetAddrWebRTC> ConnectedPeer;
};
