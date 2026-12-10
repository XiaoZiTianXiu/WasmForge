// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/DisplayDevice/IDisplayClusterDisplayDeviceProxy.h"

#include "OpenColorIORendering.h"

/**
 * Display Device Proxy object (OCIO render pass)
 * [rendering thread]
 */
class FDisplayClusterDisplayDeviceProxy_OpenColorIO
	: public IDisplayClusterDisplayDeviceProxy
{
public:
	FDisplayClusterDisplayDeviceProxy_OpenColorIO(const FString& InOCIOPassId, FOpenColorIORenderPassResources& InOCIOPassResources)
		: OCIOPassId(InOCIOPassId)
		, OCIOPassResources(InOCIOPassResources)
	{ }

	virtual ~FDisplayClusterDisplayDeviceProxy_OpenColorIO() = default;

public:
	//~Begin IDisplayClusterDisplayDeviceProxy
	virtual bool HasFinalPass_RenderThread() const override;
	virtual bool AddFinalPass_RenderThread(const FDisplayClusterShadersTextureUtilsSettings& InTextureUtilsSettings, const TSharedRef<IDisplayClusterShadersTextureUtils, ESPMode::ThreadSafe>& InTextureUtils) const override;
	//~~End IDisplayClusterDisplayDeviceProxy

public:
	const FString OCIOPassId;

private:
	FOpenColorIORenderPassResources OCIOPassResources;
};
