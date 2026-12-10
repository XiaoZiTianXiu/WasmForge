// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

class IDisplayClusterViewportProxy;

/**
 * Applies the nDisplay viewport OCIO after the tonemapper, as nDisplay does at runtime.
 * MRG does not use the nDisplay view extensions, so this extension is added directly to the MRG view family
 * of the viewport, and the OCIO is baked into the MRG render target before warp-blend and ICVFX composition.
 */
class FDisplayClusterMoviePipelineOpenColorIOViewExtension : public ISceneViewExtension
{
public:
	FDisplayClusterMoviePipelineOpenColorIOViewExtension(const TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>& InViewportProxy);
	virtual ~FDisplayClusterMoviePipelineOpenColorIOViewExtension() = default;

	//~ Begin ISceneViewExtension interface
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;
	//~ End ISceneViewExtension interface

private:
	/** Callback OnPostProcessPassAfterTonemap: adds the viewport OCIO pass. */
	FScreenPassTexture PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);

private:
	/** The viewport proxy rendered by this view family. */
	TWeakPtr<IDisplayClusterViewportProxy, ESPMode::ThreadSafe> ViewportProxyWeakPtr;
};
