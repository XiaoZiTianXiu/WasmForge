// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StaticArray.h"
#include "Math/NumericLimits.h"
#include "Math/Vector.h"
#include "RenderGraphResources.h"
#include "RendererInterface.h"
#include "RHIResources.h"
#include "Templates/RefCounting.h"

class FRHITexture;

/**
 * nDisplay convolution bloom: the kernel's spectra on the grid of directions around the ViewPoint, and the map
 * convolved with the kernel, kept from view to view and frame to frame. Render thread only.
 */
struct FDisplayClusterShadersBloomConvolutionState
{
	/** Kernel texture the spectra were made from */
	FTextureRHIRef KernelTexture;

	/** Kernel width, core radius and core grid texel, in radians, the spectra were made for */
	float KernelAngle = 0.f;
	float CoreRadius = 0.f;
	float CoreTexelAngle = 0.f;

	/** Texels on each side of the coarse grid the spectra were made for */
	int32 FarGridSize = 0;

	/** Variance of the coarse grid's blur, in core texels squared, the detail's spectrum was made for */
	float DetailSigmaSq = 0.f;

	/** The kernel's center, the level around it, and how its energy splits between staying in place and spreading */
	TRefCountPtr<FRDGPooledBuffer> KernelInfo;

	/** Spectrum of the kernel's detail, which the coarse grid blurs away near its center, on a fine tile; one complex slice per color channel */
	TRefCountPtr<IPooledRenderTarget> CoreSpectrum;

	/** Spectrum of the kernel on the coarse grid, one complex slice per color channel */
	TRefCountPtr<IPooledRenderTarget> FarSpectrum;

	/** The map convolved with the kernel on the coarse grid, over latitudes 90 to -90 degrees and two rows past each pole */
	TRefCountPtr<IPooledRenderTarget> Glare;

	/** The boost of the light at each coarse grid texel, made with the glare, which the views' detail takes too */
	TRefCountPtr<IPooledRenderTarget> BoostFactor;

	/** FSceneViewFamily::FrameCounter of the frame the glare was made in */
	uint64 FrameCounter = TNumericLimits<uint64>::Max();

	/** Boost Min, Max and Mult the glare was made with */
	FVector3f Boost = FVector3f::ZeroVector;

	/** Pre-exposure the boost was applied at; 0 without a boost */
	float BoostPreExposure = 0.f;
};

/**
 * nDisplay bloom: the map of light around the ViewPoint and its blurred copies, kept from view to view and frame to
 * frame. Its owner (one per viewport manager) passes it to every view's bloom pass. Render thread only.
 */
struct FDisplayClusterShadersBloomState
{
	/** Bloom1 to Bloom6 */
	static constexpr int32 NumBloomStages = 6;

	/** The map with its mips */
	TRefCountPtr<IPooledRenderTarget> Map;

	/** The map blurred for each bloom stage read from it */
	TStaticArray<TRefCountPtr<IPooledRenderTarget>, NumBloomStages> Blurs;

	/** FSceneViewFamily::FrameCounter of the frame the blurs were made in */
	uint64 FrameCounter = TNumericLimits<uint64>::Max();

	/** Kernel angle of each bloom stage the blurs were made with */
	TStaticArray<float, NumBloomStages> StageAngles = TStaticArray<float, NumBloomStages>(InPlace, 0.f);

	/** Bloom stages blurred from the map */
	uint32 MapStageMask = 0;

	/** Bloom threshold the map was copied with */
	float BloomThreshold = -1.f;

	/** Last exposure of the view whose threshold the map was copied with; 0 without a threshold */
	float ThresholdExposure = 0.f;

	/** Convolution bloom's kernel and glare */
	FDisplayClusterShadersBloomConvolutionState Convolution;
};

/**
 * nDisplay bloom for one view (IDisplayClusterShaders::AddBloomPass_RenderThread).
 *
 * Bloom stages narrower than two map texels blur the view's own image with a kernel shaped by the view's projection.
 * The wider stages read one map of the light around the ViewPoint that every view shares, so a direction gets the same
 * glow in every view that shows it. Convolution bloom convolves that map once with its kernel, and each view's own
 * image with the kernel's detail near its center.
 */
struct FDisplayClusterShaderParameters_Bloom
{
	/** State shared by every view of the ViewPoint; must not be null */
	FDisplayClusterShadersBloomState* State = nullptr;

	/** Map of the light around the ViewPoint: a cube of scene color without pre-exposure; must not be null */
	FRHITexture* MapCube = nullptr;

	/**
	 * Horizontal scale (projection M00) of the ViewPoint's frame. Bloom sizes are fractions of that frame's width, so
	 * every view of the ViewPoint blurs by the same angles.
	 */
	float LensProjectionM00 = 1.f;
};
