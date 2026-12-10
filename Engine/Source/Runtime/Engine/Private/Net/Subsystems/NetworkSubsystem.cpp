// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Subsystems/NetworkSubsystem.h"

#include "Net/NetworkGranularMemoryLogging.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetworkSubsystem)


void UNetworkSubsystem::Serialize(FArchive& Ar)
{
	if (Ar.IsCountingMemory())
	{
		GRANULAR_NETWORK_MEMORY_TRACKING_INIT(Ar, "UNetworkSubsystem::Serialize");

		GRANULAR_NETWORK_MEMORY_TRACKING_TRACK("GroupsManager", GroupsManager.CountBytes(Ar));
	}
}
