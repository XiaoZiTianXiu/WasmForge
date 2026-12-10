// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "DoodleStroke.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Mirrors the composition of a stroke in FDoodleStrokes. Only used when adding strokes */
struct FStroke
{
	/** Points along the stroke in local view box space */
	TArray<FVector2f> Points;

	/** Multiple of the brush size each point is drawn at: one per point, or empty for the brush size throughout */
	TArray<float> Scales;
};

/** Contains the strokes of the primitives drawn along points, e.g. free lines and lassos. */
USTRUCT()
struct FDoodleStrokes
{
	GENERATED_BODY()

	int32 Num() const
	{
		return PointRanges.Num();
	}

	TConstArrayView<int32> GetPointRanges() const
	{
		return PointRanges;
	}

	TConstArrayView<FVector2f> GetAllPoints() const
	{
		return Points;
	}
	TArrayView<FVector2f> GetAllPointsMutable()
	{
		return Points;
	}

	UE_API TConstArrayView<FVector2f> GetPoints(int32 InIndex) const;
	UE_API TArrayView<FVector2f> GetPointsMutable(int32 InIndex);

	TConstArrayView<int32> GetStrokeRanges() const
	{
		return StrokeRanges;
	}

	TConstArrayView<float> GetAllStrokeScales() const
	{
		return StrokeScales;
	}

	/** Gets the stroke scale at each point of the stroke at the given index, or none if it is at the brush size throughout (i.e. scales are all 1) */
	UE_API TConstArrayView<float> GetStrokeScales(int32 InIndex) const;

private:
	/** Adds a stroke. Its scales are either empty or one per point, and kept as none when all are 1. Internal only when adding primitives. */
	UE_API void AddStroke(FStroke&& InStroke);

	/** Reserves room for the given number of strokes, points and stroke scales. Behaves in the same way reserving containers do */
	UE_API void ReserveStrokes(int32 InStrokeNum, int32 InPointNum, int32 InStrokeScaleNum);

	/** Appends existing strokes to these */
	UE_API void AppendStrokes(FDoodleStrokes&& InOther);

	/** Removes the strokes at the given indices, preserving the order of the remaining strokes. The indices must be sorted. Invalid indices are skipped. */
	UE_API void RemoveStrokes(TConstArrayView<int32> InSortedIndices);

	/** Shrinks the arrays in this structure */
	UE_API void ShrinkStrokes();

	/** Empties the arrays in this structure */
	UE_API void EmptyStrokes();

	/** Returns the number of bytes allocated by the arrays in this structure */
	UE_API SIZE_T GetStrokesAllocatedSize() const;

	/** Replaces every stroke with ones along the given points */
	UE_API void ResetStrokes(TArray<int32>&& InPointRanges, TArray<FVector2f>&& InPoints);

	/** Appends a point to the stroke at the given index, at the given stroke scale or, if unset, at the brush size */
	UE_API void AddPoint(int32 InIndex, FVector2f InPoint, TOptional<float> InStrokeScale);

	/** Replaces all points of the stroke at the given index. Stroke scales are either empty or one per point, and kept as none when all are 1. */
	UE_API void SetPoints(int32 InIndex, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InStrokeScales);

	/** Returns true if the stroke ranges and scales are valid */
	bool AreStrokeScalesValid() const;

	/** Checks whether the stroke scales are valid. If they aren't, resets the strokes to have no scale override. */
	UE_API void EnsureValidStrokeScales();

	/**
	 * Indices to the starting points of the strokes.
	 * The end range of the stroke is determined by the next element in this array.
	 * E.g. if the PointRanges are (0, 5, 9, 11) then the effective point ranges evaluate to:
	 * [0, 5), [5, 9), [9, 11), [11, PointsNum).
	 * These indices map to the 'Points' array.
	 */
	UPROPERTY()
	TArray<int32> PointRanges;

	/** All the points of all the strokes, in local view box space */
	UPROPERTY()
	TArray<FVector2f> Points;

