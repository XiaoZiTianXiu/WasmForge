// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoEraser.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Containers/Array.h"
#include "Containers/BitArray.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Geometry/DoodleGeoScene.h"
#include "Math/Box2D.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Primitives/DoodleEraser.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/**
 * Adds the points of the given erasers' paths near the given bounds. Also adds the index of each segment's start point, and the tip of each stroke.
 * The erasers must all erase one primitive. Erasers in a row with the same id are one stroke. Strokes are numbered starting from the given first stroke.
 */
void AddEraseSegments(TArray<FGeometryErasePoint>& OutPoints, TArray<int32>& OutStarts, TArray<FEraserTip>& OutStrokes, const FDoodleErasers& InErasers, TConstArrayView<int32> InEraserIndices, const FBox2f& InPrimitiveBounds, int32 InFirstStroke)
{
	if (!InPrimitiveBounds.bIsValid)
	{
		return;
	}

	const TConstArrayView<FGuid> EraserIds = InErasers.GetIds();
	const FGuid* PreviousEraserId = nullptr;
	for (const int32 EraserIndex : InEraserIndices)
	{
		const FEraserStyle Style = InErasers.GetStyle(EraserIndex);

		// One drag gives a primitive a path for each time it crosses it. They are one stroke, so their fades don't add up where they overlap.
		if (!PreviousEraserId || *PreviousEraserId != EraserIds[EraserIndex])
		{
			OutStrokes.Add(Style.Tip);
		}
		PreviousEraserId = &EraserIds[EraserIndex];
		const int32 Stroke = InFirstStroke + OutStrokes.Num() - 1;

		const TConstArrayView<FVector2f> Points = InErasers.GetPoints(EraserIndex);
		const TConstArrayView<float> StrokeScales = InErasers.GetStrokeScales(EraserIndex);
		const float BrushRadius = Style.Size * 0.5f;

		if (Points.IsEmpty() || BrushRadius <= 0.f)
		{
			continue;
		}

		auto MakePoint = [&Points, &StrokeScales, BrushRadius, Stroke](int32 InPointIndex)
			{
				const float StrokeScale = StrokeScales.IsValidIndex(InPointIndex) ? StrokeScales[InPointIndex] : 1.f;
				return FGeometryErasePoint
					{
						.Position = Points[InPointIndex],
						.Radius = BrushRadius * StrokeScale,
						.Stroke = Stroke,
					};
			};

		// Index into Points of the last point added, so that a segment going on from the one before shares its start
		int32 LastAddedPointIndex = INDEX_NONE;

		auto AddSegmentNearPrimitive = [&OutPoints, &OutStarts, &InPrimitiveBounds, &MakePoint, &LastAddedPointIndex](int32 InStartIndex, int32 InEndIndex)
			{
				const FGeometryErasePoint Start = MakePoint(InStartIndex);
				const FGeometryErasePoint End = MakePoint(InEndIndex);

				FBox2f SegmentBounds(ForceInit);
				SegmentBounds += Start.Position;
				SegmentBounds += End.Position;
				SegmentBounds = SegmentBounds.ExpandBy(FMath::Max(Start.Radius, End.Radius));

				if (!SegmentBounds.Intersect(InPrimitiveBounds))
				{
					return;
				}

				if (LastAddedPointIndex != InStartIndex)
				{
					OutPoints.Add(Start);
				}

				OutStarts.Add(OutPoints.Num() - 1);
				OutPoints.Add(End);
				LastAddedPointIndex = InEndIndex;
			};

		// A single point erases as a disk, with a segment that ends where it starts
		if (Points.Num() == 1)
		{
			AddSegmentNearPrimitive(0, 0);
			continue;
		}

		for (int32 PointIndex = 0; PointIndex + 1 < Points.Num(); ++PointIndex)
		{
			AddSegmentNearPrimitive(PointIndex, PointIndex + 1);
		}
	}
}

/** Distance from a point to a segment's path, and the segment's radius at the closest point */
struct FEraseSegmentProjection
{
	float Distance = 0.f;
	float Radius = 0.f;
};

