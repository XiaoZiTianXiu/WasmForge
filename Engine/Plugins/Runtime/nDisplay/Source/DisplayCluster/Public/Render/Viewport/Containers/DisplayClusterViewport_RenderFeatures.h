// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Rendering features that can be disabled for a viewport configuration.
 * All features are enabled by default.
 */
struct FDisplayClusterViewport_RenderFeatures
{
	// Apply OpenColorIO to the viewports and the display device preview.
	uint8 bEnableOCIO : 1 = 1;

	// Apply warp blend to the viewports.
	uint8 bEnableWarpBlend : 1 = 1;

	// Replace the engine's bloom on the outer viewports, and on the inner frustum, with nDisplay's seamless bloom, when the
	// Stage Settings turn it on. Clear it when the views are rendered without the nDisplay view extensions and nothing adds the
	// bloom pass in their place, or they would get no bloom at all.
	uint8 bEnableSeamlessBloom : 1 = 1;

public: // ICVFX features

	// Enable any ICVFX viewports in general.
	inline bool IsICVFXEnabled() const
	{
		return bEnableICVFXInnerFrustum
			|| bEnableICVFXChromakey
			|| bEnableICVFXLightCards
			|| bEnableICVFXUVLightCards;
	}

	// Composite ICVFX viewports into the outer viewports (requires WarpBlend and ICVFX to be enabled).
	// When cleared, ICVFX viewports are still rendered, but not composited.
	inline bool IsICVFXComposingEnabled() const
	{
		return bEnableWarpBlend && IsICVFXEnabled();
	}

	inline void DisableICVFX()
	{
		bEnableICVFXInnerFrustum = false;
		bEnableICVFXChromakey = false;
		bEnableICVFXLightCards = false;
		bEnableICVFXUVLightCards = false;
	}

	// Create ICVFX InnerFrustum viewports.
	uint8 bEnableICVFXInnerFrustum : 1 = 1;

	// Apply chromakey for ICVFX cameras and create chromakey viewports.
	uint8 bEnableICVFXChromakey : 1 = 1;

	// Create light card viewports.
	uint8 bEnableICVFXLightCards : 1 = 1;

	// Create UV light card viewports.
	uint8 bEnableICVFXUVLightCards : 1 = 1;
};
