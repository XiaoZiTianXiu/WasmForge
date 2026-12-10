// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleStroke.h"
#include "Algo/AllOf.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include <type_traits>

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Whether a stroke should store the given stroke scales, flagging scales that are neither none nor one per point */
bool ShouldStoreStrokeScales(TConstArrayView<float> InStrokeScales, int32 InPointCount)
{
	if (InStrokeScales.Num() != InPointCount)
	{
		ensureMsgf(InStrokeScales.IsEmpty(), TEXT("Doodle stroke: the given stroke scales (count: %d) mismatch points (count: %d)."
			" Stroke scales must be either empty, or match points in size. Defaulting to brush size.")
			, InStrokeScales.Num()
			, InPointCount);

		return false;
	}

	// Scales all at 1 draw at the brush size, same as none
	return !Algo::AllOf(InStrokeScales,
		[](float InStrokeScale)
		{
			return InStrokeScale == 1.f;
		});
}

template<typename T>
bool IsViewOf(TConstArrayView<T> InView, const TArray<T>& InArray)
{
	return !InView.IsEmpty()
		&& InView.GetData() >= InArray.GetData()
		&& InView.GetData() < InArray.GetData() + InArray.Num();
}

/** End of the range at the given index: the next range's start, or the array's end */
int32 GetRangeEnd(TConstArrayView<int32> InRanges, int32 InIndex, int32 InRangedNum)
{
	return InRanges.IsValidIndex(InIndex + 1) ? InRanges[InIndex + 1] : InRangedNum;
}

/** Returns true if the ranges are in ascending order and stay within the given number of ranged elements */
bool AreRangesValid(TConstArrayView<int32> InRanges, int32 InRangedNum)
{
	if (InRanges.IsEmpty())
	{
		return true;
	}

	return InRanges[0] >= 0
		&& InRanges.Last() <= InRangedNum
		&& Algo::IsSorted(InRanges);
}

/** Shifts every range after the given index by the given count */
void ShiftRangesAfter(TArray<int32>& InOutRanges, int32 InIndex, int32 InDelta)
{
	if (InDelta == 0)
	{
		return;
	}

	for (int32 RangeIndex = InIndex + 1; RangeIndex < InOutRanges.Num(); ++RangeIndex)
	{
		InOutRanges[RangeIndex] += InDelta;
	}
}

/** Moves the given number of elements from the source index to the target index. The target index must not be after the source index. */
template<typename T> requires std::is_trivially_copyable_v<T>
void MoveElementsDown(TArray<T>& InOutArray, int32 InTargetIndex, int32 InSourceIndex, int32 InCount)
{
	checkSlow(InTargetIndex <= InSourceIndex && InCount >= 0 && InSourceIndex + InCount <= InOutArray.Num());

	if (InTargetIndex != InSourceIndex && InCount > 0)
	{
		FMemory::Memmove(InOutArray.GetData() + InTargetIndex, InOutArray.GetData() + InSourceIndex, InCount * sizeof(T));
	}
}

} // Anonymous namespace
} // Private

TConstArrayView<FVector2f> FDoodleStrokes::GetPoints(int32 InIndex) const
{
	return GetSlicedViewSafe(TConstArrayView<FVector2f>(Points), PointRanges, InIndex);
}

TArrayView<FVector2f> FDoodleStrokes::GetPointsMutable(int32 InIndex)
{
	return GetSlicedViewSafe(TArrayView<FVector2f>(Points), PointRanges, InIndex);
}

TConstArrayView<float> FDoodleStrokes::GetStrokeScales(int32 InIndex) const
{
	return GetSlicedViewSafe(TConstArrayView<float>(StrokeScales), StrokeRanges, InIndex);
}

void FDoodleStrokes::AddStroke(FStroke&& InStroke)
{
	PointRanges.Add(Points.Num());
	StrokeRanges.Add(StrokeScales.Num());

	if (Private::ShouldStoreStrokeScales(InStroke.Scales, InStroke.Points.Num()))
	{
		StrokeScales.Append(MoveTemp(InStroke.Scales));
	}
	Points.Append(MoveTemp(InStroke.Points));
}

void FDoodleStrokes::ReserveStrokes(int32 InStrokeNum, int32 InPointNum, int32 InStrokeScaleNum)
{
	PointRanges.Reserve(InStrokeNum);
	StrokeRanges.Reserve(InStrokeNum);
	Points.Reserve(InPointNum);
	StrokeScales.Reserve(InStrokeScaleNum);
}

void FDoodleStrokes::AppendStrokes(FDoodleStrokes&& InOther)
{
	const int32 PointNum = Points.Num();
	for (int32& PointRange : InOther.PointRanges)
	{
		PointRange += PointNum;
	}

	const int32 StrokeScaleNum = StrokeScales.Num();
	for (int32& StrokeRange : InOther.StrokeRanges)
	{
		StrokeRange += StrokeScaleNum;
	}

	PointRanges.Append(MoveTemp(InOther.PointRanges));
	Points.Append(MoveTemp(InOther.Points));
	StrokeRanges.Append(MoveTemp(InOther.StrokeRanges));
	StrokeScales.Append(MoveTemp(InOther.StrokeScales));
}