	/**
	 * Indices to the first stroke scale of each stroke, like 'PointRanges'.
	 * A stroke at the brush size throughout has an empty range.
	 */
	UPROPERTY()
	TArray<int32> StrokeRanges;

	/** Multiple of the brush size each point of the strokes is drawn at */
	UPROPERTY()
	TArray<float> StrokeScales;

	template<typename InPrimitive>
	friend struct TStrokesProvider;
};

/** Provides array view getters for the strokes of a primitive, and protected functions for safely manipulating the arrays in the FDoodleStrokes struct */
template<typename InPrimitive>
struct TStrokesProvider
{
	const FDoodleStrokes& GetStrokes() const
	{
		return static_cast<const InPrimitive*>(this)->Strokes;
	}
	FDoodleStrokes& GetStrokesMutable()
	{
		return static_cast<InPrimitive*>(this)->Strokes;
	}

	TConstArrayView<int32> GetPointRanges() const
	{
		return GetStrokes().GetPointRanges();
	}

	TConstArrayView<FVector2f> GetAllPoints() const
	{
		return GetStrokes().GetAllPoints();
	}
	TArrayView<FVector2f> GetAllPointsMutable()
	{
		return GetStrokesMutable().GetAllPointsMutable();
	}

	TConstArrayView<FVector2f> GetPoints(int32 InIndex) const
	{
		return GetStrokes().GetPoints(InIndex);
	}
	TArrayView<FVector2f> GetPointsMutable(int32 InIndex)
	{
		return GetStrokesMutable().GetPointsMutable(InIndex);
	}

	TConstArrayView<int32> GetStrokeRanges() const
	{
		return GetStrokes().GetStrokeRanges();
	}

	TConstArrayView<float> GetAllStrokeScales() const
	{
		return GetStrokes().GetAllStrokeScales();
	}

	TConstArrayView<float> GetStrokeScales(int32 InIndex) const
	{
		return GetStrokes().GetStrokeScales(InIndex);
	}

	/** Appends a single point to the primitive at the given index, at the given stroke scale or else at the brush size */
	UE_INTERNAL void AddPoint(int32 InIndex, FVector2f InPoint, TOptional<float> InStrokeScale = {})
	{
		GetStrokesMutable().AddPoint(InIndex, InPoint, InStrokeScale);
	}

	/** Replaces all points of the primitive at the given index. Stroke scales are either empty or one per point, and kept as none when all are 1. */
	UE_INTERNAL void SetPoints(int32 InIndex, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InStrokeScales = {})
	{
		GetStrokesMutable().SetPoints(InIndex, InPoints, InStrokeScales);
	}

protected:
	void AddStroke(FStroke&& InStroke)
	{
		GetStrokesMutable().AddStroke(MoveTemp(InStroke));
	}

	void ReserveStrokes(int32 InStrokeNum, int32 InPointNum, int32 InStrokeScaleNum)
	{
		GetStrokesMutable().ReserveStrokes(InStrokeNum, InPointNum, InStrokeScaleNum);
	}

	void AppendStrokes(FDoodleStrokes&& InOther)
	{
		GetStrokesMutable().AppendStrokes(MoveTemp(InOther));
	}

	void RemoveStrokes(TConstArrayView<int32> InSortedIndices)
	{
		GetStrokesMutable().RemoveStrokes(InSortedIndices);
	}

	void ShrinkStrokes()
	{
		GetStrokesMutable().ShrinkStrokes();
	}

	void EmptyStrokes()
	{
		GetStrokesMutable().EmptyStrokes();
	}

	SIZE_T GetStrokesAllocatedSize() const
	{
		return GetStrokes().GetStrokesAllocatedSize();
	}

	void ResetStrokes(TArray<int32>&& InPointRanges, TArray<FVector2f>&& InPoints)
	{
		GetStrokesMutable().ResetStrokes(MoveTemp(InPointRanges), MoveTemp(InPoints));
	}

	void EnsureValidStrokeScales()
	{
		GetStrokesMutable().EnsureValidStrokeScales();
	}
};

} // UE::Doodle

#undef UE_API