/** Projects the given point on the path of the segment between the given points */
FEraseSegmentProjection ProjectOnEraseSegment(const FGeometryErasePoint& InStart, const FGeometryErasePoint& InEnd, FVector2f InPoint)
{
	const FVector2f Segment = InEnd.Position - InStart.Position;
	const float SegmentLengthSquared = Segment.SizeSquared();

	float ProjectionAlpha = 0.f;
	if (SegmentLengthSquared > 0.f)
	{
		// The point's projection on the segment, as a fraction of the segment's length
		const float ProjectionFraction = FVector2f::DotProduct(InPoint - InStart.Position, Segment) / SegmentLengthSquared;
		ProjectionAlpha = FMath::Clamp(ProjectionFraction, 0.f, 1.f);
	}

	// Uses the radius at the closest point. A stroke's width changes slowly, so this is close enough.
	return FEraseSegmentProjection
		{
			.Distance = FVector2f::Distance(InPoint, InStart.Position + Segment * ProjectionAlpha),
			.Radius = FMath::Lerp(InStart.Radius, InEnd.Radius, ProjectionAlpha),
		};
}

/** Returns whether the segment between the given points erases the point. DoodleErase.ush must test samples the same way. */
bool DoesSegmentErase(const FGeometryErasePoint& InStart, const FGeometryErasePoint& InEnd, FVector2f InPoint)
{
	const FEraseSegmentProjection Projection = ProjectOnEraseSegment(InStart, InEnd, InPoint);
	return Projection.Distance <= Projection.Radius;
}

/** Returns whether the segment between the given points erases all of the convex polygon */
bool DoesSegmentEraseWholePolygon(const FGeometryErasePoint& InStart, const FGeometryErasePoint& InEnd, TConstArrayView<FVector2f> InPolygon)
{
	// Before the segment's start, between its ends and past its end, the distance to the path less the radius is convex.
	// So it is highest at a corner of the polygon, or where an edge goes from one of those parts into another.
	const FVector2f Segment = InEnd.Position - InStart.Position;
	const float LengthSquared = Segment.SizeSquared();
	for (int32 Index = 0; Index < InPolygon.Num(); ++Index)
	{
		const FVector2f& Start = InPolygon[Index];
		const FVector2f& End = InPolygon[Index + 1 < InPolygon.Num() ? Index + 1 : 0];
		if (!DoesSegmentErase(InStart, InEnd, Start))
		{
			return false;
		}

		// How far along the segment the edge's ends are, times its length. The segment starts at zero and ends at its length squared.
		const float StartAlong = FVector2f::DotProduct(Start - InStart.Position, Segment);
		const float EndAlong = FVector2f::DotProduct(End - InStart.Position, Segment);
		for (const float Line : { 0.f, LengthSquared })
		{
			const bool bStartBefore = StartAlong < Line;
			const bool bEndBefore = EndAlong < Line;
			if (bStartBefore != bEndBefore)
			{
				const FVector2f Crossing = FMath::Lerp(Start, End, (StartAlong - Line) / (StartAlong - EndAlong));
				if (!DoesSegmentErase(InStart, InEnd, Crossing))
				{
					return false;
				}
			}
		}
	}
	return true;
}

/** Segments of some erasers of one primitive, near its geometry */
struct FEraseSegments
{
	/** Points of the erasers' paths, one path after the other. Two segments that follow each other share a point. */
	TArray<FGeometryErasePoint> Points;

	/** Index of each segment's start in Points. A segment ends at the next point. */
	TArray<int32> Starts;

	/** Tip of each stroke, in the order of the erasers */
	TArray<FEraserTip> Strokes;
};

/** Gathers the segments of the erasers at the given indices near the given bounds. The erasers must all erase one primitive. Strokes are numbered starting from the given first stroke. */
FEraseSegments GatherEraseSegments(const FDoodleErasers& InErasers, TConstArrayView<int32> InEraserIndices, const FBox2f& InPrimitiveBounds, int32 InFirstStroke)
{
	int32 PointCount = 0;
	for (const int32 EraserIndex : InEraserIndices)
	{
		PointCount += InErasers.GetPoints(EraserIndex).Num();
	}

	FEraseSegments Segments;
	Segments.Points.Reserve(PointCount + InEraserIndices.Num());
	Segments.Starts.Reserve(PointCount);
	Segments.Strokes.Reserve(InEraserIndices.Num());

	AddEraseSegments(Segments.Points, Segments.Starts, Segments.Strokes, InErasers, InEraserIndices, InPrimitiveBounds, InFirstStroke);
	return Segments;
}

