// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoCoverage.h"
#include "Algo/AnyOf.h"
#include "Containers/AllowShrinking.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/Map.h"
#include "DoodleScene.h"
#include "DoodleView.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoScene.h"
#include "Math/Box2D.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/EnumClassFlags.h"
#include "Primitives/DoodleArrow.h"
#include "Primitives/DoodleSceneTransform.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Adds the given points to the array, placed by the scene transform */
void AddPoints(TArray<FVector2f>& OutPoints, TConstArrayView<FVector2f> InPoints, const FPrimitiveSceneTransform& InSceneTransform)
{
	OutPoints.Reserve(OutPoints.Num() + InPoints.Num());
	for (const FVector2f& Point : InPoints)
	{
		OutPoints.Add(InSceneTransform.TransformPoint(Point));
	}
}

/** Returns whether the ends of a free line along the given points nearly meet */
bool DoLineEndsMeet(TConstArrayView<FVector2f> InPoints, float InBrushSize)
{
	if (InPoints.Num() < 3)
	{
		return false;
	}

	float Length = 0.f;
	for (int32 Index = 1; Index < InPoints.Num(); ++Index)
	{
		Length += FVector2f::Distance(InPoints[Index - 1], InPoints[Index]);
	}

	// The ends meet when the gap between them is narrow next to the length of the line, or no wider than two brush sizes
	const float Gap = FVector2f::Distance(InPoints[0], InPoints.Last());
	const float MaxGap = FMath::Max(InBrushSize * 2.f, Length * 0.1f);
	return Gap <= MaxGap && Gap * 4.f < Length;
}

/** Builds the area the gathered primitive at the given index covers */
void BuildPrimitiveCoverage(FPrimitiveCoverage& OutCoverage, const FGeometryPrimitives& InPrimitives, int32 InPrimitiveIndex, const FDoodleScene& InScene)
{
	const int32 SourceIndex = InPrimitives.Indices[InPrimitiveIndex];
	const FPrimitiveSceneTransform SceneTransform = Invoke(InPrimitives.GetSceneTransformsFunction(InPrimitiveIndex), InScene).GetSceneTransform(SourceIndex);

	auto AddVertex = [&OutCoverage, &SceneTransform](FVector2f InPoint)->int32
		{
			return OutCoverage.Vertices.Add(SceneTransform.TransformPoint(InPoint));
		};

	auto SetVertexGroup = [](EVertexGroup)
		{
		};

	auto AddTriangle = [&OutCoverage](int32 InIndex0, int32 InIndex1, int32 InIndex2)
		{
			OutCoverage.Indices.Add(InIndex0);
			OutCoverage.Indices.Add(InIndex1);
			OutCoverage.Indices.Add(InIndex2);
		};

	const FGeometryBuilder GeometryBuilder
		{
			.AddVertex = AddVertex,
			.SetVertexGroup = SetVertexGroup,
			.AddTriangle = AddTriangle,
		};

	Invoke(InPrimitives.GetBuildGeometryFunction(InPrimitiveIndex), GeometryBuilder, InScene, SourceIndex, FGeometryOptions());

	switch (InPrimitives.Types[InPrimitiveIndex])
	{
	case EGeometryPrimitiveType::Lines:
		AddPoints(OutCoverage.Path, InScene.Lines.GetPoints(SourceIndex), SceneTransform);
		break;

	case EGeometryPrimitiveType::FreeLines:
		{
			const TConstArrayView<FVector2f> Points = InScene.FreeLines.GetPoints(SourceIndex);
			AddPoints(OutCoverage.Path, Points, SceneTransform);

			// A circle drawn by hand could end a little short of its start
			if (DoLineEndsMeet(Points, InScene.FreeLines.GetBrushSizes()[SourceIndex]))
			{
				const FVector2f Start = OutCoverage.Path[0];
				OutCoverage.Path.Add(Start);
			}
		}
		break;

	case EGeometryPrimitiveType::Lassos:
		AddPoints(OutCoverage.Inside, InScene.Lassos.GetPoints(SourceIndex), SceneTransform);
		break;

	case EGeometryPrimitiveType::Ellipses:
		{
			constexpr int32 SegmentCount = 64;
			const FVector2f Center = InScene.Ellipses.GetCenters()[SourceIndex];
			const FVector2f Radius = InScene.Ellipses.GetRadii()[SourceIndex];

			TArray<FVector2f, TInlineAllocator<SegmentCount>> Outline;
			for (int32 Segment = 0; Segment < SegmentCount; ++Segment)
			{
				float Sin = 0.f;
				float Cos = 0.f;
				FMath::SinCos(&Sin, &Cos, UE_TWO_PI * static_cast<float>(Segment) / static_cast<float>(SegmentCount));
				Outline.Add(Center + FVector2f(Cos, Sin) * Radius);
			}
			AddPoints(OutCoverage.Inside, Outline, SceneTransform);
		}
		break;

	case EGeometryPrimitiveType::Rectangles:
		{
			const FVector2f Corner = InScene.Rectangles.GetPoints()[SourceIndex];
			const FVector2f Size = InScene.Rectangles.GetSizes()[SourceIndex];
			const FVector2f Corners[] = { Corner, Corner + FVector2f(Size.X, 0.f), Corner + Size, Corner + FVector2f(0.f, Size.Y) };
			AddPoints(OutCoverage.Inside, Corners, SceneTransform);
		}
		break;

	case EGeometryPrimitiveType::Triangles:
		AddPoints(OutCoverage.Inside, InScene.Triangles.GetPoints(SourceIndex), SceneTransform);
		break;

	case EGeometryPrimitiveType::Arrows:
		{
			const TConstArrayView<FVector2f> Points = InScene.Arrows.GetPoints(SourceIndex);
			AddPoints(OutCoverage.Path, Points, SceneTransform);
			if (Points.Num() == 2)
			{
				OutCoverage.Tips.Add(SceneTransform.TransformPoint(Points[1]));
				if (EnumHasAnyFlags(InScene.Arrows.GetProperties()[SourceIndex], EDoodleArrowProperties::Bidirectional))
				{
					OutCoverage.Tips.Add(SceneTransform.TransformPoint(Points[0]));
				}
			}

			// The arrow points at what is around its head, which is three brush sizes long
			OutCoverage.TipRadius = InScene.Arrows.GetBrushSizes()[SourceIndex] * 3.f;
		}
		break;

	default:
		break;
	}
}

