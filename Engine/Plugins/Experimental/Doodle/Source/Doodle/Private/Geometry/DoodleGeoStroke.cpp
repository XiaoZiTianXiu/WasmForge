// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoStroke.h"
#include "CircleTypes.h"
#include "Containers/Array.h"
#include "LineTypes.h"
#include "Math/UnrealMathUtility.h"
#include "Polygon2.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Distance under which disks are considered the same */
constexpr double DiskTolerance = 1e-3;

/** Most segments a round join or cap spends per radian it turns */
constexpr double MaxRoundStepsPerRadian = 10.0;

/** Returns the radius of the disk at the given point */
double GetDiskRadius(const FPolylineStyle& InStyle, int32 InPointIndex)
{
	// No stroke scales means the same width everywhere
	const float StrokeScale = InStyle.StrokeScales.IsEmpty() ? 1.f : InStyle.StrokeScales[InPointIndex];
	return static_cast<double>(InStyle.BrushSize) * StrokeScale * 0.5;
}

/** Returns true if the two given disks are the same */
bool EqualsDisk(const Geometry::FCircle2d& InA, const Geometry::FCircle2d& InB)
{
	return InA.Center.Equals(InB.Center, DiskTolerance)
		&& FMath::IsNearlyEqual(InA.Radius, InB.Radius, DiskTolerance);
}

/** Returns true if the outer disk covers the whole inner disk */
bool ContainsDisk(const Geometry::FCircle2d& InOuter, const Geometry::FCircle2d& InInner)
{
	return FVector2d::Distance(InOuter.Center, InInner.Center) + InInner.Radius <= InOuter.Radius + DiskTolerance;
}

/** Gets the counter-clockwise angle from the source to the target vector in range [0, 2pi) */
double GetAngleCCW(const FVector2d& InSource, const FVector2d& InTarget)
{
	const double Angle = FMath::Atan2(InSource.X * InTarget.Y - InSource.Y * InTarget.X, InSource.Dot(InTarget));
	return Angle < 0.0 ? Angle + UE_DOUBLE_TWO_PI : Angle;
}

/** Arc segments per radian at the given radius */
double GetRoundStepsPerRadian(double InRadius)
{
	constexpr double StepsPerRadianMultiplier = 3.0;

	const double ArcTolerance = FMath::LogX(10.0, 2.0 + InRadius) * 0.25; // empirically derived
	const double StepAngle = 2.0 * FMath::Acos(FMath::Clamp(1.0 - ArcTolerance / InRadius, -1.0, 1.0));

	return FMath::Min(StepsPerRadianMultiplier / StepAngle, MaxRoundStepsPerRadian);
}

/** Appends the points of an arc around the disk, without its two ends. The arc turns counter-clockwise from the given direction. */
void AppendArcInterior(TArray<FVector2d>& OutPath, const Geometry::FCircle2d& InDisk, const FVector2d& InFromDirection, double InSweep)
{
	const int32 SegmentCount = FMath::Max(1, FMath::CeilToInt32(InSweep * GetRoundStepsPerRadian(InDisk.Radius)));
	const double StepAngle = InSweep / SegmentCount;

	for (int32 SegmentIndex = 1; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		double Sin, Cos;
		FMath::SinCos(&Sin, &Cos, StepAngle * SegmentIndex);

		const FVector2d Direction(InFromDirection.X * Cos - InFromDirection.Y * Sin, InFromDirection.X * Sin + InFromDirection.Y * Cos);
		OutPath.Add(InDisk.Center + Direction * InDisk.Radius);
	}
}

/** Gets the normals of the two lines that touch both disks, one on each side. The disks must not contain each other. */
void GetTangentNormals(const Geometry::FCircle2d& InSource, const Geometry::FCircle2d& InTarget, FVector2d& OutRight, FVector2d& OutLeft)
{
	const FVector2d Delta = InTarget.Center - InSource.Center;
	const double InvDistance = 1.0 / Delta.Length();

	const FVector2d Direction = Delta * InvDistance;
	const FVector2d Right(Direction.Y, -Direction.X);

	const double Sin = (InSource.Radius - InTarget.Radius) * InvDistance;
	const double Cos = FMath::Sqrt(FMath::Max(0.0, 1.0 - Sin * Sin));

	OutRight = Right * Cos + Direction * Sin;
	OutLeft = -Right * Cos + Direction * Sin;
}