/** Gets how much one soft or partial stroke leaves visible at a point, from 0 to 1. The fraction is the point's distance divided by the stroke's radius there. It must match DoodleEraseStroke.ush. */
float GetStrokeVisibility(float InFraction, const FEraserTip& InTip)
{
	// DoodleEraseStroke.ush also widens the fade to at least a pixel
	constexpr float MinFade = 1e-4f;
	const float Fade = FMath::Max(1.f - InTip.Hardness, MinFade);
	return 1.f - InTip.Opacity * (1.f - FMath::SmoothStep(1.f - Fade, 1.f, InFraction));
}

/** A segment, with the radius it erases fully at each end */
struct FFullEraseSegment
{
	FGeometryErasePoint Start;
	FGeometryErasePoint End;
};

struct FErasePolygon
{
	/** Corners of the polygon, in order around it */
	TArray<FVector2f, TInlineAllocator<8>> Vertices;
};
/** Returns the part of the convex polygon where the dot product with the given direction is at most the given limit */
FErasePolygon ClipToHalfPlane(TConstArrayView<FVector2f> InPolygon, FVector2f InDirection, float InLimit)
{
	FErasePolygon Clipped;
	for (int32 Index = 0; Index < InPolygon.Num(); ++Index)
	{
		const FVector2f& Start = InPolygon[Index];
		const FVector2f& End = InPolygon[Index + 1 < InPolygon.Num() ? Index + 1 : 0];

		const float StartSide = FVector2f::DotProduct(Start, InDirection) - InLimit;
		const float EndSide = FVector2f::DotProduct(End, InDirection) - InLimit;
		const bool bStartInside = StartSide <= 0.f;
		const bool bEndInside = EndSide <= 0.f;

		if (bStartInside)
		{
			Clipped.Vertices.Add(Start);
		}

		if (bStartInside != bEndInside)
		{
			Clipped.Vertices.Add(FMath::Lerp(Start, End, StartSide / (StartSide - EndSide)));
		}
	}
	return Clipped;
}

/** Gets double the polygon's area. It is negative when the vertices turn clockwise. */
float GetDoubleArea(TConstArrayView<FVector2f> InPolygon)
{
	float DoubleArea = 0.f;
	for (int32 Index = 2; Index < InPolygon.Num(); ++Index)
	{
		DoubleArea += FVector2f::CrossProduct(InPolygon[Index - 1] - InPolygon[0], InPolygon[Index] - InPolygon[0]);
	}
	return DoubleArea;
}

/** Returns whether the given segments erase all of the convex polygon. Gaps narrower than about three times the given size can be missed. */
bool IsPolygonErasedBySegments(TConstArrayView<FFullEraseSegment> InSegments, TConstArrayView<FVector2f> InPolygon, float InMinPartSize)
{
	FBox2f Bounds(ForceInit);
	FVector2f Middle = FVector2f::ZeroVector;
	for (const FVector2f& Vertex : InPolygon)
	{
		Bounds += Vertex;
		Middle += Vertex / static_cast<float>(InPolygon.Num());
	}
	const FVector2f Center = Bounds.GetCenter();
	const float HalfDiagonal = Bounds.GetExtent().Size();

	TArray<FFullEraseSegment, TInlineAllocator<32>> Reaching;
	for (const FFullEraseSegment& Segment : InSegments)
	{
		if (ProjectOnEraseSegment(Segment.Start, Segment.End, Center).Distance > FMath::Max(Segment.Start.Radius, Segment.End.Radius) + HalfDiagonal)
		{
			continue;
		}

		if (DoesSegmentEraseWholePolygon(Segment.Start, Segment.End, InPolygon))
		{
			return true;
		}

		Reaching.Add(Segment);
	}

	// A corner or the middle that no segment erases is shown
	auto IsErased = [&Reaching](const FVector2f& InPoint)
		{
			return Algo::AnyOf(Reaching,
				[&InPoint](const FFullEraseSegment& InSegment)
				{
					return DoesSegmentErase(InSegment.Start, InSegment.End, InPoint);
				});
		};

	if (!IsErased(Middle) || !Algo::AllOf(InPolygon, IsErased))
	{
		return false;
	}

	// No one segment erases all of the polygon, so its parts are tested. A part this small is taken as erased.
	if (Bounds.GetSize().GetMax() <= InMinPartSize)
	{
		return true;
	}

	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		// The low or the high half along each axis
		const float SideX = (Quarter & 1) ? -1.f : 1.f;
		const float SideY = (Quarter & 2) ? -1.f : 1.f;
		const FErasePolygon Part = ClipToHalfPlane(ClipToHalfPlane(InPolygon, FVector2f(SideX, 0.f), SideX * Center.X).Vertices, FVector2f(0.f, SideY), SideY * Center.Y);

		// A part too small to hold a gap is skipped
		if (FMath::Abs(GetDoubleArea(Part.Vertices)) > FMath::Square(InMinPartSize) && !IsPolygonErasedBySegments(Reaching, Part.Vertices, InMinPartSize))
		{
			return false;
		}
	}
	return true;
}

} // Anonymous namespace
} // Private

