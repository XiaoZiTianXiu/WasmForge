// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoLine.h"
#include "Geometry/DoodleGeo.h"
#include "Misc/EnumerateRange.h"
#include "Primitives/DoodleLine.h"

namespace UE::Doodle
{

uint32 HashGeometry(const FDoodleLines& InLines, int32 InLineIndex)
{
	uint32 Hash = HashBrushGeometry(InLines.GetBrushStyles(), InLineIndex);
	Hash = HashCombineFast(Hash, HashPoints(InLines.GetPoints(InLineIndex)));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleLines& InLines, const FGeometryOptions& InOptions)
{
	FGeometrySize Size;

	for (TConstEnumerateRef<float> BrushSize : EnumerateRange(InLines.GetBrushSizes()))
	{
		// BuildGeometry earlies out for brush sizes of zero or less
		if (*BrushSize <= 0.f)
		{
			continue;
		}

		const TConstArrayView<FVector2f> Points = InLines.GetPoints(BrushSize.GetIndex());
		if (Points.Num() != 2)
		{
			continue;
		}

		// BuildGeometry earlies out when end and start are the same
		if (Points[0].Equals(Points[1]))
		{
			continue;
		}

		Size.VertexCount   += 4; // 4 vertices for the body quad
		Size.TriangleCount += 2; // 2 triangles for the body quad

		const FGeometrySize CapGeometrySize = GetAttachedRoundCapGeometrySize(*BrushSize * 0.5f);
		Size.VertexCount   += CapGeometrySize.VertexCount * 2;
		Size.TriangleCount += CapGeometrySize.TriangleCount * 2;
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleLines& InLines, int32 InLineIndex, const FGeometryOptions& InOptions)
{
	const TConstArrayView<FVector2f> Points = InLines.GetPoints(InLineIndex);
	const float BrushSize = InLines.GetBrushSizes()[InLineIndex];

	if (BrushSize <= 0.f || Points.Num() != 2)
	{
		return;
	}

	const FVector2f Start = Points[0];
	const FVector2f End   = Points[1];

	if (Start.Equals(End))
	{
		return;
	}

	const FVector2f LineDirection        = (End - Start).GetSafeNormal();
	const FVector2f LineNormal           = FVector2f(-LineDirection.Y, LineDirection.X);
	const float BrushHalfSize            = BrushSize * 0.5f;
	const FVector2f BodyHalfDisplacement = LineNormal * BrushHalfSize;

	const int32 TL = InBuilder.AddVertex(Start + BodyHalfDisplacement); // Top Left
	const int32 BL = InBuilder.AddVertex(Start - BodyHalfDisplacement); // Bottom Left
	const int32 TR = InBuilder.AddVertex(End   + BodyHalfDisplacement); // Top Right
	const int32 BR = InBuilder.AddVertex(End   - BodyHalfDisplacement); // Bottom Right

	InBuilder.AddTriangle(TL, TR, BR);
	InBuilder.AddTriangle(TL, BR, BL);

	BuildRoundCapGeometry(InBuilder, Start, -LineDirection, BrushHalfSize, /*ArcStartVertex*/BL, /*ArcEndVertex*/TL);
	BuildRoundCapGeometry(InBuilder, End,  LineDirection, BrushHalfSize, /*ArcStartVertex*/TR, /*ArcEndVertex*/BR);
}

FVertexColors GetVertexColors(const FDoodleLines& InLines, int32 InLineIndex)
{
	return FVertexColors{ .Stroke = InLines.GetBrushColors()[InLineIndex] };
}

} // UE::Doodle