/** The disks of a stroke's points, split into runs. In a run, no disk contains the next one. */
struct FStrokeRuns
{
	TArray<Geometry::FCircle2d> Disks;

	/** Index of the disk each run starts at */
	TArray<int32> RunStarts;

	int32 Num() const
	{
		return RunStarts.Num();
	}

	TConstArrayView<Geometry::FCircle2d> GetRunChecked(int32 InRunIndex) const
	{
		const int32 RunStart = RunStarts[InRunIndex];
		const int32 RunEnd = RunStarts.IsValidIndex(InRunIndex + 1)
			? RunStarts[InRunIndex + 1]
			: Disks.Num();

		return TConstArrayView<Geometry::FCircle2d>(Disks).Slice(RunStart, RunEnd - RunStart);
	}
};

/** Converts the points into runs of disks */
void GatherStrokeRuns(TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle, FStrokeRuns& OutRuns)
{
	OutRuns.Disks.Reset(InPoints.Num());
	OutRuns.RunStarts.Reset();

	// A run of a single disk adds nothing if the disk before or after it covers it
	auto DropCoveredLastRun = [&OutRuns](bool bInCoveredByNext)
		{
			const int32 LastRunStart = OutRuns.RunStarts.IsEmpty() ? INDEX_NONE : OutRuns.RunStarts.Last();
			const bool bSingleDiskRun = LastRunStart != INDEX_NONE && LastRunStart == OutRuns.Disks.Num() - 1;
			if (bSingleDiskRun && (bInCoveredByNext || (LastRunStart > 0 && ContainsDisk(OutRuns.Disks[LastRunStart - 1], OutRuns.Disks.Last()))))
			{
				OutRuns.Disks.Pop(EAllowShrinking::No);
				OutRuns.RunStarts.Pop(EAllowShrinking::No);
			}
		};

	auto AddDisk =
		[&OutRuns, &DropCoveredLastRun](const Geometry::FCircle2d& InDisk)
		{
			if (!OutRuns.Disks.IsEmpty())
			{
				if (EqualsDisk(InDisk, OutRuns.Disks.Last()))
				{
					return;
				}

				const bool bInsidePrevious = ContainsDisk(OutRuns.Disks.Last(), InDisk);
				const bool bContainsPrevious = ContainsDisk(InDisk, OutRuns.Disks.Last());
				if (!bInsidePrevious && !bContainsPrevious)
				{
					OutRuns.Disks.Add(InDisk);
					return;
				}

				DropCoveredLastRun(bContainsPrevious);
			}

			OutRuns.RunStarts.Add(OutRuns.Disks.Num());
			OutRuns.Disks.Add(InDisk);
		};

	for (int32 PointIndex = 0; PointIndex < InPoints.Num(); ++PointIndex)
	{
		AddDisk(Geometry::FCircle2d(FVector2d(InPoints[PointIndex]), GetDiskRadius(InStyle, PointIndex)));
	}

	DropCoveredLastRun(/*bInCoveredByNext*/false);
}

/** Number of segments around a whole circle of the given radius */
int32 GetCircleSegmentCount(double InRadius)
{
	return FMath::Max(8, FMath::CeilToInt32(UE_DOUBLE_TWO_PI * GetRoundStepsPerRadian(InRadius)));
}

Geometry::FPolygon2d MakeDiskPolygon(const Geometry::FCircle2d& InDisk)
{
	Geometry::FPolygon2d Circle = Geometry::FPolygon2d::MakeCircle(InDisk.Radius, GetCircleSegmentCount(InDisk.Radius));
	Circle.Translate(InDisk.Center);
	return Circle;
}