void FDoodleStrokes::RemoveStrokes(TConstArrayView<int32> InSortedIndices)
{
	const int32 StrokeNum = PointRanges.Num();
	const int32 PointNum = Points.Num();
	const int32 StrokeScaleNum = StrokeScales.Num();

	ensureMsgf(Private::AreRangesValid(PointRanges, PointNum) && Private::AreRangesValid(StrokeRanges, StrokeScaleNum)
		, TEXT("Doodle stroke: the point or stroke scale ranges are out of order or outside their arrays. The strokes are removed with the ranges clamped."));

	int32 NextIndex = 0;
	int32 WriteStroke = 0;
	int32 WritePoint = 0;
	int32 WriteStrokeScale = 0;
	int32 PointEnd = 0;
	int32 StrokeScaleEnd = 0;

	for (int32 ReadStroke = 0; ReadStroke < StrokeNum; ++ReadStroke)
	{
		// Each range is clamped to its array and to the range before it, so that bad ranges can't move memory outside the arrays
		const int32 PointStart = FMath::Clamp(PointRanges[ReadStroke], PointEnd, PointNum);
		PointEnd = FMath::Clamp(Private::GetRangeEnd(PointRanges, ReadStroke, PointNum), PointStart, PointNum);

		const int32 StrokeScaleStart = FMath::Clamp(StrokeRanges[ReadStroke], StrokeScaleEnd, StrokeScaleNum);
		StrokeScaleEnd = FMath::Clamp(Private::GetRangeEnd(StrokeRanges, ReadStroke, StrokeScaleNum), StrokeScaleStart, StrokeScaleNum);

		while (NextIndex < InSortedIndices.Num() && InSortedIndices[NextIndex] < ReadStroke)
		{
			++NextIndex;
		}

		if (NextIndex < InSortedIndices.Num() && InSortedIndices[NextIndex] == ReadStroke)
		{
			continue;
		}

		const int32 PointCount = PointEnd - PointStart;
		const int32 StrokeScaleCount = StrokeScaleEnd - StrokeScaleStart;

		Private::MoveElementsDown(Points, WritePoint, PointStart, PointCount);
		Private::MoveElementsDown(StrokeScales, WriteStrokeScale, StrokeScaleStart, StrokeScaleCount);

		PointRanges[WriteStroke] = WritePoint;
		StrokeRanges[WriteStroke] = WriteStrokeScale;

		WritePoint += PointCount;
		WriteStrokeScale += StrokeScaleCount;
		++WriteStroke;
	}

	PointRanges.SetNum(WriteStroke, EAllowShrinking::No);
	StrokeRanges.SetNum(WriteStroke, EAllowShrinking::No);
	Points.SetNum(WritePoint, EAllowShrinking::No);
	StrokeScales.SetNum(WriteStrokeScale, EAllowShrinking::No);
}

void FDoodleStrokes::ShrinkStrokes()
{
	PointRanges.Shrink();
	Points.Shrink();
	StrokeRanges.Shrink();
	StrokeScales.Shrink();
}

void FDoodleStrokes::EmptyStrokes()
{
	PointRanges.Empty();
	Points.Empty();
	StrokeRanges.Empty();
	StrokeScales.Empty();
}

SIZE_T FDoodleStrokes::GetStrokesAllocatedSize() const
{
	return PointRanges.GetAllocatedSize()
		+ Points.GetAllocatedSize()
		+ StrokeRanges.GetAllocatedSize()
		+ StrokeScales.GetAllocatedSize();
}

void FDoodleStrokes::ResetStrokes(TArray<int32>&& InPointRanges, TArray<FVector2f>&& InPoints)
{
	PointRanges = MoveTemp(InPointRanges);
	Points = MoveTemp(InPoints);
	StrokeRanges.Init(0, PointRanges.Num());
	StrokeScales.Empty();
}