TSharedPtr<const FGeometryPrimitiveErase> BuildPrimitiveErase(const FBox2f& InBounds, const FDoodleErasers& InErasers, TConstArrayView<int32> InEraserIndices, const TSharedPtr<const FGeometryPrimitiveErase>& InEarlier, int32 InFirstNewEraser)
{
	if (!InBounds.bIsValid)
	{
		return nullptr;
	}

	// Cells are about TargetCellSize wide, so a pixel tests few segments. There are at most MaxCellsAlongAxis along each side.
	constexpr float TargetCellSize = 4.f;
	constexpr int32 MaxCellsAlongAxis = 256;
	const FVector2f Extent = InBounds.GetSize();

	const TSharedRef<FGeometryPrimitiveErase> Erase = MakeShared<FGeometryPrimitiveErase>();
	Erase->Origin = InBounds.Min;
	Erase->CellSize = FMath::Max(TargetCellSize, Extent.GetMax() / MaxCellsAlongAxis);
	Erase->Width = FMath::Max(FMath::CeilToInt(Extent.X / Erase->CellSize), 1);
	Erase->Height = FMath::Max(FMath::CeilToInt(Extent.Y / Erase->CellSize), 1);

	const int32 CellCount = Erase->Width * Erase->Height;
	const float HalfDiagonal = UE_HALF_SQRT_2 * Erase->CellSize;

	// Earlier data over other cells can't be added to, so every eraser is read again
	const FGeometryPrimitiveErase* Earlier = InEarlier.Get();
	int32 FirstNewEraser = FMath::Clamp(InFirstNewEraser, 0, InEraserIndices.Num());
	if (Earlier && (Earlier->Origin != Erase->Origin || Earlier->CellSize != Erase->CellSize || Earlier->Width != Erase->Width || Earlier->Height != Erase->Height))
	{
		Earlier = nullptr;
		FirstNewEraser = 0;
	}

	const int32 FirstNewStroke = Earlier ? Earlier->Strokes.Num() : 0;
	const Private::FEraseSegments Gathered = Private::GatherEraseSegments(InErasers, InEraserIndices.RightChop(FirstNewEraser), InBounds, FirstNewStroke);
	if (Gathered.Starts.IsEmpty())
	{
		return Earlier ? InEarlier : nullptr;
	}

	// The earlier cells keep their lists, and the new segments go after them
	TArray<int32> CellCounts;
	CellCounts.SetNumZeroed(CellCount);
	TBitArray<> IsCellErased(false, CellCount);
	if (Earlier)
	{
		for (int32 Cell = 0; Cell < CellCount; ++Cell)
		{
			if (Earlier->IsCellErased(Cell))
			{
				IsCellErased[Cell] = true;
			}
			else
			{
				CellCounts[Cell] = Earlier->GetCellEntries(Cell).Num();
			}
		}
	}

	// The cells each new segment reaches, so they are only found once
	TArray<int32> ReachedCells;
	TArray<int32> ReachedCellEnds;
	ReachedCellEnds.Reserve(Gathered.Starts.Num());
	bool bChangesCells = false;
	for (const int32 Start : Gathered.Starts)
	{
		const FGeometryErasePoint& StartPoint = Gathered.Points[Start];
		const FGeometryErasePoint& EndPoint = Gathered.Points[Start + 1];

		const float MaxRadius = FMath::Max(StartPoint.Radius, EndPoint.Radius);

		// Negative when the stroke erases nothing fully
		const float MinFullEraseRadius = FMath::Min(StartPoint.Radius, EndPoint.Radius) * Gathered.Strokes[StartPoint.Stroke - FirstNewStroke].GetFullEraseScale();

		const FVector2f ReachMin = (FVector2f::Min(StartPoint.Position, EndPoint.Position) - MaxRadius - Erase->Origin) / Erase->CellSize;
		const FVector2f ReachMax = (FVector2f::Max(StartPoint.Position, EndPoint.Position) + MaxRadius - Erase->Origin) / Erase->CellSize;

		const int32 MinX = FMath::Max(FMath::FloorToInt(ReachMin.X), 0);
		const int32 MinY = FMath::Max(FMath::FloorToInt(ReachMin.Y), 0);

		const int32 MaxX = FMath::Min(FMath::FloorToInt(ReachMax.X), Erase->Width - 1);
		const int32 MaxY = FMath::Min(FMath::FloorToInt(ReachMax.Y), Erase->Height - 1);

		for (int32 Y = MinY; Y <= MaxY; ++Y)
		{
			for (int32 X = MinX; X <= MaxX; ++X)
			{
				// Every point of a cell is within half its diagonal of its center.
				// The segment can be wider near some points than near the center, so the wider end's radius is used.
				const FVector2f Center = Erase->Origin + (FVector2f(static_cast<float>(X), static_cast<float>(Y)) + 0.5f) * Erase->CellSize;
				const float Distance = Private::ProjectOnEraseSegment(StartPoint, EndPoint, Center).Distance;
				if (Distance > MaxRadius + HalfDiagonal)
				{
					continue;
				}

				// Reaching a cell that is already erased changes nothing
				const int32 Cell = Y * Erase->Width + X;
				bChangesCells |= !IsCellErased[Cell];
				ReachedCells.Add(Cell);
				++CellCounts[Cell];

				// A cell within the narrower radius is erased all over
				if (Distance + HalfDiagonal <= MinFullEraseRadius)
				{
					IsCellErased[Cell] = true;
				}
			}
		}
		ReachedCellEnds.Add(ReachedCells.Num());
	}

	if (!bChangesCells)
	{
		return Earlier ? InEarlier : nullptr;
	}

	// The new points go after the earlier ones
	TArray<FGeometryErasePoint>& Points = Erase->Points;
	const int32 FirstNewPoint = Earlier ? Earlier->Points.Num() : 0;
	Points.Reserve(FirstNewPoint + Gathered.Points.Num());
	if (Earlier)
	{
		Points.Append(Earlier->Points);
	}
	Points.Append(Gathered.Points);

	Erase->Strokes.Reserve(FirstNewStroke + Gathered.Strokes.Num());
	if (Earlier)
	{
		Erase->Strokes.Append(Earlier->Strokes);
	}
	Erase->Strokes.Append(Gathered.Strokes);

	// An erased cell needs no list
	Erase->CellStarts.SetNum(CellCount + 1);
	TArray<int32> NextEntries;
	NextEntries.SetNum(CellCount);
	int32 EntryCount = 0;
	for (int32 Cell = 0; Cell < CellCount; ++Cell)
	{
		const bool bErased = IsCellErased[Cell];
		Erase->CellStarts[Cell] = static_cast<uint32>(EntryCount) | (bErased ? FGeometryPrimitiveErase::ErasedCell : 0u);
		NextEntries[Cell] = EntryCount;
		EntryCount += bErased ? 0 : CellCounts[Cell];
	}
	Erase->CellStarts[CellCount] = static_cast<uint32>(EntryCount);

	Erase->Entries.SetNum(EntryCount);
	if (Earlier)
	{
		for (int32 Cell = 0; Cell < CellCount; ++Cell)
		{
			if (!IsCellErased[Cell])
			{
				for (const int32 Entry : Earlier->GetCellEntries(Cell))
				{
					Erase->Entries[NextEntries[Cell]++] = Entry;
				}
			}
		}
	}

	int32 FirstReachedCell = 0;
	for (int32 SegmentIndex = 0; SegmentIndex < Gathered.Starts.Num(); ++SegmentIndex)
	{
		const int32 Start = FirstNewPoint + Gathered.Starts[SegmentIndex];
		for (const int32 Cell : TConstArrayView<int32>(ReachedCells).Slice(FirstReachedCell, ReachedCellEnds[SegmentIndex] - FirstReachedCell))
		{
			if (!IsCellErased[Cell])
			{
				Erase->Entries[NextEntries[Cell]++] = Start;
			}
		}
		FirstReachedCell = ReachedCellEnds[SegmentIndex];
	}

	// A cell that its segments cover together is erased too, and needs no list. Only the cells the new segments reach can have changed.
	TBitArray<> IsCellChecked(false, CellCount);
	bool bErasedTogether = false;
	for (const int32 Cell : ReachedCells)
	{
		if (!IsCellChecked[Cell] && !IsCellErased[Cell])
		{
			IsCellChecked[Cell] = true;
			const FVector2f CellMin = Erase->Origin + FVector2f(static_cast<float>(Cell % Erase->Width), static_cast<float>(Cell / Erase->Width)) * Erase->CellSize;
			const FVector2f Corners[4] = { CellMin, CellMin + FVector2f(Erase->CellSize, 0.f), CellMin + FVector2f(Erase->CellSize), CellMin + FVector2f(0.f, Erase->CellSize) };
			if (IsPolygonErased(*Erase, Cell, Corners))
			{
				IsCellErased[Cell] = true;
				bErasedTogether = true;
			}
		}
	}

	// Moves the remaining lists down over the dropped ones
	if (bErasedTogether)
	{
		int32 FirstEntry = 0;
		int32 NextEntry = 0;
		for (int32 Cell = 0; Cell < CellCount; ++Cell)
		{
			const int32 EndEntry = static_cast<int32>(Erase->CellStarts[Cell + 1] & ~FGeometryPrimitiveErase::ErasedCell);
			Erase->CellStarts[Cell] = static_cast<uint32>(NextEntry) | (IsCellErased[Cell] ? FGeometryPrimitiveErase::ErasedCell : 0u);
			for (int32 Entry = FirstEntry; Entry < EndEntry && !IsCellErased[Cell]; ++Entry)
			{
				Erase->Entries[NextEntry++] = Erase->Entries[Entry];
			}
			FirstEntry = EndEntry;
		}
		Erase->CellStarts[CellCount] = static_cast<uint32>(NextEntry);
		Erase->Entries.SetNum(NextEntry);
	}

	// Points that no cell lists a segment of are dropped. The ends of a listed segment stay next to each other.
	TBitArray<> IsPointListed(false, Points.Num());
	for (const int32 Start : Erase->Entries)
	{
		IsPointListed[Start] = true;
		IsPointListed[Start + 1] = true;
	}

	TArray<int32> ListedPointIndices;
	ListedPointIndices.SetNum(Points.Num());
	int32 ListedPointCount = 0;
	for (int32 PointIndex = 0; PointIndex < Points.Num(); ++PointIndex)
	{
		ListedPointIndices[PointIndex] = ListedPointCount;
		if (IsPointListed[PointIndex])
		{
			Points[ListedPointCount++] = Points[PointIndex];
		}
	}
	Points.SetNum(ListedPointCount);

	for (int32& Entry : Erase->Entries)
	{
		Entry = ListedPointIndices[Entry];
	}

	// Strokes with no points left are removed too. Then the strokes are the same whether the data was built all at once or step by step.
	TArray<int32> KeptStrokeIndices;
	TArray<FEraserTip> KeptStrokes;

	KeptStrokeIndices.Init(INDEX_NONE, Erase->Strokes.Num());
	KeptStrokes.Reserve(Erase->Strokes.Num());

	for (FGeometryErasePoint& Point : Points)
	{
		int32& KeptStrokeIndex = KeptStrokeIndices[Point.Stroke];
		if (KeptStrokeIndex == INDEX_NONE)
		{
			KeptStrokeIndex = KeptStrokes.Add(Erase->Strokes[Point.Stroke]);
		}
		Point.Stroke = KeptStrokeIndex;
	}

	Erase->Strokes = MoveTemp(KeptStrokes);
	return Erase;
}

