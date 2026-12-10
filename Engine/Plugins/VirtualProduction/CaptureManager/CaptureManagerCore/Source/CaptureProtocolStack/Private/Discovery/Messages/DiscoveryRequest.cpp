// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Discovery/Messages/DiscoveryRequest.h"
#include "Containers/ArrayView.h"

namespace UE::CaptureManager
{

const uint32 FDiscoveryRequest::PayloadSize = 0;

TProtocolResult<FDiscoveryRequest> FDiscoveryRequest::Deserialize(const FDiscoveryPacket& InPacket)
{
	if (InPacket.GetMessageType() != FDiscoveryPacket::EMessageType::Request)
	{
		return FCaptureProtocolError(TEXT("Invalid request arrived"));
	}

	if (InPacket.GetPayload().Num() != PayloadSize)
	{
		return FCaptureProtocolError(TEXT("Invalid number of bytes"));
	}

	return FDiscoveryRequest();
}

TProtocolResult<FDiscoveryPacket> FDiscoveryRequest::Serialize(const FDiscoveryRequest& InRequest)
{
	return FDiscoveryPacket(FDiscoveryPacket::EMessageType::Request, TArray<uint8>());
}

}