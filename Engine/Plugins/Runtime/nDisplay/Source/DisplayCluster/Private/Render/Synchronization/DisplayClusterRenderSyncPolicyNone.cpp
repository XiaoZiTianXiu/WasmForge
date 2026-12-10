// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Synchronization/DisplayClusterRenderSyncPolicyNone.h"

#include "Misc/DisplayClusterLog.h"
#include "DisplayClusterConfigurationStrings.h"


bool FDisplayClusterRenderSyncPolicyNone::SynchronizeClusterRendering(FRHIViewport* ViewportRHI, int32& InOutSyncInterval)
{
	// Override sync interval with 0 to show a frame ASAP. We don't care about tearing in this policy.
	InOutSyncInterval = 0;
	// Tell a caller that it still needs to present a frame
	return true;
}

FName FDisplayClusterRenderSyncPolicyNone::GetName() const
{
	static const FName NonePolicy = FName(DisplayClusterConfigurationStrings::config::cluster::render_sync::None);
	return NonePolicy;
}
