// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FRDGBuilder;
class FSceneView;
struct FPostProcessMaterialInputs;
struct FScreenPassTexture;

/**
 * API for the frame stats shaders (FrameStats.usf).
 *
 */
class FDisplayClusterShadersFrameStats
{
public:

	/**
	* Composites the frame stats (timecode and frame number) on top of the scene color, right after the tonemapper.
	*
	* The stats are first rasterized into a small offscreen render target, which the compositing pass then repeats
	* over the entire output. This keeps the cost of the mini-font shader proportional to that small texture
	* rather than to the size of the viewport.
	*
	* @param GraphBuilder    - RDG builder
	* @param View            - View being post-processed. Used for the shader platform, the viewport rects and the frame counter.
	* @param Inputs          - Post-process material inputs. Provides the scene color and the optional override output.
	* @param EncodedTimecode - Timecode packed as 0xHHMMSSFF, one byte per component (hours, minutes, seconds, frames).
	*
	* @return - the output texture with the frame stats composited on top, or the untouched output when the shaders are not available
	*/
	static FScreenPassTexture PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, uint32 EncodedTimecode);
};