void AddTriangleFan(const FGeometryBuilder& InBuilder, TConstArrayView<int32> InVertices)
{
	for (int32 Index = 1; Index + 1 < InVertices.Num(); ++Index)
	{
		InBuilder.AddTriangle(InVertices[0], InVertices[Index + 1], InVertices[Index]);
	}
}

/** A corner of a segment's quad, on the disk at that end of the segment */
struct FJoinCorner
{
	int32 Vertex = INDEX_NONE;

	/** Direction from the disk's center to the corner */
	FVector2d Direction = FVector2d::ZeroVector;

	/** Whether the corner belongs to the leaving quad */
	bool bOnLeavingChord = false;
};

/** The corners of the two quads meeting at a join's disk */
struct FJoinCorners
{
	FJoinCorner ArrivingLeft;
	FJoinCorner ArrivingRight;
	FJoinCorner LeavingLeft;
	FJoinCorner LeavingRight;
};

/** An arc of a join's disk that neither quad covers */
struct FJoinArc
{
	const FJoinCorner* Start = nullptr;
	const FJoinCorner* End = nullptr;
	double Sweep = 0.0;
};

/** Arrays reused from one polygon to the next */
struct FPolygonScratch
{
	TArray<FVector2d> ArcPoints;
	TArray<int32> Vertices;
};

/** Adds the vertices of an arc, without its two ends, to the polygon being built */
void AddArcInteriorVertices(const FGeometryBuilder& InBuilder, const Geometry::FCircle2d& InDisk, const FVector2d& InFromDirection, double InSweep, FPolygonScratch& InOutScratch)
{
	InOutScratch.ArcPoints.Reset();
	AppendArcInterior(InOutScratch.ArcPoints, InDisk, InFromDirection, InSweep);
	for (const FVector2d& ArcPoint : InOutScratch.ArcPoints)
	{
		InOutScratch.Vertices.Add(InBuilder.AddVertex(FVector2f(ArcPoint)));
	}
}

void BuildDiskGeometry(const FGeometryBuilder& InBuilder, const Geometry::FCircle2d& InDisk, FPolygonScratch& InOutScratch)
{
	const Geometry::FPolygon2d Disk = MakeDiskPolygon(InDisk);

	InOutScratch.Vertices.Reset();
	for (const FVector2d& DiskVertex : Disk.GetVertices())
	{
		InOutScratch.Vertices.Add(InBuilder.AddVertex(FVector2f(DiskVertex)));
	}
	AddTriangleFan(InBuilder, InOutScratch.Vertices);
}

/** Adds the round cap at the end of a run */
void BuildCapGeometry(const FGeometryBuilder& InBuilder, const Geometry::FCircle2d& InDisk, const FJoinCorner& InFrom, const FJoinCorner& InTo, FPolygonScratch& InOutScratch)
{
	InOutScratch.Vertices.Reset();
	InOutScratch.Vertices.Add(InFrom.Vertex);
	AddArcInteriorVertices(InBuilder, InDisk, InFrom.Direction, GetAngleCCW(InFrom.Direction, InTo.Direction), InOutScratch);
	InOutScratch.Vertices.Add(InTo.Vertex);
	AddTriangleFan(InBuilder, InOutScratch.Vertices);
}

