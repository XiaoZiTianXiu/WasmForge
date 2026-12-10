// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Device/DisplayClusterDeviceBase.h"

/**
 * Monoscopic render device (DirectX 11)
 */
class FDisplayClusterDeviceMonoscopicDX11
	: public FDisplayClusterDeviceBase
{
public:
	FDisplayClusterDeviceMonoscopicDX11();
	virtual ~FDisplayClusterDeviceMonoscopicDX11() = default;

protected:
	virtual FDisplayClusterPresentationBase* CreatePresentationObject(FViewport* const Viewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& SyncPolicy) override;
};
