// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoEllipse.h"
#include "Containers/Array.h"
#include "Geometry/DoodleGeo.h"
#include "Misc/Zip.h"
#include "Primitives/DoodleEllipse.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

constexpr int32 MaxEllipseSegmentCount = 128;

/** Gets the number of segments to use to draw an ellipse of a given radius */
int32 GetEllipseSegmentCount(FVector2f InRadius)
{
	const double MaxRadius    = FMath::Max(InRadius.X, InRadius.Y);
	const double MinRadius    = FMath::Max(FMath::Min(InRadius.X, InRadius.Y), UE_KINDA_SMALL_NUMBER);
	const double SegmentRatio = MaxRadius / MinRadius;

	// TODO: These are rough numbers that might need tweaking
	const double Value = MaxRadius * SegmentRatio * 0.375;
	return FMath::CeilToInt32(FMath::Clamp(Value, /*MinSegments*/24.0, static_cast<double>(MaxEllipseSegmentCount)));
}

} // Anonymous namespace
} // Private

uint32 HashGeometry(const FDoodleEllipses& InEllipses, int32 InEllipseIndex)
{
	const FVector2f Values[] = { InEllipses.GetCenters()[InEllipseIndex], InEllipses.GetRadii()[InEllipseIndex] };

	uint32 Hash = HashBrushGeometry(InEllipses.GetBrushStyles(), InEllipseIndex);
	Hash = HashCombineFast(Hash, HashPoints(Values));

	const bool bHasFillOpacity = InEllipses.GetFillOpacities()[InEllipseIndex] > 0.f;
	Hash = HashCombineFast(Hash, GetTypeHash(bHasFillOpacity));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleEllipses& InEllipses, const FGeometryOptions& InOptions)
{
	FGeometrySize Size;

	for (const auto& [Radius, BrushSize, FillOpacity] : UE::Zip(InEllipses.GetRadii(), InEllipses.GetBrushSizes(), InEllipses.GetFillOpacities()))
	{
		// BuildGeometry earlies out for zero or less than zero radii or brush size
		if (Radius.X <= 0.f || Radius.Y <= 0.f || BrushSize <= 0.f)
		{
			continue;
		}

		const int32 SegmentCount = Private::GetEllipseSegmentCount(Radius);

		// 2 vertices per segment slice:
		// - Outer Vertex (Border)
		// - Inner Vertex (Border)
		Size.VertexCount += SegmentCount * 2;
		Size.TriangleCount += SegmentCount * 2;

		if (FillOpacity > 0.f)
		{
			// an extra fill vertex per segment + the center vertex (one per drawable ellipse)
			Size.VertexCount += SegmentCount + 1;
			Size.TriangleCount += SegmentCount; // Additional triangle fill per segment
		}
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleEllipses& InEllipses, int32 InEllipseIndex, const FGeometryOptions& InOptions)
{
	const FVector2f Radius = InEllipses.GetRadii()[InEllipseIndex];
	const float BrushSize  = InEllipses.GetBrushSizes()[InEllipseIndex];
	if (Radius.X <= 0.f || Radius.Y <= 0.f || BrushSize <= 0.f)
	{
		return;
	}

	const FVector2f Center    = InEllipses.GetCenters()[InEllipseIndex];
	const float FillOpacity   = InEllipses.GetFillOpacities()[InEllipseIndex];
	const int32 SegmentCount  = Private::GetEllipseSegmentCount(Radius);
	const float BrushHalfSize = BrushSize * 0.5f;
	const float MinRadius     = FMath::Min(Radius.X, Radius.Y);
	const float AngleStep     = UE_TWO_PI / SegmentCount;
	const bool bHasFill       = FillOpacity > 0.f;

	// Keeps track of the very first border vertex index that got added to treat that as the relative index 0.
	int32 VertexOffset = INDEX_NONE;

	// The fill reuses the inner border positions, and is emitted as its own run below to keep the vertex groups
	// contiguous, so those positions are held onto here rather than derived a second time.
	TArray<FVector2f, TInlineAllocator<Private::MaxEllipseSegmentCount>> InnerPositions;
	if (bHasFill)
	{
		InnerPositions.Reserve(SegmentCount);
	}

	for (int32 SegmentIndex = 0; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		// Sampling Angle at regular intervals.
		// This angle is not the same as Theta described below (which would be the angle of the point that we are trying to find).
		const float SampleAngle = AngleStep * SegmentIndex;
		const FVector2f SampleDirection = FVector2f(FMath::Cos(SampleAngle), FMath::Sin(SampleAngle));

		// Find the support point of the ellipse, the point projected farthest along SampleDirection:
		//
		// A Point can be expressed as:
		// Point.X = Radius.X * CosTheta
		// Point.Y = Radius.Y * SinTheta
		//
		// To find this point, maximize the dot product of Point and SampleDirection (i.e. the vectors align in the same direction).
		//
		// Dot(Point, SampleDirection) yield:
		// Radius.X * SampleDirection.X * CosTheta + Radius.Y * SampleDirection.Y * SinTheta
		//
		// Derivative of this with respect to Theta is:
		// -Radius.X * SampleDirection.X * SinTheta + Radius.Y * SampleDirection.Y * CosTheta
		//
		// And maximum (or minimum) point is when this derivative reaches 0. i.e:
		// -Radius.X * SampleDirection.X * SinTheta + Radius.Y * SampleDirection.Y * CosTheta = 0
		//
		// Let
		// Support = Radius * SampleDirection.
		//
		// So that
		// -Support.X * SinTheta + Support.Y * CosTheta = 0
		//
		// Support.Y * CosTheta = Support.X * SinTheta
		// Support.Y / Support.X = SinTheta / CosTheta
		//
		// Support.Y / Support.X is the gradient of the vector, which means that Support lies on the same gradient line as (CosTheta, SinTheta).
		// Given that Sin^2 + Cos^2 = 1, normalizing Support gives (CosTheta, SinTheta) which yield the following:
		//
		// CosTheta = Support.X / Support.Length()
		// SinTheta = Support.Y / Support.Length()
		//
		// Replacing SinTheta and CosTheta with the above into the first pair of equations:
		//
		// Point.X = Radius.X * CosTheta
		// Point.Y = Radius.Y * SinTheta
		//                         |
		//                         v
		// Point.X = Radius.X * Support.X / Support.Length()
		// Point.Y = Radius.Y * Support.Y / Support.Length()
		//
		// Point = Radius * Support / Support.Length()
		//
		// By also adding the Center offset we arrive at:
		// Point = Center + Radius * Support / Support.Length()
		const FVector2f Support    = Radius * SampleDirection;
		const float InvSupportDist = 1.f / Support.Length();
		const FVector2f Point      = Center + Radius * Support * InvSupportDist;

		// Clamp inner offset to avoid overlapped triangles for highly eccentric ellipses
		// Scalar form of the point offset equation above
		const float InnerOffset = FMath::Min(BrushHalfSize, MinRadius * MinRadius * InvSupportDist);

		const FVector2f InnerPosition = Point - SampleDirection * InnerOffset;

		const int32 VertexIndex = InBuilder.AddVertex(Point + SampleDirection * BrushHalfSize); // "Outer" border vertex
		InBuilder.AddVertex(InnerPosition); // "Inner" border vertex

		if (bHasFill)
		{
			InnerPositions.Add(InnerPosition);
		}

		if (VertexOffset == INDEX_NONE)
		{
			VertexOffset = VertexIndex;
		}
	}

	int32 FillVertexOffset = INDEX_NONE;
	int32 CenterFillVertex = INDEX_NONE;
	if (bHasFill)
	{
		InBuilder.SetVertexGroup(EVertexGroup::Fill);

		for (const FVector2f& InnerPosition : InnerPositions)
		{
			const int32 VertexIndex = InBuilder.AddVertex(InnerPosition); // "Inner" fill vertex
			if (FillVertexOffset == INDEX_NONE)
			{
				FillVertexOffset = VertexIndex;
			}
		}

		CenterFillVertex = InBuilder.AddVertex(Center);
	}

	for (int32 SegmentIndex = 0; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		const int32 NextSegmentIndex = FMath::WrapExclusive(SegmentIndex + 1, 0, SegmentCount);

		const int32 CurrOuterBorderVertex = VertexOffset + SegmentIndex * 2;
		const int32 CurrInnerBorderVertex = CurrOuterBorderVertex + 1;
		const int32 NextOuterBorderVertex = VertexOffset + NextSegmentIndex * 2;
		const int32 NextInnerBorderVertex = NextOuterBorderVertex + 1;

		// Border
		InBuilder.AddTriangle(CurrOuterBorderVertex, NextOuterBorderVertex, NextInnerBorderVertex);
		InBuilder.AddTriangle(CurrOuterBorderVertex, NextInnerBorderVertex, CurrInnerBorderVertex);

		// Fill
		if (bHasFill)
		{
			InBuilder.AddTriangle(FillVertexOffset + SegmentIndex, FillVertexOffset + NextSegmentIndex, CenterFillVertex);
		}
	}
}

FVertexColors GetVertexColors(const FDoodleEllipses& InEllipses, int32 InEllipseIndex)
{
	const FLinearColor BorderColor = InEllipses.GetBrushColors()[InEllipseIndex];
	return FVertexColors
		{
			.Stroke = BorderColor,
			.Fill = GetFillColor(BorderColor, InEllipses.GetFillOpacities()[InEllipseIndex]),
		};
}

} // UE::Doodle