/** Returns a point inside both quads of a join, on the side of the disk away from the uncovered arc */
FVector2d GetJoinInnerPoint(const Geometry::FCircle2d& InDisk, const FJoinCorners& InCorners, const FJoinArc& InUncoveredArc)
{
	auto GetCornerPoint =
		[&InDisk](const FJoinCorner& InCorner)
		{
			return InDisk.Center + InCorner.Direction * InDisk.Radius;
		};

	const Geometry::FLine2d ArrivingChord = Geometry::FLine2d::FromPoints(GetCornerPoint(InCorners.ArrivingLeft), GetCornerPoint(InCorners.ArrivingRight));
	const Geometry::FLine2d LeavingChord = Geometry::FLine2d::FromPoints(GetCornerPoint(InCorners.LeavingLeft), GetCornerPoint(InCorners.LeavingRight));

	FVector2d Crossing;
	if (!ArrivingChord.IntersectionPoint(LeavingChord, Crossing))
	{
		Crossing = InDisk.Center;
	}

	const bool bArcOnRight = InUncoveredArc.Start == &InCorners.ArrivingRight;
	const FJoinCorner& InnerArriving = bArcOnRight ? InCorners.ArrivingLeft : InCorners.ArrivingRight;
	const FJoinCorner& InnerLeaving = bArcOnRight ? InCorners.LeavingLeft : InCorners.LeavingRight;
	const FVector2d InnerMiddle = (GetCornerPoint(InnerArriving) + GetCornerPoint(InnerLeaving)) * 0.5;

	// Move from the crossing toward the middle of the inner corners. The distance to each chord grows at a steady rate, so stop once the point is MinChordDistance from both.
	constexpr double MinChordDistance = 0.05;
	const double MiddleChordDistance = FMath::Sqrt(FMath::Min(ArrivingChord.DistanceSquared(InnerMiddle), LeavingChord.DistanceSquared(InnerMiddle)));
	const double Alpha = MiddleChordDistance > MinChordDistance ? MinChordDistance / MiddleChordDistance : 1.0;

	return FMath::Lerp(Crossing, InnerMiddle, Alpha);
}

/** Fills the part of a join's disk that neither quad covers */
void AddJoinFillGeometry(const FGeometryBuilder& InBuilder, const Geometry::FCircle2d& InDisk, const FJoinCorners& InCorners, FPolygonScratch& InOutScratch)
{
	const double ArrivingLeftAngle = GetAngleCCW(InCorners.ArrivingRight.Direction, InCorners.ArrivingLeft.Direction);
	const double LeavingRightAngle = GetAngleCCW(InCorners.ArrivingRight.Direction, InCorners.LeavingRight.Direction);
	const double LeavingLeftAngle = LeavingRightAngle + GetAngleCCW(InCorners.LeavingRight.Direction, InCorners.LeavingLeft.Direction);

	// The first gap ends at whichever quad comes first
	const bool bLeavingFirst = LeavingRightAngle < ArrivingLeftAngle;
	const double FirstEndAngle = bLeavingFirst ? LeavingRightAngle : ArrivingLeftAngle;
	const FJoinCorner& FirstEnd = bLeavingFirst ? InCorners.LeavingRight : InCorners.ArrivingLeft;

	TArray<FJoinArc, TInlineAllocator<2>> UncoveredArcs;

	auto AddUncoveredArc =
		[&UncoveredArcs](const FJoinCorner& InStart, double InStartAngle, const FJoinCorner& InEnd, double InEndAngle)
		{
			constexpr double StraightTolerance = 1e-4;
			if (InEndAngle - InStartAngle > StraightTolerance)
			{
				UncoveredArcs.Add(FJoinArc{ .Start = &InStart, .End = &InEnd, .Sweep = InEndAngle - InStartAngle });
			}
		};

	if (LeavingLeftAngle > UE_DOUBLE_TWO_PI)
	{
		// The leaving quad wraps around past the arriving quad's right corner
		AddUncoveredArc(InCorners.LeavingLeft, LeavingLeftAngle - UE_DOUBLE_TWO_PI, FirstEnd, FirstEndAngle);
	}
	else if (LeavingLeftAngle < ArrivingLeftAngle)
	{
		// Keep both arcs, even tiny ones, so the fill needs no vertex in the middle of a quad edge.
		UncoveredArcs.Add(FJoinArc{ .Start = &InCorners.ArrivingRight, .End = &InCorners.LeavingRight, .Sweep = LeavingRightAngle });
		UncoveredArcs.Add(FJoinArc{ .Start = &InCorners.LeavingLeft, .End = &InCorners.ArrivingLeft, .Sweep = ArrivingLeftAngle - LeavingLeftAngle });
	}
	else
	{
		AddUncoveredArc(InCorners.ArrivingRight, 0.0, FirstEnd, FirstEndAngle);
	}

	if (UncoveredArcs.IsEmpty())
	{
		return;
	}

	InOutScratch.Vertices.Reset();
	for (int32 ArcIndex = 0; ArcIndex < UncoveredArcs.Num(); ++ArcIndex)
	{
		const FJoinArc& Arc = UncoveredArcs[ArcIndex];
		InOutScratch.Vertices.Add(Arc.Start->Vertex);
		AddArcInteriorVertices(InBuilder, InDisk, Arc.Start->Direction, Arc.Sweep, InOutScratch);
		InOutScratch.Vertices.Add(Arc.End->Vertex);

		// Switching chords passes through a point inside both quads, not on their edges.
		const FJoinArc& NextArc = UncoveredArcs[ArcIndex + 1 < UncoveredArcs.Num() ? ArcIndex + 1 : 0];
		if (Arc.End->bOnLeavingChord != NextArc.Start->bOnLeavingChord)
		{
			const FVector2d InnerPoint = GetJoinInnerPoint(InDisk, InCorners, Arc);
			InOutScratch.Vertices.Add(InBuilder.AddVertex(FVector2f(InnerPoint)));
		}
	}

	AddTriangleFan(InBuilder, InOutScratch.Vertices);
}