/** Gets the rect of the pixels inside the clip rect that the bounds reach */
FIntRect GetPixelRect(const FBox2f& InBounds, const FIntRect& InClipRect)
{
	if (!InBounds.bIsValid)
	{
		return FIntRect();
	}

	// The bounds are clamped first, because a point far away doesn't fit in an int32
	const FIntPoint Min(
		FMath::FloorToInt32(FMath::Clamp(InBounds.Min.X, static_cast<float>(InClipRect.Min.X), static_cast<float>(InClipRect.Max.X))),
		FMath::FloorToInt32(FMath::Clamp(InBounds.Min.Y, static_cast<float>(InClipRect.Min.Y), static_cast<float>(InClipRect.Max.Y))));

	const FIntPoint Max(
		FMath::CeilToInt32(FMath::Clamp(InBounds.Max.X, static_cast<float>(Min.X), static_cast<float>(InClipRect.Max.X))),
		FMath::CeilToInt32(FMath::Clamp(InBounds.Max.Y, static_cast<float>(Min.Y), static_cast<float>(InClipRect.Max.Y))));

	return FIntRect(Min, Max);
}

/** Makes a mask that covers none of the pixels of the given rect */
FPixelMask MakePixelMask(const FIntRect& InRect)
{
	FPixelMask Mask;
	Mask.Rect = InRect;
	Mask.Pixels.Init(false, InRect.Area());
	return Mask;
}

/** Covers the pixels of the mask whose centers the triangle covers */
void RasterizeTriangle(FPixelMask& InOutMask, FVector2f InA, FVector2f InB, FVector2f InC)
{
	const float DoubleArea = FVector2f::CrossProduct(InB - InA, InC - InA);
	if (FMath::IsNearlyZero(DoubleArea))
	{
		return;
	}

	// The edge tests below need the triangle in one winding
	if (DoubleArea < 0.f)
	{
		Swap(InB, InC);
	}

	FBox2f Bounds(ForceInit);
	Bounds += InA;
	Bounds += InB;
	Bounds += InC;

	const FIntRect Rect = GetPixelRect(Bounds, InOutMask.Rect);
	for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
	{
		for (int32 X = Rect.Min.X; X < Rect.Max.X; ++X)
		{
			const FVector2f Center(static_cast<float>(X) + 0.5f, static_cast<float>(Y) + 0.5f);
			if (FVector2f::CrossProduct(InB - InA, Center - InA) >= 0.f
				&& FVector2f::CrossProduct(InC - InB, Center - InB) >= 0.f
				&& FVector2f::CrossProduct(InA - InC, Center - InC) >= 0.f)
			{
				InOutMask.Cover(FIntPoint(X, Y));
			}
		}
	}
}

