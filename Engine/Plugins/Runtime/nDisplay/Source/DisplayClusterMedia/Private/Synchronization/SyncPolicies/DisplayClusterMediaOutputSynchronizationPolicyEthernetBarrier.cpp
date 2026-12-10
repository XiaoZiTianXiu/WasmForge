// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Synchronization/DisplayClusterMediaOutputSynchronizationPolicyEthernetBarrier.h"


FDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierHandler::FDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierHandler(UDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrier* InPolicyObject)
	: Super(InPolicyObject)
{

}

TSubclassOf<UDisplayClusterMediaOutputSynchronizationPolicy> FDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierHandler::GetPolicyClass() const
{
	return UDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrier::StaticClass();
}

void FDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierHandler::Synchronize()
{
	// Just sync on the barrier
	SyncThreadOnBarrier();
}

TSharedPtr<IDisplayClusterMediaOutputSynchronizationPolicyHandler> UDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrier::GetHandler()
{
	if (!Handler)
	{
		Handler = MakeShared<FDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierHandler>(this);
	}

	return Handler;
}
