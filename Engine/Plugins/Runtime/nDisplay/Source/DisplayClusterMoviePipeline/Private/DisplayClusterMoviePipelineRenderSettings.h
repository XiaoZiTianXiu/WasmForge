// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterMoviePipelineEnums.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrameEnums.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_RenderFeatures.h"

namespace UE::DisplayClusterMoviePipeline
{
	/** Settings for render frame. */
	struct FRenderFrameSettings
	{
		/**
		 * Controls whether external overscan is applied and what fraction to pass to SetExternalOverscan().
		 * - Default mode: bActive is true. If UMovieGraphCameraSettingNode overrides OverscanPercentage,
		 *   that value is normalized to [0..1] and stored in Fraction; otherwise Fraction is unset and the
		 *   viewport manager falls back to FMinimalViewInfo.GetOverscan() from the MRP camera.
		 * - Viewport mode: nDisplay's own per-viewport overscan settings apply; bActive is false.
		 */
		struct FExternalOverscan
		{
			/** When false, external overscan is disabled and nDisplay's per-viewport overscan applies instead. */
			bool bActive = false;

			/** Overscan fraction [0..1] to forward; unset means fall back to FMinimalViewInfo.GetOverscan(). */
			TOptional<float> Fraction;
		};

		/** External overscan state settings. */
		FExternalOverscan ExternalOverscan;

		/** Optional frame number override value.*/
		TOptional<uint32> FrameNumber;
	};

	/** Settings captured from the render pass node during Initialize(). */
	struct FRenderSettings
	{
		inline bool IsTilingEnabled() const
		{
			return TileCount.X > 1 || TileCount.Y > 1;
		}

		/** Returns the rendering features for the nDisplay viewport configuration. */
		inline FDisplayClusterViewport_RenderFeatures GetRenderFeatures() const
		{
			FDisplayClusterViewport_RenderFeatures RenderFeatures;

			// Override nDisplay ICVFX InnerFrustum viewports.
			RenderFeatures.bEnableICVFXInnerFrustum = bIncludeICVFXCameras;

			// Override nDisplay ICVFX LightCard viewports.
			// Light cards render on the outer viewports and do not require InnerFrustum.
			RenderFeatures.bEnableICVFXLightCards = bIncludeLightCardsAndChromakey;

			// Override nDisplay ICVFX Chromakey viewports.
			RenderFeatures.bEnableICVFXChromakey = bIncludeLightCardsAndChromakey
				// Chromakey viewport requires InnerFrustum as a base.
				&& RenderFeatures.bEnableICVFXInnerFrustum;

			// UV LightCards not implemented yet. Always exclude UVLC viewports.
			RenderFeatures.bEnableICVFXUVLightCards = false;

			// Override nDisplay WarpBlend
			RenderFeatures.bEnableWarpBlend = bApplyWarpBlend;

			// Override nDisplay OCIO
			RenderFeatures.bEnableOCIO = bIncludeOCIO;

			// nDisplay's seamless bloom, when the Stage Settings turn it on: ApplyViewportSettingsToSceneView() adds its pass.
			RenderFeatures.bEnableSeamlessBloom = bAllowSeamlessBloom;

			return RenderFeatures;
		}

	public:
		/** Render frame mode (mono or stereo) captured from the render pass node during Initialize(). */
		EDisplayClusterRenderFrameMode RenderMode = EDisplayClusterRenderFrameMode::Unknown;

		/** Whether overscan comes from MRP (Default) or from each nDisplay viewport's own overscan setting. */
		EDisplayClusterMoviePipelineOverscanMode OverscanMode = EDisplayClusterMoviePipelineOverscanMode::Default;

		/** Uniform scale applied to the render resolution of all viewports [0..1]. */
		float RenderResolutionScale = 1.f;

		/** When non-zero, overrides the viewport output resolution. */
		FIntPoint OutputResolutionOverride = FIntPoint::ZeroValue;

		/** Number of high-res tiles, from the render pass node GetTileCount(); captured during Initialize(). */
		FIntPoint TileCount = FIntPoint(1, 1);

		/** True when the output node is a multi-layer EXR. */
		bool bIsMultiLayerEXROutput = false;

		/** Apply warp-blend to the viewports output. */
		bool bApplyWarpBlend = true;

		/** Render the ICVFX cameras (inner frustum). */
		bool bIncludeICVFXCameras = true;

		/** Render the ICVFX light cards and chromakey. Chromakey also requires bIncludeICVFXCameras; light cards do not. */
		bool bIncludeLightCardsAndChromakey = true;

		/** Apply OpenColorIO to the viewports. */
		bool bIncludeOCIO = false;

		/**
		 * Let the outer viewports use nDisplay's seamless bloom when the Stage Settings turn it on. Cleared for a path tracer
		 * node that leaves out a lighting component: the bloom map has every component.
		 */
		bool bAllowSeamlessBloom = true;
	};
} // namespace UE::DisplayClusterMoviePipeline
