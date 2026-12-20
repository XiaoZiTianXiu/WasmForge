// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "SocketSubsystem.h"

class FSocketWebRTC;

/**
 * ISocketSubsystem backed by browser WebRTC unreliable RTCDataChannels ("ue-net").
 * Registered under "WASM_WEBRTC", supports IsSocketWaitSupported() == true,
 * webrtc://<RoomOrPeerId> resolution, and browser P2P listen server port binding.
 */
class FSocketSubsystemWebRTC final : public ISocketSubsystem
{
public:
	FSocketSubsystemWebRTC() = default;
	virtual ~FSocketSubsystemWebRTC() override;

	//~ Begin ISocketSubsystem Interface
	virtual bool Init(FString& Error) override;
	virtual void Shutdown() override;
	virtual FSocket* CreateSocket(const FName& SocketType, const FString& SocketDescription, const FName& ProtocolName) override;
	virtual FResolveInfoCached* CreateResolveInfoCached(TSharedPtr<FInternetAddr> Addr) const override;
	virtual void DestroySocket(FSocket* Socket) override;
	virtual FAddressInfoResult GetAddressInfo(const TCHAR* HostName, const TCHAR* ServiceName = nullptr,
		EAddressInfoFlags QueryFlags = EAddressInfoFlags::Default,
		const FName ProtocolTypeName = NAME_None,
		ESocketType SocketType = ESocketType::SOCKTYPE_Unknown) override;
	virtual TSharedPtr<FInternetAddr> GetAddressFromString(const FString& InAddress) override;
	virtual bool RequiresChatDataBeSeparate() override;
	virtual bool RequiresEncryptedPackets() override;
	virtual bool GetHostName(FString& HostName) override;
	virtual TSharedRef<FInternetAddr> CreateInternetAddr() override;
	virtual TSharedRef<FInternetAddr> CreateInternetAddr(const FName ProtocolType) override;
	virtual bool HasNetworkDevice() override;
	virtual const TCHAR* GetSocketAPIName() const override;
	virtual ESocketErrors GetLastErrorCode() override;
	virtual ESocketErrors TranslateErrorCode(int32 Code) override;
	virtual bool GetLocalAdapterAddresses(TArray<TSharedPtr<FInternetAddr>>& OutAddresses) override;
	virtual TArray<TSharedRef<FInternetAddr>> GetLocalBindAddresses() override;
	virtual TSharedRef<FInternetAddr> GetLocalBindAddr(FOutputDevice& Out) override;
	virtual TSharedRef<FInternetAddr> GetLocalHostAddr(FOutputDevice& Out, bool& bCanBindAll) override;
	virtual bool IsSocketWaitSupported() const override { return true; }
	virtual bool IsSocketRecvMultiSupported() const override { return false; }
	virtual void QuerySocketStateMany(TArrayView<FSocket*> Sockets, TArray<ESocketStateFlags>& InOutSocketStates, FTimespan WaitTime) const override;
	//~ End ISocketSubsystem Interface

	static void SetLastError(ESocketErrors Error);

	/** Tracks locally bound non-zero ports so multiple listen sockets do not collide. */
	bool ClaimPort(int32 Port);
	void ReleasePort(int32 Port);

private:
	mutable FCriticalSection PortsLock;
	TSet<int32> BoundPorts;
};
