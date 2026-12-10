// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceStore.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Trace/StoreClient.h"

namespace UE::InsightsMCP::LiveTrace
{
namespace
{
	using UE::Trace::FStoreClient;

	/** The store as the messages name it: host:port. */
	FString StoreName(const FString& Host, uint16 Port)
	{
		return FString::Printf(TEXT("%s:%u"), *Host, static_cast<uint32>(Port));
	}

	/** Connects to ConnectHost:Port; Name is the store in the message when nothing answers. */
	TUniquePtr<FStoreClient> ConnectToStore(const FString& ConnectHost, uint16 Port, const FString& Name, FString& OutError)
	{
		TUniquePtr<FStoreClient> Client = FStoreClient::Create(*ConnectHost, Port);
		if (!Client.IsValid())
		{
			OutError = Port == TraceStorePort
				? FString::Printf(TEXT("No trace store answered at %s, the default store port of an UnrealTraceServer; trace_stop's store_port names another."), *Name)
				: FString::Printf(TEXT("No trace store answered at %s."), *Name);
		}
		return Client;
	}

	FString ConnectionLostError(const FString& Name)
	{
		return FString::Printf(TEXT("The trace store at %s closed the connection."), *Name);
	}

	/** The trace's file as the store lists it; false with the reason. Every answer of the client points into one buffer, which its next call reuses. */
	bool ReadTraceFile(const FString& Name, const FStoreClient& Client, FStoreTrace& InOutTrace, FString& OutError)
	{
		const FStoreClient::FTraceInfo* Info = Client.GetTraceInfoById(InOutTrace.TraceId);
		if (Info == nullptr)
		{
			OutError = Client.IsValid()
				? FString::Printf(TEXT("The trace store at %s does not list its trace %u."), *Name, InOutTrace.TraceId)
				: ConnectionLostError(Name);
			return false;
		}
		InOutTrace.FilePath = FString(Info->GetUri());
		if (InOutTrace.FilePath.IsEmpty())
		{
			OutError = FString::Printf(TEXT("The trace store at %s gives no file for its trace %u."), *Name, InOutTrace.TraceId);
			return false;
		}
		return true;
	}
}

EStoreLookup FindReceivingTrace(const FString& Host, uint16 Port, const FGuid& TraceGuid, FStoreTrace& OutTrace, FString& OutError)
{
	const FString Name = StoreName(Host, Port);
	TUniquePtr<FStoreClient> Client = ConnectToStore(Host, Port, Name, OutError);
	if (!Client.IsValid())
	{
		return EStoreLookup::Failed;
	}
	const uint32 Address = Client->GetStoreAddress();
	OutTrace.StoreAddress = Address != 0
		? FString::Printf(TEXT("%u.%u.%u.%u"), (Address >> 24) & 0xFF, (Address >> 16) & 0xFF, (Address >> 8) & 0xFF, Address & 0xFF)
		: FString();
	const FStoreClient::FSessionInfo* Session = Client->GetSessionInfoByGuid(TraceGuid);
	if (Session == nullptr)
	{
		if (!Client->IsValid())
		{
			OutError = ConnectionLostError(Name);
			return EStoreLookup::Failed;
		}
		OutError = FString::Printf(TEXT("The trace store at %s receives no trace %s: the trace went to another trace server, or to one that is not an UnrealTraceServer."),
			*Name, *TraceGuid.ToString(EGuidFormats::DigitsWithHyphens));
		return EStoreLookup::NotListed;
	}
	OutTrace.TraceId = Session->GetTraceId();
	OutTrace.bReceiving = true;
	return ReadTraceFile(Name, *Client, OutTrace, OutError) ? EStoreLookup::Found : EStoreLookup::Failed;
}

bool AwaitStoreTraceComplete(const FString& Host, uint16 Port, double WaitSeconds, const std::atomic<bool>& bAbandon, FStoreTrace& InOutTrace, FString& OutError)
{
	const FString Name = StoreName(Host, Port);
	TUniquePtr<FStoreClient> Client = ConnectToStore(InOutTrace.StoreAddress.IsEmpty() ? Host : InOutTrace.StoreAddress, Port, Name, OutError);
	if (!Client.IsValid())
	{
		return false;
	}
	const double EndSeconds = FPlatformTime::Seconds() + WaitSeconds;
	for (;;)
	{
		// The store answers an unknown session with an error and keeps the connection; it drops a session once both its
		// connection from the target and its file are closed (checked every 500 ms).
		const bool bHasSession = Client->GetSessionInfoByTraceId(InOutTrace.TraceId) != nullptr;
		if (!Client->IsValid())
		{
			OutError = ConnectionLostError(Name);
			return false;
		}
		if (!bHasSession)
		{
			InOutTrace.bReceiving = false;
			return ReadTraceFile(Name, *Client, InOutTrace, OutError);
		}
		if (bAbandon || FPlatformTime::Seconds() >= EndSeconds)
		{
			InOutTrace.bReceiving = true;
			return true;
		}
		FPlatformProcess::SleepNoStats(0.1f);
	}
}

} // namespace UE::InsightsMCP::LiveTrace