/** Covers the pixels of the mask whose centers the triangles cover. Each triangle is three indices into the vertices. */
void RasterizeTriangles(FPixelMask& InOutMask, TConstArrayView<FVector2f> InVertices, TConstArrayView<int32> InIndices)
{
	for (int32 Index = 0; Index + 2 < InIndices.Num(); Index += 3)
	{
		const int32 IndexA = InIndices[Index + 0];
		const int32 IndexB = InIndices[Index + 1];
		const int32 IndexC = InIndices[Index + 2];
		if (InVertices.IsValidIndex(IndexA) && InVertices.IsValidIndex(IndexB) && InVertices.IsValidIndex(IndexC))
		{
			RasterizeTriangle(InOutMask, InVertices[IndexA], InVertices[IndexB], InVertices[IndexC]);
		}
	}
}

/** Covers the pixels of the mask whose centers the outline has inside, by the even-odd rule */
void RasterizeOutline(FPixelMask& InOutMask, TConstArrayView<FVector2f> InOutline)
{
	const FIntRect& Rect = InOutMask.Rect;

	// The crossings are clamped before they are rounded, because a crossing far away doesn't fit in an int32
	const float MinX = static_cast<float>(Rect.Min.X);
	const float MaxX = static_cast<float>(Rect.Max.X);

	TArray<float> Crossings;
	Crossings.Reserve(InOutline.Num());

	for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
	{
		const float CenterY = static_cast<float>(Y) + 0.5f;

		Crossings.Reset();
		for (int32 Index = 0; Index < InOutline.Num(); ++Index)
		{
			const FVector2f Start = InOutline[Index];
			const FVector2f End = InOutline[(Index + 1) % InOutline.Num()];

			// An edge counts from its lower end up to just before its upper end, so that a row through a vertex crosses the outline once
			if ((Start.Y <= CenterY) != (End.Y <= CenterY))
			{
				Crossings.Add(Start.X + (CenterY - Start.Y) / (End.Y - Start.Y) * (End.X - Start.X));
			}
		}

		Crossings.Sort();
		for (int32 Pair = 0; Pair + 1 < Crossings.Num(); Pair += 2)
		{
			// This covers the pixels whose centers lie from the first crossing up to just before the second one
			const int32 StartX = FMath::CeilToInt32(FMath::Clamp(Crossings[Pair] - 0.5f, MinX, MaxX));
			const int32 EndX = FMath::CeilToInt32(FMath::Clamp(Crossings[Pair + 1] - 0.5f, MinX, MaxX));
			for (int32 X = StartX; X < EndX; ++X)
			{
				InOutMask.Cover(FIntPoint(X, Y));
			}
		}
	}
}

/** Moves the segment between the points into the box, and sets OutPath to the result. The parts outside the box run along its sides. */
void ClampSegment(FVector2f InStart, FVector2f InEnd, const FBox2d& InBox, TArray<FVector2f, TInlineAllocator<6>>& OutPath)
{
	const FVector2d Start(InStart);
	const FVector2d Delta = FVector2d(InEnd) - Start;

	// The segment is cut where it crosses the line of a side. Each piece stays straight when it moves into the box.
	TArray<double, TInlineAllocator<6>> Fractions = { 0.0, 1.0 };
	auto AddCrossing = [&Fractions](double InDistance, double InDirection)
		{
			if (InDirection == 0.0)
			{
				return;
			}

			const double Fraction = InDistance / InDirection;
			if (Fraction > 0.0 && Fraction < 1.0)
			{
				Fractions.Add(Fraction);
			}
		};

	AddCrossing(InBox.Min.X - Start.X, Delta.X);
	AddCrossing(InBox.Max.X - Start.X, Delta.X);
	AddCrossing(InBox.Min.Y - Start.Y, Delta.Y);
	AddCrossing(InBox.Max.Y - Start.Y, Delta.Y);
	Fractions.Sort();

	OutPath.Reset();
	for (const double Fraction : Fractions)
	{
		const FVector2d Point = Start + Delta * Fraction;
		OutPath.Add(FVector2f(FVector2d(FMath::Clamp(Point.X, InBox.Min.X, InBox.Max.X), FMath::Clamp(Point.Y, InBox.Min.Y, InBox.Max.Y))));
	}
}