/** Returns the style to build with. Scales that are all the same fold into the brush size, and scales that can't be used are dropped. */
FPolylineStyle ResolveStyle(const FPolylineStyle& InStyle, int32 InPointCount)
{
	if (InStyle.StrokeScales.IsEmpty() || InStyle.StrokeScales.Num() != InPointCount)
	{
		return FPolylineStyle{ .BrushSize = InStyle.BrushSize };
	}

	const bool bInvalidScale = InStyle.StrokeScales.ContainsByPredicate(
		[](float InStrokeScale)
		{
			return InStrokeScale <= 0.f || !FMath::IsFinite(InStrokeScale);
		});

	if (bInvalidScale)
	{
		return FPolylineStyle{ .BrushSize = InStyle.BrushSize };
	}

	const float StrokeScale0 = InStyle.StrokeScales[0];

	const bool bUniformScale = !InStyle.StrokeScales.ContainsByPredicate(
		[StrokeScale0](float InStrokeScale)
		{
			return !FMath::IsNearlyEqual(StrokeScale0, InStrokeScale, UE_SMALL_NUMBER);
		});

	if (bUniformScale)
	{
		return FPolylineStyle{ .BrushSize = InStyle.BrushSize * StrokeScale0 };
	}

	return InStyle;
}

/** A closed loop, as an open path that returns to its start */
struct FClosedPath
{
	TArray<FVector2f> Points;
	TArray<float> StrokeScales;
	float BrushSize = 0.f;

	FPolylineStyle GetStyle() const
	{
		return FPolylineStyle{ .BrushSize = BrushSize, .StrokeScales = StrokeScales };
	}
};

/** Makes the open path that strokes a closed loop through the points. End points whose disk a neighbor covers are left out. */
void MakeClosedPath(TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle, FClosedPath& OutPath)
{
	OutPath.Points.Reset();
	OutPath.StrokeScales.Reset();

	if (InPoints.IsEmpty())
	{
		return;
	}

	const FPolylineStyle Style = ResolveStyle(InStyle, InPoints.Num());
	const TConstArrayView<float> StrokeScales = Style.StrokeScales;
	OutPath.BrushSize = Style.BrushSize;

	auto GetDisk = [InPoints, &Style](int32 InIndex)
		{
			return Geometry::FCircle2d(FVector2d(InPoints[InIndex]), GetDiskRadius(Style, InIndex));
		};

	int32 FirstIndex = 0;
	while (FirstIndex < InPoints.Num() - 1 && ContainsDisk(GetDisk(FirstIndex + 1), GetDisk(FirstIndex)))
	{
		++FirstIndex;
	}

	int32 LastIndex = InPoints.Num() - 1;
	while (LastIndex > FirstIndex && ContainsDisk(GetDisk(LastIndex - 1), GetDisk(LastIndex)))
	{
		--LastIndex;
	}

	const int32 KeptCount = LastIndex - FirstIndex + 1;
	OutPath.Points.Reserve(KeptCount + 1);
	OutPath.Points.Append(InPoints.Slice(FirstIndex, KeptCount));
	if (!StrokeScales.IsEmpty())
	{
		OutPath.StrokeScales.Reserve(KeptCount + 1);
		OutPath.StrokeScales.Append(StrokeScales.Slice(FirstIndex, KeptCount));
	}

	if (KeptCount > 1)
	{
		OutPath.Points.Add(InPoints[FirstIndex]);
		if (!StrokeScales.IsEmpty())
		{
			OutPath.StrokeScales.Add(StrokeScales[FirstIndex]);
		}
	}
}

} // Anonymous namespace
} // Private