void FDoodleStrokes::AddPoint(int32 InIndex, FVector2f InPoint, TOptional<float> InStrokeScale)
{
	if (!ensure(PointRanges.IsValidIndex(InIndex)))
	{
		return;
	}

	EnsureValidStrokeScales();

	const int32 PointStart = PointRanges[InIndex];
	const int32 PointEnd = Private::GetRangeEnd(PointRanges, InIndex, Points.Num());
	if (!ensure(PointStart >= 0 && PointStart <= PointEnd && PointEnd <= Points.Num()))
	{
		return;
	}

	const int32 StrokeScaleEnd = Private::GetRangeEnd(StrokeRanges, InIndex, StrokeScales.Num());
	const bool bHasStrokeScales = StrokeScaleEnd > StrokeRanges[InIndex];

	// A stroke without scales gets them once a point is not at 1
	const float StrokeScale = InStrokeScale.Get(1.f);
	if (bHasStrokeScales || StrokeScale != 1.f)
	{
		const int32 BrushSizePointCount = bHasStrokeScales ? 0 : PointEnd - PointStart;

		StrokeScales.InsertDefaulted(StrokeScaleEnd, BrushSizePointCount + 1);
		for (int32 Offset = 0; Offset < BrushSizePointCount; ++Offset)
		{
			StrokeScales[StrokeScaleEnd + Offset] = 1.f;
		}
		StrokeScales[StrokeScaleEnd + BrushSizePointCount] = StrokeScale;

		Private::ShiftRangesAfter(StrokeRanges, InIndex, BrushSizePointCount + 1);
	}

	Points.Insert(InPoint, PointEnd);
	Private::ShiftRangesAfter(PointRanges, InIndex, 1);
}

void FDoodleStrokes::SetPoints(int32 InIndex, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InStrokeScales)
{
	if (!ensure(PointRanges.IsValidIndex(InIndex)))
	{
		return;
	}

	// The given views can point into the member arrays, which the edits below move. Copy them first.
	TArray<FVector2f> PointsCopy;
	if (Private::IsViewOf(InPoints, Points))
	{
		PointsCopy = TArray<FVector2f>(InPoints);
		InPoints = PointsCopy;
	}

	TArray<float> StrokeScalesCopy;
	if (Private::IsViewOf(InStrokeScales, StrokeScales))
	{
		StrokeScalesCopy = TArray<float>(InStrokeScales);
		InStrokeScales = StrokeScalesCopy;
	}

	EnsureValidStrokeScales();

	const int32 PointStart = PointRanges[InIndex];
	const int32 PointEnd = Private::GetRangeEnd(PointRanges, InIndex, Points.Num());
	const int32 StrokeScaleStart = StrokeRanges[InIndex];
	const int32 StrokeScaleEnd = Private::GetRangeEnd(StrokeRanges, InIndex, StrokeScales.Num());
	if (!ensure(PointStart >= 0 && PointStart <= PointEnd && PointEnd <= Points.Num()
		&& StrokeScaleStart >= 0 && StrokeScaleStart <= StrokeScaleEnd && StrokeScaleEnd <= StrokeScales.Num()))
	{
		return;
	}

	Points.RemoveAt(PointStart, PointEnd - PointStart, EAllowShrinking::No);
	if (!InPoints.IsEmpty())
	{
		Points.Insert(InPoints.GetData(), InPoints.Num(), PointStart);
	}
	Private::ShiftRangesAfter(PointRanges, InIndex, InPoints.Num() - (PointEnd - PointStart));

	const TConstArrayView<float> NewStrokeScales = Private::ShouldStoreStrokeScales(InStrokeScales, InPoints.Num())
		? InStrokeScales
		: TConstArrayView<float>();

	StrokeScales.RemoveAt(StrokeScaleStart, StrokeScaleEnd - StrokeScaleStart, EAllowShrinking::No);
	if (!NewStrokeScales.IsEmpty())
	{
		StrokeScales.Insert(NewStrokeScales.GetData(), NewStrokeScales.Num(), StrokeScaleStart);
	}
	Private::ShiftRangesAfter(StrokeRanges, InIndex, NewStrokeScales.Num() - (StrokeScaleEnd - StrokeScaleStart));
}

bool FDoodleStrokes::AreStrokeScalesValid() const
{
	if (StrokeRanges.Num() != PointRanges.Num() || !Algo::IsSorted(StrokeRanges))
	{
		return false;
	}

	if (StrokeRanges.IsEmpty())
	{
		return StrokeScales.IsEmpty();
	}

	if (StrokeRanges[0] != 0 || StrokeRanges.Last() > StrokeScales.Num())
	{
		return false;
	}

	for (int32 Index = 0; Index < StrokeRanges.Num(); ++Index)
	{
		const int32 PointCount = Private::GetRangeEnd(PointRanges, Index, Points.Num()) - PointRanges[Index];
		const int32 StrokeScaleCount = Private::GetRangeEnd(StrokeRanges, Index, StrokeScales.Num()) - StrokeRanges[Index];
		if (StrokeScaleCount != 0 && StrokeScaleCount != PointCount)
		{
			return false;
		}
	}
	return true;
}

void FDoodleStrokes::EnsureValidStrokeScales()
{
	if (!ensureMsgf(AreStrokeScalesValid(), TEXT("The stroke scales do not range over the strokes. Every stroke is left at its brush size.")))
	{
		StrokeRanges.Init(0, PointRanges.Num());
		StrokeScales.Empty();
	}
}

} // UE::Doodle