/** Covers the pixels of the mask that the segment between the points passes through. Each pixel it covers shares an edge with the one before it. */
void WalkSegment(FPixelMask& InOutMask, FVector2f InStart, FVector2f InEnd)
{
	auto CoverPixel = [&InOutMask](FIntPoint InPixel)
		{
			if (InOutMask.Rect.Contains(InPixel))
			{
				InOutMask.Cover(InPixel);
			}
		};

	const FVector2f Delta = InEnd - InStart;
	const FIntPoint EndPixel(FMath::FloorToInt32(InEnd.X), FMath::FloorToInt32(InEnd.Y));
	const FIntPoint Step(Delta.X < 0.f ? -1 : 1, Delta.Y < 0.f ? -1 : 1);
	FIntPoint Pixel(FMath::FloorToInt32(InStart.X), FMath::FloorToInt32(InStart.Y));

	// Each step goes to the next pixel through the edge that the segment reaches first. The distances are fractions of the segment.
	const float EdgeSpacingX = Delta.X != 0.f ? 1.f / FMath::Abs(Delta.X) : UE_BIG_NUMBER;
	const float EdgeSpacingY = Delta.Y != 0.f ? 1.f / FMath::Abs(Delta.Y) : UE_BIG_NUMBER;
	float NextEdgeX = (Step.X > 0 ? static_cast<float>(Pixel.X + 1) - InStart.X : InStart.X - static_cast<float>(Pixel.X)) * EdgeSpacingX;
	float NextEdgeY = (Step.Y > 0 ? static_cast<float>(Pixel.Y + 1) - InStart.Y : InStart.Y - static_cast<float>(Pixel.Y)) * EdgeSpacingY;

	CoverPixel(Pixel);
	for (int32 StepCount = FMath::Abs(EndPixel.X - Pixel.X) + FMath::Abs(EndPixel.Y - Pixel.Y); StepCount > 0; --StepCount)
	{
		if (Pixel.Y == EndPixel.Y || (Pixel.X != EndPixel.X && NextEdgeX < NextEdgeY))
		{
			Pixel.X += Step.X;
			NextEdgeX += EdgeSpacingX;
		}
		else
		{
			Pixel.Y += Step.Y;
			NextEdgeY += EdgeSpacingY;
		}
		CoverPixel(Pixel);
	}
}

/**
 * Covers the pixels of the mask that the line along the points passes through. Each pixel it covers shares an edge with the one before it.
 * The parts of the line outside the mask are drawn along the edge pixels of the mask.
 */
void RasterizeLine(FPixelMask& InOutMask, TConstArrayView<FVector2f> InPoints)
{
	const FIntRect& Rect = InOutMask.Rect;
	if (Rect.Area() <= 0)
	{
		return;
	}

	// A loop around the mask still closes along its edge. A point far away costs no more than a near one.
	const FBox2d EdgeCenters(FVector2d(Rect.Min.X + 0.5, Rect.Min.Y + 0.5), FVector2d(Rect.Max.X - 0.5, Rect.Max.Y - 0.5));

	TArray<FVector2f, TInlineAllocator<6>> Path;
	for (int32 Index = 0; Index + 1 < InPoints.Num(); ++Index)
	{
		ClampSegment(InPoints[Index], InPoints[Index + 1], EdgeCenters, Path);
		for (int32 PathIndex = 0; PathIndex + 1 < Path.Num(); ++PathIndex)
		{
			WalkSegment(InOutMask, Path[PathIndex], Path[PathIndex + 1]);
		}
	}
}

/**
 * Marks in InOutReached the uncovered pixels of the mask that the seeds reach without crossing a covered pixel. Both have one entry for each pixel of the rect.
 * Calls the function with each pixel it marks, and with each covered pixel next to one, with true for a covered pixel.
 */
