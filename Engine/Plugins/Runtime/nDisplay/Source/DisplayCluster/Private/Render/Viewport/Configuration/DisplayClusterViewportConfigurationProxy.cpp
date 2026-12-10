// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterViewportConfigurationProxy.h"

#include "DisplayClusterViewportConfiguration.h"
#include "Render/Viewport/DisplayClusterViewportManagerProxy.h"

#include "RHI.h"
#include "RHICommandList.h"
#include "RHIContext.h"

///////////////////////////////////////////////////////////////////
// FDisplayClusterViewportConfigurationProxy
///////////////////////////////////////////////////////////////////
IDisplayClusterViewportManagerProxy* FDisplayClusterViewportConfigurationProxy::GetViewportManagerProxy_RenderThread() const
{
	return GetViewportManagerProxyImpl();
}


DECLARE_GPU_STAT_NAMED(nDisplay_ViewportConfiguration_UpdateConfigurationProxy, TEXT("nDisplay UpdateConfigurationProxy"));
void FDisplayClusterViewportConfigurationProxy::UpdateConfigurationProxy_GameThread(const FDisplayClusterViewportConfiguration& InConfiguration)
{
	// Send configuration data to proxy
	ENQUEUE_RENDER_COMMAND(DisplayClusterUpdateConfigurationProxy)(
		[ConfigurationProxy = SharedThis(this)
		, RenderFrameSettingsCopy = new FDisplayClusterRenderFrameSettings(InConfiguration.GetRenderFrameSettings())
		](FRHICommandListImmediate& RHICmdList)
		{
			RHI_BREADCRUMB_EVENT_STAT(RHICmdList, nDisplay_ViewportConfiguration_UpdateConfigurationProxy, "nDisplay_ViewportConfiguration_UpdateConfigurationProxy");

			if (RenderFrameSettingsCopy)
			{
				ConfigurationProxy->RenderFrameSettings = *RenderFrameSettingsCopy;
				delete RenderFrameSettingsCopy;
			}
		});
}
