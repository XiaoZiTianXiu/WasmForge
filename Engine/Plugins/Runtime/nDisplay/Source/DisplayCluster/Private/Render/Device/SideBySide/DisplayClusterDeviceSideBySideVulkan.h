// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Device/DisplayClusterDeviceBase.h"

/**
 * Side-by-side passive stereoscopic device (Vulkan RHI)
 */
class FDisplayClusterDeviceSideBySideVulkan
	: public FDisplayClusterDeviceBase
{
public:
	FDisplayClusterDeviceSideBySideVulkan();
	virtual ~FDisplayClusterDeviceSideBySideVulkan() = default;

protected:
	virtual FDisplayClusterPresentationBase* CreatePresentationObject(FViewport* const Viewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& SyncPolicy) override;
};