void FloodPixels(const FPixelMask& InMask, TConstArrayView<int32> InSeeds, TBitArray<>& InOutReached, TFunctionRef<void(FIntPoint, bool)> InFunc)
{
	const FIntRect& Rect = InMask.Rect;
	const int32 Width = Rect.Width();

	TArray<int32> Pending;
	Pending.Reserve(InSeeds.Num());

	auto Reach = [&InMask, &InOutReached, &Pending](int32 InIndex)
		{
			if (!InMask.Pixels[InIndex] && !InOutReached[InIndex])
			{
				InOutReached[InIndex] = true;
				Pending.Add(InIndex);
			}
		};

	for (const int32 Seed : InSeeds)
	{
		Reach(Seed);
	}

	// The fill spreads to the left, right, top and bottom neighbors of each pixel
	const FIntPoint NeighborOffsets[] = { FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1) };
	while (!Pending.IsEmpty())
	{
		const int32 Index = Pending.Pop(EAllowShrinking::No);
		const FIntPoint Pixel = Rect.Min + FIntPoint(Index % Width, Index / Width);
		InFunc(Pixel, false);

		for (const FIntPoint& Offset : NeighborOffsets)
		{
			const FIntPoint Neighbor = Pixel + Offset;
			if (!Rect.Contains(Neighbor))
			{
				continue;
			}

			const int32 NeighborIndex = InMask.GetPixelIndex(Neighbor);
			if (InMask.Pixels[NeighborIndex])
			{
				InFunc(Neighbor, true);
			}
			else
			{
				Reach(NeighborIndex);
			}
		}
	}
}

/** Finds the uncovered pixels of the mask that reach the edge of its rect without crossing a covered pixel. The result has one bit for each pixel of the rect. */
TBitArray<> FindOutsidePixels(const FPixelMask& InMask)
{
	TBitArray<> Outside(false, InMask.Pixels.Num());
	if (InMask.Pixels.IsEmpty())
	{
		return Outside;
	}

	const int32 Width = InMask.Rect.Width();
	const int32 Height = InMask.Rect.Height();

	TArray<int32> EdgePixels;
	EdgePixels.Reserve(2 * (Width + Height));
	for (int32 X = 0; X < Width; ++X)
	{
		EdgePixels.Add(X);
		EdgePixels.Add((Height - 1) * Width + X);
	}
	for (int32 Y = 0; Y < Height; ++Y)
	{
		EdgePixels.Add(Y * Width);
		EdgePixels.Add(Y * Width + Width - 1);
	}

	FloodPixels(InMask, EdgePixels, Outside,
		[](FIntPoint, bool)
		{
		});
	return Outside;
}

/** Covers the pixels of the mask that can't reach the edge of its rect without crossing a covered pixel. Returns whether it covered any. */
bool CoverEnclosedPixels(FPixelMask& InOutMask)
{
	const TBitArray<> Outside = FindOutsidePixels(InOutMask);

	TBitArray<>& Pixels = InOutMask.Pixels;
	bool bCoveredAny = false;
	for (int32 Index = 0; Index < Pixels.Num(); ++Index)
	{
		if (!Pixels[Index] && !Outside[Index])
		{
			Pixels[Index] = true;
			bCoveredAny = true;
		}
	}
	return bCoveredAny;
}

/** Makes a mask of the given rect that covers the pixels the given mask covers in that rect */
FPixelMask CopyPixelMask(const FPixelMask& InMask, const FIntRect& InRect)
{
	FPixelMask Mask = MakePixelMask(InRect);
	for (int32 Y = InRect.Min.Y; Y < InRect.Max.Y; ++Y)
	{
		for (int32 X = InRect.Min.X; X < InRect.Max.X; ++X)
		{
			if (InMask.IsCovered(FIntPoint(X, Y)))
			{
				Mask.Cover(FIntPoint(X, Y));
			}
		}
	}
	return Mask;
}

/** Maps the points onto the target with the transform */
TArray<FVector2f> TransformPoints(TConstArrayView<FVector2f> InPoints, const FViewTransform& InTransform)
{
	TArray<FVector2f> Points;
	Points.Reserve(InPoints.Num());
	for (const FVector2f& Point : InPoints)
	{
		Points.Add(InTransform.TransformPoint(Point));
	}
	return Points;
}

/** Gets the rect to look for enclosed areas in, for the bounds on a target of the given size. It has a free pixel around the bounds, and reaches at most the target's size past the target. */
FIntRect GetFillRect(const FBox2f& InBounds, FIntPoint InTargetSize)
{
	// A loop that the edge of the target cuts through still encloses its inside
	const FIntRect FillLimit(FIntPoint::ZeroValue - InTargetSize, InTargetSize * 2);
	return GetPixelRect(InBounds.ExpandBy(1.f), FillLimit);
}