bool IsPointErased(const FGeometryPrimitiveErase& InErase, FVector2f InPoint)
{
	const int32 CellIndex = InErase.GetCellIndex(InPoint);
	if (InErase.IsCellErased(CellIndex))
	{
		return true;
	}

	for (const int32 Start : InErase.GetCellEntries(CellIndex))
	{
		const FGeometryErasePoint& StartPoint = InErase.Points[Start];
		const Private::FEraseSegmentProjection Projection = Private::ProjectOnEraseSegment(StartPoint, InErase.Points[Start + 1], InPoint);
		if (Projection.Distance <= Projection.Radius * InErase.Strokes[StartPoint.Stroke].GetFullEraseScale())
		{
			return true;
		}
	}
	return false;
}

float GetPointVisibility(const FGeometryPrimitiveErase& InErase, FVector2f InPoint)
{
	// Below half of one 8-bit step, more strokes can't change what is shown. Must match DoodleErase.ush.
	constexpr float MinVisibility = 0.5f * (1.f / 255.f);
	constexpr float MinRadius = 1e-4f;

	// A cell lists the segments of each stroke next to each other. Each stroke fades as much as its closest segment, and the fades of the strokes are multiplied.
	// A stroke is applied when the next one starts. The loop starts with a stroke of no opacity, so applying it changes nothing.
	float Visibility = 1.f;
	int32 Stroke = INDEX_NONE;
	float Fraction = 0.f;

	FEraserTip Tip;
	Tip.Opacity = 0.f;

	for (const int32 Start : InErase.GetCellEntries(InErase.GetCellIndex(InPoint)))
	{
		if (Visibility < MinVisibility)
		{
			break;
		}

		const FGeometryErasePoint& StartPoint = InErase.Points[Start];

		const FEraserTip& SegmentTip = InErase.Strokes[StartPoint.Stroke];
		if (SegmentTip.IsHard())
		{
			continue;
		}

		if (StartPoint.Stroke != Stroke)
		{
			Visibility *= Private::GetStrokeVisibility(Fraction, Tip);
			Stroke = StartPoint.Stroke;
			Tip = SegmentTip;
			Fraction = TNumericLimits<float>::Max();
		}

		const Private::FEraseSegmentProjection Projection = Private::ProjectOnEraseSegment(StartPoint, InErase.Points[Start + 1], InPoint);
		Fraction = FMath::Min(Fraction, Projection.Distance / FMath::Max(Projection.Radius, MinRadius));
	}

	return Visibility * Private::GetStrokeVisibility(Fraction, Tip);
}