bool HasValidPath(TConstArrayView<FVector2f> InPoints)
{
	if (InPoints.IsEmpty())
	{
		return false;
	}

	const FVector2f FirstPoint = InPoints[0];
	for (const FVector2f& Point : InPoints.RightChop(1))
	{
		if (!FirstPoint.Equals(Point))
		{
			return true;
		}
	}
	return false;
}

FGeometrySize GetPolylineGeometrySize(int32 InPointCount, const FPolylineStyle& InStyle)
{
	if (InPointCount <= 0 || InStyle.BrushSize <= 0.f)
	{
		return FGeometrySize();
	}

	const FPolylineStyle Style = Private::ResolveStyle(InStyle, InPointCount);

	FGeometrySize Size;
	Size.Bound = EGeometrySizeBound::UpperBound;

	int32 MaxCircleSegmentCount = 0;
	for (int32 PointIndex = 0; PointIndex < InPointCount; ++PointIndex)
	{
		const int32 CircleSegmentCount = Private::GetCircleSegmentCount(Private::GetDiskRadius(Style, PointIndex));
		MaxCircleSegmentCount = FMath::Max(MaxCircleSegmentCount, CircleSegmentCount);

		if (PointIndex == 0 || PointIndex == InPointCount - 1)
		{
			// An end cap or a single disk need only the circle segment count
			Size.VertexCount += CircleSegmentCount;
			Size.TriangleCount += CircleSegmentCount;
		}
		else
		{
			// A join fills at most its whole disk, plus one point inside the quads
			Size.VertexCount += CircleSegmentCount + 1;
			Size.TriangleCount += CircleSegmentCount + 2;
		}
	}

	// Each segment adds at most four vertices
	const int32 SegmentCount = InPointCount - 1;
	Size.VertexCount += SegmentCount * 4;
	Size.TriangleCount += SegmentCount * 2;

	// If every disk but one is inside another, only one circle is left
	Size.VertexCount = FMath::Max(Size.VertexCount, MaxCircleSegmentCount);
	Size.TriangleCount = FMath::Max(Size.TriangleCount, MaxCircleSegmentCount);
	return Size;
}

