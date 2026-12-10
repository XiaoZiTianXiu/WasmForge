// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleView.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/IntRect.h"
#include "Math/Vector2D.h"

namespace UE::Doodle
{

/** Parameters needed to draw a scene to an output. */
struct FSlateSceneDrawParams
{
	bool Equals(const FSlateSceneDrawParams& InOther) const;

	/** Absolute (window-space) pixel rect the scene is drawn into. Maps to the canvas viewport. */
	FIntRect CanvasRect;

	/** Absolute pixel rect drawing is clipped to (canvas rect intersected with the culling rect). */
	FIntRect ClippingRect;

	/** The draw viewport in canvas pixels (local widget size scaled by the layout/DPI scale). */
	FViewport Viewport;

	/** Layout scale to apply when rendering the scene into the CanvasRect space. */
	float DPIScale = 1.f;

	/** Uniform scale to apply to the geometry */
	float GeometryScale = 1.f;

	/** Opacity multiplier applied to the alpha of the whole scene. */
	float GlobalOpacity = 1.f;

	/** Offset in viewport space to apply to the geometry, after GeometryScale */
	FVector2f GeometryOffset = FVector2f::ZeroVector;

	/** Color for the outline of the selected primitives */
	FLinearColor SelectionOutlineColor = FLinearColor::White;

	/** Thickness for the selection outline border */
	int32 SelectionOutlineThickness = 1;

	/** Determines whether selection should be drawn */
	bool bDrawSelectionOutline = true;

	/** True if the drawer keeps a cached copy of the drawn scene between draws */
	bool bCacheScene = true;

	/** How the scene's view box should be sized into the viewport. */
	ESizeMode SizeMode = ESizeMode::Stretch;
};

} // UE::Doodle
