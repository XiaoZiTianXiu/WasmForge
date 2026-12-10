// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "SceneViewExtension.h"
#include "Templates/SharedPointer.h"

class IDisplayClusterViewportProxy;

/**
 * Adds nDisplay's seamless bloom to the views of a viewport that get it in place of the engine's bloom, as nDisplay does
 * at runtime (Stage Settings > Bloom Settings). MRG does not use the nDisplay view extensions, so this extension is added
 * directly to the MRG view family of the viewport.
 */
class FDisplayClusterMoviePipelineBloomViewExtension : public ISceneViewExtension
{
public:
	FDisplayClusterMoviePipelineBloomViewExtension(const TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>& InViewportProxy, const uint32 InContextNum);
	virtual ~FDisplayClusterMoviePipelineBloomViewExtension() = default;

	//~ Begin ISceneViewExtension interface
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;
	//~ End ISceneViewExtension interface

private:
	/** Callback after the motion blur pass, on the HDR scene color just before the engine's bloom: adds the bloom. */
	FScreenPassTexture PostProcessPassAfterMotionBlur_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);

private:
	/** The viewport proxy rendered by this view family. */
	TWeakPtr<IDisplayClusterViewportProxy, ESPMode::ThreadSafe> ViewportProxyWeakPtr;

	/** The context of the viewport rendered by this view family. */
	const uint32 ContextNum;
};
