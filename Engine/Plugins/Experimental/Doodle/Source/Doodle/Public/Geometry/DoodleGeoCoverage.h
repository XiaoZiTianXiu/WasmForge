// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/BitArray.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleScene;
struct FViewTransform;

/** Pixels of a target that a shape covers, as a rect around them with one bit per pixel */
struct FPixelMask
{
	/** Returns whether the shape covers the pixel at the given position of the target */
	UE_API bool IsCovered(FIntPoint InPixel) const;

	/** Marks the pixel at the given position of the target as covered. The pixel is inside the rect. */
	UE_API void Cover(FIntPoint InPixel);

	/** Returns the index in Pixels of the pixel at the given position of the target */
	UE_API int32 GetPixelIndex(FIntPoint InPixel) const;

	/** Returns the number of pixels the shape covers */
	UE_API int32 GetCoveredCount() const;

	/** Rect around the covered pixels. It is empty when the shape covers no pixel. */
	FIntRect Rect;

	/** One bit for each pixel of the rect, row by row. A set bit is a covered pixel. */
	TBitArray<> Pixels;
};

/** Area a primitive covers, in the space of its scene's points */
struct FPrimitiveCoverage
{
	/** Vertices of the primitive's geometry, placed by its scene transform */
	TArray<FVector2f> Vertices;

	/** Triangles of the primitive's geometry, as three indices into Vertices each */
	TArray<int32> Indices;

	/** Outline of the primitive's inside, or empty for a primitive without one. The outline can cross itself, and covers what the even-odd rule finds inside it. */
	TArray<FVector2f> Inside;

	/** Points of the line the primitive is drawn along, as for a free line, a straight line or the shaft of an arrow. It is empty for other primitives. */
	TArray<FVector2f> Path;

	/** Points the primitive points at, for example the tips of an arrow */
	TArray<FVector2f> Tips;

	/** Radius of the area around each tip that counts as pointed at */
	float TipRadius = 0.f;
};

/**
 * Builds the area each primitive with the given ids covers, in the order of the ids.
 * A closed shape covers its inside even without fill. A free line covers the areas it encloses, and its ends count as joined when they nearly meet.
 * Erased parts still count as covered. Returns false if the scene has no primitive for one of the ids.
 */
UE_API bool BuildPrimitiveCoverages(TArray<FPrimitiveCoverage>& OutCoverages, const FDoodleScene& InScene, TConstArrayView<FGuid> InPrimitiveIds);

/**
 * Finds the pixels of a target of the given size whose centers each coverage covers, once the transform maps it onto the target. The tips are not part of them.
 * An area that several coverages enclose together, but none alone, counts for each coverage around it. An example is a loop that two lines close.
 * Lines thinner than a pixel still enclose areas together.
 * Sets OutCoversInside to whether the pixels of each coverage include an inside, such as that of a closed shape or an area that lines enclose.
 * A free line that goes more than the target's size past an edge counts as running along that limit. The results are in the order of the coverages.
 */
UE_API TArray<FPixelMask> RasterizeCoverages(TConstArrayView<FPrimitiveCoverage> InCoverages, const FViewTransform& InTransform, FIntPoint InTargetSize, TArray<bool>& OutCoversInside);

/** Finds the pixels of a target of the given size whose centers are around the tips of the coverage, once the transform maps the coverage onto the target */
UE_API FPixelMask RasterizeCoverageTips(const FPrimitiveCoverage& InCoverage, const FViewTransform& InTransform, FIntPoint InTargetSize);

} // UE::Doodle

#undef UE_API