bool IsPolygonErased(const FGeometryPrimitiveErase& InErase, int32 InCellIndex, TConstArrayView<FVector2f> InPolygon)
{
	if (InErase.IsCellErased(InCellIndex))
	{
		return true;
	}

	// Only strokes at full opacity erase fully, out to their radius times their hardness
	const TConstArrayView<int32> Entries = InErase.GetCellEntries(InCellIndex);

	TArray<Private::FFullEraseSegment, TInlineAllocator<32>> Segments;
	Segments.Reserve(Entries.Num());

	for (const int32 Start : Entries)
	{
		Private::FFullEraseSegment Segment
			{
				.Start = InErase.Points[Start],
				.End = InErase.Points[Start + 1]
			};

		const float FullEraseScale = InErase.Strokes[Segment.Start.Stroke].GetFullEraseScale();
		if (FullEraseScale >= 0.f)
		{
			Segment.Start.Radius *= FullEraseScale;
			Segment.End.Radius *= FullEraseScale;
			Segments.Add(Segment);
		}
	}

	// Gaps narrower than about three times this can be missed. It is a tiny part of a cell.
	const float MinPartSize = InErase.CellSize * 0.0005f;
	return Private::IsPolygonErasedBySegments(Segments, InPolygon, MinPartSize);
}

} // UE::Doodle