/** A coverage mapped onto a target */
struct FTargetCoverage
{
	TArray<FVector2f> Vertices;
	TConstArrayView<int32> Indices;
	TArray<FVector2f> Inside;
	TArray<FVector2f> Path;
	FBox2f Bounds = FBox2f(ForceInit);
};

/** Maps the coverage onto the target with the transform. The result views the indices of the coverage. */
FTargetCoverage MapCoverage(const FPrimitiveCoverage& InCoverage, const FViewTransform& InTransform)
{
	FTargetCoverage Mapped;
	Mapped.Vertices = TransformPoints(InCoverage.Vertices, InTransform);
	Mapped.Indices = InCoverage.Indices;
	Mapped.Inside = TransformPoints(InCoverage.Inside, InTransform);
	Mapped.Path = TransformPoints(InCoverage.Path, InTransform);

	for (const TArray<FVector2f>* const Points : { &Mapped.Vertices, &Mapped.Inside, &Mapped.Path })
	{
		for (const FVector2f& Point : *Points)
		{
			Mapped.Bounds += Point;
		}
	}
	return Mapped;
}

/** Covers the pixels of the mask that the coverage draws. These are its triangles, and a one pixel line along its path and along the outline of its inside. */
void RasterizeWalls(FPixelMask& InOutMask, const FTargetCoverage& InCoverage)
{
	RasterizeTriangles(InOutMask, InCoverage.Vertices, InCoverage.Indices);

	// The lines close the walls of a primitive thinner than a pixel, whose triangles can miss every pixel center
	if (InCoverage.Path.Num() >= 2)
	{
		RasterizeLine(InOutMask, InCoverage.Path);
	}
	if (InCoverage.Inside.Num() >= 3)
	{
		RasterizeLine(InOutMask, InCoverage.Inside);
		const FVector2f ClosingSegment[] = { InCoverage.Inside.Last(), InCoverage.Inside[0] };
		RasterizeLine(InOutMask, ClosingSegment);
	}
}

/** Finds the pixels of a target of the given size that the coverage covers, without the areas it encloses only with others. Sets bOutCoversInside to whether they include an inside. */
FPixelMask RasterizeCoverage(const FTargetCoverage& InCoverage, FIntPoint InTargetSize, bool& bOutCoversInside)
{
	bOutCoversInside = InCoverage.Inside.Num() >= 3;

	const FIntRect TargetPixelRect = GetPixelRect(InCoverage.Bounds, FIntRect(FIntPoint::ZeroValue, InTargetSize));
	if (TargetPixelRect.Area() <= 0)
	{
		return MakePixelMask(TargetPixelRect);
	}

	// Only a path of three or more points can enclose an area, as a free line's can
	const bool bFillsEnclosed = InCoverage.Path.Num() >= 3;
	FPixelMask Mask = MakePixelMask(bFillsEnclosed
		? GetFillRect(InCoverage.Bounds, InTargetSize)
		: TargetPixelRect);

	RasterizeTriangles(Mask, InCoverage.Vertices, InCoverage.Indices);
	if (InCoverage.Inside.Num() >= 3)
	{
		RasterizeOutline(Mask, InCoverage.Inside);
	}

	if (!bFillsEnclosed)
	{
		return Mask;
	}

	// The path is also drawn one pixel wide. This closes the gap between ends that nearly meet, and the loops of a line thinner than a pixel.
	RasterizeLine(Mask, InCoverage.Path);
	if (CoverEnclosedPixels(Mask))
	{
		bOutCoversInside = true;
	}
	return CopyPixelMask(Mask, TargetPixelRect);
}

/**
 * Adds to each mask the areas that its coverage encloses together with other coverages, and that no coverage encloses alone.
 * The masks belong to the coverages in the same order. Sets InOutCoversInside for each mask that gets an area.
 */
