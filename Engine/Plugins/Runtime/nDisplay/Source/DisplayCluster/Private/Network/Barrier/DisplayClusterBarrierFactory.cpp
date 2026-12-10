// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Network/Barrier/DisplayClusterBarrierFactory.h"
#include "Network/Barrier/DisplayClusterBarrier.h"

#include "Misc/DisplayClusterLog.h"


IDisplayClusterBarrier* FDisplayClusterBarrierFactory::CreateBarrier(const FString& BarrierId, const TSet<FString>& CallerIds, const uint32 Timeout)
{
	UE_LOGF(LogDisplayClusterBarrier, Log, "Instantiating unique barrier '%ls': Threads=%d, Timeout=%u ms", *BarrierId, CallerIds.Num(), Timeout);
	return new FDisplayClusterBarrier(BarrierId, CallerIds, Timeout);
}
