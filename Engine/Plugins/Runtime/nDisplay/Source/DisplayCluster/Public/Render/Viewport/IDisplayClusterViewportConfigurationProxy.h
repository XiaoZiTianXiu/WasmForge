// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrameEnums.h"

class IDisplayClusterViewportManagerProxy;

/**
 * Viewport manager proxy configuration.
 */
class DISPLAYCLUSTER_API IDisplayClusterViewportConfigurationProxy
{
public:
	virtual ~IDisplayClusterViewportConfigurationProxy() = default;

public:
	/** Return the viewport manager that used by this configuration. */
	virtual IDisplayClusterViewportManagerProxy* GetViewportManagerProxy_RenderThread() const = 0;

	/** Returns true if preview rendering mode is used. */
	virtual bool IsPreviewRendering_RenderThread() const = 0;

	/** Returns true if ICVFX rendering can be used. */
	virtual bool IsICVFXEnabled_RenderThread() const = 0;

	/** Returns true if ICVFX viewports can be composited into the outer viewports. */
	virtual bool IsICVFXCompositingEnabled_RenderThread() const = 0;

	/** Return current render mode. */
	virtual EDisplayClusterRenderFrameMode GetRenderMode_RenderThread() const = 0;

	/** Return current cluster node id. */
	virtual const FString& GetClusterNodeId_RenderThread() const = 0;
};
