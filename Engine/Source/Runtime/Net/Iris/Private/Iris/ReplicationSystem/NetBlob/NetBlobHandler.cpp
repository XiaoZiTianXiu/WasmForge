// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/ReplicationSystem/NetBlob/NetBlobHandler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetBlobHandler)

namespace UE::Net
{

const FName GNetError_UnsupportedNetBlob("Unsupported NetBlob type");

}

UNetBlobHandler::UNetBlobHandler()
: NetBlobType(UE::Net::InvalidNetBlobType)
{
}

UNetBlobHandler::~UNetBlobHandler()
{
}

void UNetBlobHandler::AddConnection(uint32 ConnectionId)
{
}

void UNetBlobHandler::RemoveConnection(uint32 ConnectionId)
{
}