void CoverSharedInsides(TArrayView<FPixelMask> InOutMasks, TArrayView<bool> InOutCoversInside, TConstArrayView<FTargetCoverage> InCoverages, FIntPoint InTargetSize)
{
	// Each coverage draws its walls in a mask of its own, which tells the areas it borders, also past the edges of the target
	TArray<FPixelMask> CoverageWalls;
	CoverageWalls.Reserve(InCoverages.Num());
	FBox2f Bounds(ForceInit);
	for (const FTargetCoverage& Coverage : InCoverages)
	{
		RasterizeWalls(CoverageWalls.Add_GetRef(MakePixelMask(GetFillRect(Coverage.Bounds, InTargetSize))), Coverage);
		Bounds += Coverage.Bounds;
	}

	// The walls of all the coverages enclose the areas. The rect of each coverage's walls is inside the rect of all of them.
	FPixelMask Walls = MakePixelMask(GetFillRect(Bounds, InTargetSize));
	for (const FPixelMask& OwnWalls : CoverageWalls)
	{
		for (int32 Y = OwnWalls.Rect.Min.Y; Y < OwnWalls.Rect.Max.Y; ++Y)
		{
			for (int32 X = OwnWalls.Rect.Min.X; X < OwnWalls.Rect.Max.X; ++X)
			{
				if (OwnWalls.IsCovered(FIntPoint(X, Y)))
				{
					Walls.Cover(FIntPoint(X, Y));
				}
			}
		}
	}

	const FIntRect TargetRect(FIntPoint::ZeroValue, InTargetSize);
	FIntRect WallsOnTarget = Walls.Rect;
	WallsOnTarget.Clip(TargetRect);

	// The outside counts as reached, so each area found next is an enclosed one
	TBitArray<> Reached = FindOutsidePixels(Walls);
	TArray<FIntPoint> AreaPixels;
	TArray<FIntPoint> AreaWalls;
	TArray<int32, TInlineAllocator<8>> BorderingMasks;

	for (int32 StartIndex = 0; StartIndex < Walls.Pixels.Num(); ++StartIndex)
	{
		if (Walls.Pixels[StartIndex] || Reached[StartIndex])
		{
			continue;
		}

		// This finds the enclosed area that the pixel is in. It keeps all the walls around the area, but only the pixels of the area that are on the target.
		AreaPixels.Reset();
		AreaWalls.Reset();
		FloodPixels(Walls, MakeArrayView(&StartIndex, 1), Reached,
			[&AreaPixels, &AreaWalls, &TargetRect](FIntPoint InPixel, bool bInWall)
			{
				if (bInWall)
				{
					AreaWalls.Add(InPixel);
				}
				else if (TargetRect.Contains(InPixel))
				{
					AreaPixels.Add(InPixel);
				}
			});

		if (AreaPixels.IsEmpty())
		{
			continue;
		}

		// A coverage that encloses the area alone has it in its mask already
		const FIntPoint AreaPixel = AreaPixels[0];
		const bool bEnclosedAlone = Algo::AnyOf(InOutMasks,
			[AreaPixel](const FPixelMask& InMask)
			{
				return InMask.IsCovered(AreaPixel);
			});
		if (bEnclosedAlone)
		{
			continue;
		}

		BorderingMasks.Reset();
		for (int32 MaskIndex = 0; MaskIndex < InOutMasks.Num(); ++MaskIndex)
		{
			const FPixelMask& OwnWalls = CoverageWalls[MaskIndex];
			const bool bBorders = Algo::AnyOf(AreaWalls,
				[&OwnWalls](const FIntPoint& InWall)
				{
					return OwnWalls.IsCovered(InWall);
				});
			if (bBorders)
			{
				BorderingMasks.Add(MaskIndex);
			}
		}

		// An area with only one coverage around it is a gap in that coverage's own pixels
		if (BorderingMasks.Num() < 2)
		{
			continue;
		}

		for (const int32 MaskIndex : BorderingMasks)
		{
			// A mask grows only once, as the walls on the target hold every area
			FPixelMask& Mask = InOutMasks[MaskIndex];
			FIntRect GrownRect = Mask.Rect;
			GrownRect.Union(WallsOnTarget);
			if (GrownRect != Mask.Rect)
			{
				Mask = CopyPixelMask(Mask, GrownRect);
			}

			for (const FIntPoint& Pixel : AreaPixels)
			{
				Mask.Cover(Pixel);
			}
			InOutCoversInside[MaskIndex] = true;
		}
	}
}

} // Anonymous namespace
} // Private

bool FPixelMask::IsCovered(FIntPoint InPixel) const
{
	return Rect.Contains(InPixel) && Pixels[GetPixelIndex(InPixel)];
}

void FPixelMask::Cover(FIntPoint InPixel)
{
	Pixels[GetPixelIndex(InPixel)] = true;
}