void BuildPolylineGeometry(const FGeometryBuilder& InBuilder, TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle)
{
	if (InPoints.IsEmpty() || InStyle.BrushSize <= 0.f)
	{
		return;
	}

	Private::FStrokeRuns Runs;
	Private::GatherStrokeRuns(InPoints, Private::ResolveStyle(InStyle, InPoints.Num()), Runs);

	Private::FPolygonScratch Scratch;

	auto AddPoint = [&InBuilder](const FVector2d& InPoint)
		{
			return InBuilder.AddVertex(FVector2f(InPoint));
		};

	for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
	{
		const TConstArrayView<Geometry::FCircle2d> Disks = Runs.GetRunChecked(RunIndex);
		if (Disks.Num() == 1)
		{
			Private::BuildDiskGeometry(InBuilder, Disks[0], Scratch);
			continue;
		}

		// The previous quad's end corners
		Private::FJoinCorner ArrivingLeft;
		Private::FJoinCorner ArrivingRight;

		for (int32 SegmentIndex = 0; SegmentIndex < Disks.Num() - 1; ++SegmentIndex)
		{
			const Geometry::FCircle2d& Start = Disks[SegmentIndex];
			const Geometry::FCircle2d& End = Disks[SegmentIndex + 1];

			FVector2d Right;
			FVector2d Left;
			Private::GetTangentNormals(Start, End, Right, Left);

			// Reuse the previous quad's end corners if they are very close, so the two quads share an edge.
			// Reusing corners a distance D apart moves the outline by about D * D / (2 * Radius).
			// The turn must also be small, so the shift stays a small part of a thin stroke's width.
			constexpr double MaxOutlineShift = 0.01;
			constexpr double MaxNormalDistSquared = 0.1;

			const double LeftNormalDistSquared = FVector2d::DistSquared(Left, ArrivingLeft.Direction);
			const double RightNormalDistSquared = FVector2d::DistSquared(Right, ArrivingRight.Direction);

			const bool bShareCorners = SegmentIndex > 0
				&& LeftNormalDistSquared <= MaxNormalDistSquared
				&& RightNormalDistSquared <= MaxNormalDistSquared
				&& Start.Radius * LeftNormalDistSquared <= 2.0 * MaxOutlineShift
				&& Start.Radius * RightNormalDistSquared <= 2.0 * MaxOutlineShift;

			int32 StartLeftVertex = ArrivingLeft.Vertex;
			int32 StartRightVertex = ArrivingRight.Vertex;

			if (!bShareCorners)
			{
				StartLeftVertex = AddPoint(Start.Center + Left * Start.Radius);
				StartRightVertex = AddPoint(Start.Center + Right * Start.Radius);
			}

			const int32 EndLeftVertex = AddPoint(End.Center + Left * End.Radius);
			const int32 EndRightVertex = AddPoint(End.Center + Right * End.Radius);

			if (SegmentIndex == 0)
			{
				Private::BuildCapGeometry(InBuilder, Start,
					{
						.Vertex = StartLeftVertex,
						.Direction = Left
					},
					{
						.Vertex = StartRightVertex,
						.Direction = Right
					}, Scratch);
			}
			else if (!bShareCorners)
			{
				const Private::FJoinCorners Corners
					{
						.ArrivingLeft  = ArrivingLeft,
						.ArrivingRight = ArrivingRight,
						.LeavingLeft   = { .Vertex = StartLeftVertex,  .Direction = Left,  .bOnLeavingChord = true },
						.LeavingRight  = { .Vertex = StartRightVertex, .Direction = Right, .bOnLeavingChord = true },
					};
				Private::AddJoinFillGeometry(InBuilder, Start, Corners, Scratch);
			}

			// Each segment gets a quad between the points where the lines touch the disks.
			InBuilder.AddTriangle(StartLeftVertex, EndLeftVertex, EndRightVertex);
			InBuilder.AddTriangle(StartLeftVertex, EndRightVertex, StartRightVertex);

			ArrivingLeft = { .Vertex = EndLeftVertex, .Direction = Left };
			ArrivingRight = { .Vertex = EndRightVertex, .Direction = Right };
		}

		Private::BuildCapGeometry(InBuilder, Disks.Last(), ArrivingRight, ArrivingLeft, Scratch);
	}
}

FGeometrySize GetClosedPolylineGeometrySize(TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle)
{
	Private::FClosedPath ClosedPath;
	Private::MakeClosedPath(InPoints, InStyle, ClosedPath);
	return GetPolylineGeometrySize(ClosedPath.Points.Num(), ClosedPath.GetStyle());
}

void BuildClosedPolylineGeometry(const FGeometryBuilder& InBuilder, TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle)
{
	// The path ends where it starts. The two round ends meet there and cover the disk, as a join would.
	Private::FClosedPath ClosedPath;
	Private::MakeClosedPath(InPoints, InStyle, ClosedPath);
	BuildPolylineGeometry(InBuilder, ClosedPath.Points, ClosedPath.GetStyle());
}

} // UE::Doodle
