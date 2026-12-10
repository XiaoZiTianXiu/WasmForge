// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Math/IntPoint.h"
#include "Math/Vector2D.h"
#include "Primitives/DoodleEraser.h"

class FRDGBuilder;
class FRDGTexture;

namespace UE::Doodle
{

/** One point of the path the erase mask hides. Laid out as DoodleEraseMask.usf reads it. */
struct FSlateEraseMaskPoint
{
	FVector2f Position = FVector2f::ZeroVector;
	float Radius = 0.f;
};

/** Maps the erase mask's points to the pixels of the output it is drawn for */
struct FSlateEraseMaskPlacement
{
	bool operator==(const FSlateEraseMaskPlacement&) const = default;

	/** Scale of each axis of the points, applied before the offset */
	FVector2f PointScale = FVector2f::UnitVector;

	/** Offset of the points, in pixels */
	FVector2f PointOffset = FVector2f::ZeroVector;

	/** Scale of the radii */
	float RadiusScale = 1.f;
};

/** Hides the area around a path in the scenes drawn with it, as erasing would. It is shared by the drawers and used only on the render thread. */
class FSlateEraseMask
{
public:
	/** Sets how the points map to the pixels of the output */
	void SetPlacement_RenderThread(const FSlateEraseMaskPlacement& InPlacement);

	/** Replaces the points of the path the mask hides from the given index on, and sets the path's style. The mask hides one path. */
	void UpdatePath_RenderThread(int32 InFirstChangedPoint, TConstArrayView<FSlateEraseMaskPoint> InPoints, const FEraserStyle& InStyle);

	/** Removes the path */
	void Clear_RenderThread();

	/** Returns whether the path is a soft path */
	bool IsSoft_RenderThread() const;

	/**
	 * Gets the mask texture for an output of the given size. Returns null when the mask hides nothing.
	 * Red is the distance to the edge of the fully hidden area. Green is how much the soft part leaves visible.
	 */
	FRDGTexture* GetTexture_RenderThread(FRDGBuilder& InGraphBuilder, FIntPoint InExtent);

private:
	/** Points of the path the mask hides */
	TArray<FSlateEraseMaskPoint> Points;

	/** How the points map to the pixels of the output */
	FSlateEraseMaskPlacement Placement;

	/** Style of the path */
	FEraserStyle Style;
};

} // UE::Doodle
