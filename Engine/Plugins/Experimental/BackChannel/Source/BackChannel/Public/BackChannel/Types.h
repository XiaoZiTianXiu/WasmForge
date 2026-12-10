// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

class IBackChannelConnection;
class IBackChannelPacket;

struct FBackChannelPacketType
{
	FBackChannelPacketType(char A, char B, char C, char D)
		: ID{ A,B,C,D }
	{
		FMemory::Memzero(ID);
	}
	char ID[4];
};


DECLARE_MULTICAST_DELEGATE_OneParam(FBackChannelRouteDelegate, IBackChannelPacket&)

template <class ObjectType>
using TBackChannelSharedPtr = TSharedPtr<ObjectType, ESPMode::ThreadSafe>;
