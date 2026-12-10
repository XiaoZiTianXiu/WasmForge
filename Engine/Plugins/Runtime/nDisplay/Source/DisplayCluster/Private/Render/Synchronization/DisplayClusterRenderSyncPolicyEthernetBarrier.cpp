// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Synchronization/DisplayClusterRenderSyncPolicyEthernetBarrier.h"
#include "DisplayClusterConfigurationStrings.h"


FName FDisplayClusterRenderSyncPolicyEthernetBarrier::GetName() const
{
	static const FName Policy = DisplayClusterConfigurationStrings::config::cluster::render_sync::EthernetBarrier;
	return Policy;
}

bool FDisplayClusterRenderSyncPolicyEthernetBarrier::SynchronizeClusterRendering(FRHIViewport* ViewportRHI, int32& InOutSyncInterval)
{
	// Wait unless the frame is rendered
	WaitForFrameCompletion(ViewportRHI);
	// Sync on the network barrier
	SyncOnBarrier();
	// Ask engine to present the frame
	return true;
}
