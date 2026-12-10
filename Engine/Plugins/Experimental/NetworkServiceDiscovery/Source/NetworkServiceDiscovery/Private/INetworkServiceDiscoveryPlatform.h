// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NetworkServiceDiscoveryTypes.h"

namespace NetworkServiceDiscovery
{
	/** TXT keys a host may use to advertise the address it's reachable on for the interface
	 *  answering a query, for hosts that can't scope their A/AAAA set (Windows + VPN). Additive:
	 *  clients prefer these when present, else fall back to the resolved A/AAAA record. */
	inline constexpr const TCHAR* TxtKey_IPv4 = TEXT("ipv4");
	inline constexpr const TCHAR* TxtKey_IPv6 = TEXT("ipv6");

	/** Replace the resolved address with a same-family TXT hint when present. Never crosses
	 *  families (the platform picks the family from device capability), except to fill an empty
	 *  resolved address. */
	inline void ApplyResolvedAddressHint(FNetworkServiceInfo& Info)
	{
		const FString* HintV4 = Info.TxtRecord.Find(TxtKey_IPv4);
		const FString* HintV6 = Info.TxtRecord.Find(TxtKey_IPv6);
		if (HintV4 == nullptr && HintV6 == nullptr)
		{
			return;
		}

		const FString* Chosen = nullptr;
		if (Info.Address.IsEmpty())
		{
			Chosen = (HintV4 != nullptr) ? HintV4 : HintV6;
		}
		else if (Info.Address.Contains(TEXT(":")))
		{
			Chosen = HintV6;   // resolved IPv6 - only override with an IPv6 hint
		}
		else
		{
			Chosen = HintV4;   // resolved IPv4 - only override with an IPv4 hint
		}

		if (Chosen != nullptr && !Chosen->IsEmpty())
		{
			Info.Address = *Chosen;
		}
	}
}

/**
 * Internal platform abstraction for network service discovery.
 * Each platform provides a concrete implementation of this interface.
 */
class INetworkServiceDiscoveryPlatform
{
public:
	virtual ~INetworkServiceDiscoveryPlatform() = default;

	// --- Registration ---
	virtual bool RegisterService(const FString& ServiceName, const FString& ServiceType, int32 Port, const TMap<FString, FString>& TxtRecord) = 0;
	virtual void UnregisterService(const FString& ServiceName) = 0;
	virtual bool IsServiceRegistered(const FString& ServiceName) const = 0;

	// --- Discovery ---
	virtual bool StartDiscovery(const FString& ServiceType) = 0;
	virtual void StopDiscovery() = 0;
	virtual bool IsDiscovering() const = 0;
	virtual void ResolveService(const FNetworkServiceInfo& Service) = 0;
	virtual TArray<FNetworkServiceInfo> GetDiscoveredServices() const = 0;

	// --- Delegates ---
	FOnServiceFound OnServiceFoundDelegate;
	FOnServiceLost OnServiceLostDelegate;
	FOnServiceResolved OnServiceResolvedDelegate;
	FOnServiceRegistered OnServiceRegisteredDelegate;
	FOnDiscoveryError OnDiscoveryErrorDelegate;
};
