// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/BoxSphereBounds.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"

/**
 * How the punch first shows 3D content, shared by its viewport and by the stills it renders for cards that have
 * no picture yet (UnrealCanvasPunchStill), so a card's still and the punch that replaces it show the same view.
 */
namespace UE::UnrealCanvas::PunchFraming
{
	/**
	 * The direction new mesh content is first seen from: the front (+Y, so +X is to the right and +Z up), a little
	 * from above, as Unreal Canvas's web viewer frames a mesh (MeshViewer: 0.25 radius above the center, 1.35 fit
	 * distances away at a 45 degree vertical FOV, so atan(0.25 tan(22.5) / 1.35) = 4.4 degrees down) and as the
	 * static mesh editor faces it.
	 */
	inline const FRotator FrontView(-4.4f, -90.0f, 0.0f);

	/** The locked exposure of every punch render: auto exposure re-adapted as the view moved, a pulsing picture. */
	inline constexpr float FixedEV100 = 0.7f;

	/** UnrealCanvas.HolePunch.FOV as set, which the viewport polls for changes. */
	float GetConfiguredFOV();

	/** The horizontal FOV punch renders use: the setting, clamped to 20-120 degrees. */
	float GetFOV();

	/**
	 * How much farther than a square view's framing a view of this size frames content: a multiplier frames a view
	 * that sees the punch's FOV both ways, and a view that sees less one way would cut the content off there (a
	 * maximized punch cut a flat circle off at the top and bottom). Where the editor keeps the horizontal FOV (Maintain
	 * X FOV, or Major Axis FOV in a wide view), a wide view's vertical FOV is narrower by exactly the aspect ratio.
	 * Where it keeps the vertical FOV, that is the one a view of AspectRatio (the viewport client's, 16:9 by default)
	 * would have, so even a square view sees less, and a tall view's horizontal FOV is narrower again by its aspect
	 * ratio. 1 for a view with no real size yet (mid layout). Unreal Canvas's web viewer fits by its vertical FOV the
	 * same way.
	 */
	float ViewFit(const FIntPoint& Size, float AspectRatio);

	/** How far from Bounds' center the camera orbits: Multiplier radii, times the view's Fit, and at least 100 units. */
	inline float OrbitDistance(const FBoxSphereBounds& Bounds, float Multiplier, float Fit)
	{
		return FMath::Max(100.0f, float(Bounds.SphereRadius) * Multiplier * Fit);
	}
}
