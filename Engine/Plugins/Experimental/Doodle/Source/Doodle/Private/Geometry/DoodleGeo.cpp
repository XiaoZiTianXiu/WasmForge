// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeo.h"
#include "Containers/ArrayView.h"
#include "Hash/xxhash.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Primitives/DoodleBrushStyle.h"
#include "Templates/TypeHash.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Appends the arc of a round cap between the two vertices ending its flat edge. */
void BuildRoundCapArc(const FGeometryBuilder& InBuilder, FVector2f InCenter, FVector2f InDirection, FVector2f InNormal, float InRadius, int32 InArcStartVertex, int32 InArcEndVertex)
{
	const int32 SegmentCount = GetSemiCircleSegmentCount(InRadius);
	const float AngleStep = UE_PI / SegmentCount;

	int32 PreviousVertexIndex = INDEX_NONE;

	for (int32 SegmentIndex = 1; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		const float Angle = SegmentIndex * AngleStep;
		const FVector2f ArcVertex = InCenter + (FMath::Cos(Angle) * InNormal + FMath::Sin(Angle) * InDirection) * InRadius;
		const int32 VertexIndex = InBuilder.AddVertex(ArcVertex);

		if (PreviousVertexIndex != INDEX_NONE)
		{
			InBuilder.AddTriangle(InArcStartVertex, PreviousVertexIndex, VertexIndex);
		}

		PreviousVertexIndex = VertexIndex;
	}

	InBuilder.AddTriangle(InArcStartVertex, PreviousVertexIndex, InArcEndVertex);
}

} // Anonymous namespace
} // Private

bool FGeometryOptions::Equals(const FGeometryOptions& InOther) const
{
	return bPreview == InOther.bPreview;
}

FViewTransform MakeGeometryTransform(const FViewTransform& InViewTransform)
{
	const float ScalarScale = InViewTransform.GetScalarScale();
	return FViewTransform(FViewTransform::FDirectArguments
		{
			.ViewBox = InViewTransform.GetViewBox(),
			.VectorScale = FMath::IsNearlyZero(ScalarScale) ? FVector2f::ZeroVector : InViewTransform.GetVectorScale() / ScalarScale,
			.ScalarScale = 1.f,
		});
}

uint32 HashPoints(TConstArrayView<FVector2f> InPoints)
{
	return GetTypeHash(FXxHash64::HashBuffer(InPoints.GetData(), InPoints.NumBytes()).Hash);
}

uint32 HashBrushGeometry(const FDoodleBrushStyles& InBrushStyles, int32 InIndex)
{
	return GetTypeHash(InBrushStyles.GetBrushSizes()[InIndex]);
}

uint32 HashStrokeScales(TConstArrayView<float> InStrokeScales)
{
	return GetTypeHash(FXxHash64::HashBuffer(InStrokeScales.GetData(), InStrokeScales.NumBytes()).Hash);
}

void FGeometrySize::Accumulate(const FGeometrySize& InOther)
{
	VertexCount += InOther.VertexCount;
	TriangleCount += InOther.TriangleCount;
	Bound = FMath::Min(Bound, InOther.Bound); // Bound enum ordered from weakest to strongest
}

int32 GetSemiCircleSegmentCount(float InRadius)
{
	// TODO: These are rough numbers that might need tweaking
	return FMath::Clamp(FMath::CeilToInt(InRadius * 0.25f), 8, 32);
}

FGeometrySize GetAttachedRoundCapGeometrySize(float InRadius)
{
	if (InRadius <= 0.f)
	{
		return FGeometrySize();
	}

	const int32 SegmentCount = GetSemiCircleSegmentCount(InRadius);

	FGeometrySize Size;
	Size.VertexCount = SegmentCount - 1; // the arc vertices between the two ending the flat edge
	Size.TriangleCount = SegmentCount - 1; // fanned from the start of the arc, whose first segment is a side of the first triangle
	return Size;
}

void BuildRoundCapGeometry(const FGeometryBuilder& InBuilder, FVector2f InCenter, FVector2f InDirection, float InRadius, int32 InArcStartVertex, int32 InArcEndVertex)
{
	InDirection = InDirection.GetSafeNormal();
	if (InRadius > 0.f && !InDirection.IsNearlyZero())
	{
		Private::BuildRoundCapArc(InBuilder, InCenter, InDirection, FVector2f(-InDirection.Y, InDirection.X), InRadius, InArcStartVertex, InArcEndVertex);
	}
}

FLinearColor GetFillColor(const FLinearColor& InBorderColor, float InAlpha)
{
	return FLinearColor(InBorderColor.R, InBorderColor.G, InBorderColor.B, InAlpha);
}

} // UE::Doodle
