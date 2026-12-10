// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Discovery/Communication/DiscoveryCommunication.h"

DEFINE_LOG_CATEGORY(LogCPSDiscoveryCommunication)

const uint16 FDiscoveryCommunication::MulticastPort = 27838; // According to the specification
const FString FDiscoveryCommunication::MulticastAddress = TEXT("239.255.137.139"); // According to the specification
FDiscoveryCommunication::FDiscoveryCommunication()
    : SynchronizedReceiver(FRunnerType::FOnProcess::CreateRaw(this, &FDiscoveryCommunication::OnProcessReceivedPacket))
{
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS

TProtocolResult<void> FDiscoveryCommunication::Start()
{
    CPS_CHECK_VOID_RESULT(Client.Init({ MulticastPort, MulticastAddress }, FOnSocketDataReceived::CreateRaw(this, &FDiscoveryCommunication::OnPacketArrived)));
    CPS_CHECK_VOID_RESULT(Client.Start());

    return ResultOk;
}

TProtocolResult<void> FDiscoveryCommunication::Stop()
{
    return Client.Stop();
}

void FDiscoveryCommunication::SendMessage(FDiscoveryPacket InMessage, const FString& InEndpoint)
{
    TProtocolResult<TArray<uint8>> SerializeResult = FDiscoveryPacket::Serialize(InMessage);

    if (SerializeResult.IsError())
    {
        UE_LOGF(LogCPSDiscoveryCommunication, Error, "Invalid message: %ls", *(SerializeResult.ClaimError().GetMessage()));
        return;
    }

    Client.SendMessage(SerializeResult.ClaimResult(), InEndpoint);
}

void FDiscoveryCommunication::SendMessage(FDiscoveryPacket InMessage, const FString& InEndpointIp, const uint16 InEndpointPort)
{
    SendMessage(MoveTemp(InMessage), InEndpointIp + TEXT(":") + FString::FromInt(InEndpointPort));
}

void FDiscoveryCommunication::SetReceiveHandler(FOnPacketReceived InReceiveHandler)
{
    OnPacketReceived = MoveTemp(InReceiveHandler);
}

void FDiscoveryCommunication::OnPacketArrived(const FArrayReaderPtr& InPayload, const FIPv4Endpoint& InEndpoint)
{
    const TArray<uint8>& Payload = *InPayload;

    TProtocolResult<FDiscoveryPacket> DeserializeResult = FDiscoveryPacket::Deserialize(Payload);
    if (DeserializeResult.IsError())
    {
        UE_LOGF(LogCPSDiscoveryCommunication, Error, "Invalid message: %ls", *(DeserializeResult.ClaimError().GetMessage()));
        return;
    }

    FDiscoveryPacket Packet = DeserializeResult.ClaimResult();
    SynchronizedReceiver.Add(MoveTemp(Packet));
}

void FDiscoveryCommunication::OnProcessReceivedPacket(FDiscoveryPacket InPacket)
{
    OnPacketReceived.ExecuteIfBound(MoveTemp(InPacket));
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
