// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/MathFwd.h"

class FRDGBuilder;
class FRDGTexture;
class FSceneView;
struct FDisplayClusterShaderParameters_Bloom;
struct FPostProcessMaterialInputs;
struct FScreenPassTexture;

/**
 * nDisplay bloom (BloomShaders.usf). See IDisplayClusterShaders.
 */
class FDisplayClusterShadersPostprocess_Bloom
{
public:

	/**
	* Adds the bloom to the view's HDR scene color.
	*
	* The first view of a frame copies the map into the shared state with the bloom threshold, downsamples it and blurs it
	* once for each wide bloom stage; a later view with other kernel angles or threshold does so again. Every view then
	* adds the wide stages from those blurs and the narrow stages from its own image. A view whose bloom method is
	* Convolution gets convolution bloom instead (AddConvolutionPass_RenderThread).
	*/
	static FScreenPassTexture AddBloomPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FDisplayClusterShaderParameters_Bloom& InParameters);

	/** Averages a cube capture down to the map size into a history slot. See IDisplayClusterShaders. */
	static void AddMapHistoryPass(FRDGBuilder& GraphBuilder, FRDGTexture* InCaptureCube, const FMatrix44f& InWorldToCapture, FRDGTexture* InOutHistory, int32 InSlot);

	/** Averages history slots into a 3 x 2 image for media. See IDisplayClusterShaders. */
	static void AddMapPackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, float InTransportScale, FRDGTexture* OutPackedImage);

	/** Averages history slots into a map cube. See IDisplayClusterShaders. */
	static void AddMapAveragePass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, FRDGTexture* OutMapCube);

	/** Rebuilds a map cube from a received 3 x 2 image. See IDisplayClusterShaders. */
	static void AddMapUnpackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InPackedImage, float InTransportScale, FRDGTexture* OutMapCube);

private:

	/**
	 * Convolution bloom, on a grid of longitude and latitude around the ViewPoint. The first view of a frame convolves
	 * the map, unwrapped onto a coarse grid, with the kernel; each view convolves its own image on a fine patch of the
	 * grid with the detail the coarse grid blurs away near the kernel's center. Every view then scales its scene color by
	 * the share of the kernel that stays in place and adds both in each pixel's direction. The kernel's spectra are kept
	 * until the kernel, its size or the grids change.
	 */
	static FScreenPassTexture AddConvolutionPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FDisplayClusterShaderParameters_Bloom& InParameters);
};
