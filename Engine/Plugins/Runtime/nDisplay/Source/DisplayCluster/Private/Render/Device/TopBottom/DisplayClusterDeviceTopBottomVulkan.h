// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Device/DisplayClusterDeviceBase.h"

/**
 * Top-bottom passive stereoscopic device (Vulkan RHI)
 */
class FDisplayClusterDeviceTopBottomVulkan
	: public FDisplayClusterDeviceBase
{
public:
	FDisplayClusterDeviceTopBottomVulkan();
	virtual ~FDisplayClusterDeviceTopBottomVulkan() = default;

protected:
	virtual FDisplayClusterPresentationBase* CreatePresentationObject(FViewport* const Viewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& SyncPolicy) override;
};
