// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMoviePipelineOpenColorIOViewExtension.h"

#include "Render/Viewport/IDisplayClusterViewportProxy.h"

#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"

FDisplayClusterMoviePipelineOpenColorIOViewExtension::FDisplayClusterMoviePipelineOpenColorIOViewExtension(const TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>& InViewportProxy)
	: ViewportProxyWeakPtr(InViewportProxy)
{ }

void FDisplayClusterMoviePipelineOpenColorIOViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled)
{
	if (PassId != EPostProcessingPass::Tonemap)
	{
		return;
	}

	// Subscribe only if the OCIO is applied after the tonemapper for this viewport (e.g. not for ICVFX CK/LC).
	const TSharedPtr<IDisplayClusterViewportProxy, ESPMode::ThreadSafe> ViewportProxy = ViewportProxyWeakPtr.Pin();
	if (ViewportProxy.IsValid() && ViewportProxy->ShouldApplyOpenColorIOAfterTonemap_RenderThread())
	{
		InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateRaw(this, &FDisplayClusterMoviePipelineOpenColorIOViewExtension::PostProcessPassAfterTonemap_RenderThread));
	}
}

FScreenPassTexture FDisplayClusterMoviePipelineOpenColorIOViewExtension::PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	// The proxy returns the untouched scene color if the OCIO is not used.
	const TSharedPtr<IDisplayClusterViewportProxy, ESPMode::ThreadSafe> ViewportProxy = ViewportProxyWeakPtr.Pin();
	if (ViewportProxy.IsValid())
	{
		return ViewportProxy->AddOpenColorIOPassAfterTonemap_RenderThread(GraphBuilder, View, Inputs);
	}

	return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
}