int32 FPixelMask::GetPixelIndex(FIntPoint InPixel) const
{
	return (InPixel.Y - Rect.Min.Y) * Rect.Width() + (InPixel.X - Rect.Min.X);
}

int32 FPixelMask::GetCoveredCount() const
{
	return Pixels.CountSetBits();
}

bool BuildPrimitiveCoverages(TArray<FPrimitiveCoverage>& OutCoverages, const FDoodleScene& InScene, TConstArrayView<FGuid> InPrimitiveIds)
{
	OutCoverages.Reset();
	OutCoverages.SetNum(InPrimitiveIds.Num());

	// A repeated id gets a copy of the coverage built for its first index
	TMap<FGuid, int32> CoverageIndices;
	CoverageIndices.Reserve(InPrimitiveIds.Num());
	for (int32 Index = 0; Index < InPrimitiveIds.Num(); ++Index)
	{
		CoverageIndices.FindOrAdd(InPrimitiveIds[Index], Index);
	}

	FGeometryPrimitives Primitives;
	GatherGeometryScenePrimitives(Primitives, InScene);

	int32 FoundCount = 0;
	for (int32 PrimitiveIndex = 0; PrimitiveIndex < Primitives.Num(); ++PrimitiveIndex)
	{
		if (const int32* const CoverageIndex = CoverageIndices.Find(Primitives.Ids[PrimitiveIndex]))
		{
			Private::BuildPrimitiveCoverage(OutCoverages[*CoverageIndex], Primitives, PrimitiveIndex, InScene);
			++FoundCount;
		}
	}

	for (int32 Index = 0; Index < InPrimitiveIds.Num(); ++Index)
	{
		const int32 FirstIndex = CoverageIndices[InPrimitiveIds[Index]];
		if (FirstIndex != Index)
		{
			OutCoverages[Index] = OutCoverages[FirstIndex];
		}
	}

	return FoundCount == CoverageIndices.Num();
}

TArray<FPixelMask> RasterizeCoverages(TConstArrayView<FPrimitiveCoverage> InCoverages, const FViewTransform& InTransform, FIntPoint InTargetSize, TArray<bool>& OutCoversInside)
{
	TArray<Private::FTargetCoverage> Mapped;
	Mapped.Reserve(InCoverages.Num());
	for (const FPrimitiveCoverage& Coverage : InCoverages)
	{
		Mapped.Add(Private::MapCoverage(Coverage, InTransform));
	}

	TArray<FPixelMask> Masks;
	Masks.Reserve(Mapped.Num());
	OutCoversInside.Init(false, Mapped.Num());
	for (int32 Index = 0; Index < Mapped.Num(); ++Index)
	{
		Masks.Add(Private::RasterizeCoverage(Mapped[Index], InTargetSize, OutCoversInside[Index]));
	}

	if (Mapped.Num() >= 2)
	{
		Private::CoverSharedInsides(Masks, OutCoversInside, Mapped, InTargetSize);
	}
	return Masks;
}

FPixelMask RasterizeCoverageTips(const FPrimitiveCoverage& InCoverage, const FViewTransform& InTransform, FIntPoint InTargetSize)
{
	const TArray<FVector2f> Tips = Private::TransformPoints(InCoverage.Tips, InTransform);

	// The radius is at least one pixel, so that each tip covers the pixel it is in
	const float Radius = FMath::Max(InTransform.TransformScalar(InCoverage.TipRadius), 1.f);

	FBox2f Bounds(ForceInit);
	for (const FVector2f& Tip : Tips)
	{
		Bounds += Tip - FVector2f(Radius);
		Bounds += Tip + FVector2f(Radius);
	}

	FPixelMask Mask = Private::MakePixelMask(Private::GetPixelRect(Bounds, FIntRect(FIntPoint::ZeroValue, InTargetSize)));
	const FIntRect& Rect = Mask.Rect;

	for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
	{
		for (int32 X = Rect.Min.X; X < Rect.Max.X; ++X)
		{
			const FVector2f Center(static_cast<float>(X) + 0.5f, static_cast<float>(Y) + 0.5f);
			for (const FVector2f& Tip : Tips)
			{
				if (FVector2f::DistSquared(Center, Tip) <= FMath::Square(Radius))
				{
					Mask.Cover(FIntPoint(X, Y));
					break;
				}
			}
		}
	}
	return Mask;
}

} // UE::Doodle
