// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoRectangle.h"
#include "Geometry/DoodleGeo.h"
#include "Misc/Zip.h"
#include "Primitives/DoodleRectangle.h"

namespace UE::Doodle
{

uint32 HashGeometry(const FDoodleRectangles& InRectangles, int32 InRectangleIndex)
{
	const FVector2f Values[] = { InRectangles.GetPoints()[InRectangleIndex], InRectangles.GetSizes()[InRectangleIndex] };

	uint32 Hash = HashBrushGeometry(InRectangles.GetBrushStyles(), InRectangleIndex);
	Hash = HashCombineFast(Hash, HashPoints(Values));

	const bool bHasFillOpacity = InRectangles.GetFillOpacities()[InRectangleIndex] > 0.f;
	Hash = HashCombineFast(Hash, GetTypeHash(bHasFillOpacity));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleRectangles& InRectangles, const FGeometryOptions& InOptions)
{
	FGeometrySize Size;

	for (const auto& [RectangleSize, BrushSize, FillOpacity] : UE::Zip(InRectangles.GetSizes(), InRectangles.GetBrushSizes(), InRectangles.GetFillOpacities()))
	{
		// BuildGeometry earlies out for zero or less than zero sizes
		if (RectangleSize.X <= 0.f || RectangleSize.Y <= 0.f || BrushSize <= 0.f)
		{
			continue;
		}

		Size.VertexCount += 8;
		Size.TriangleCount += 8;

		if (FillOpacity > 0.f)
		{
			// Additional 4 inner 'fill' vertices
			Size.VertexCount += 4;
			// Additional inner fill quad (2 triangles)
			Size.TriangleCount += 2;
		}
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleRectangles& InRectangles, int32 InRectangleIndex, const FGeometryOptions& InOptions)
{
	const FVector2f Size  = InRectangles.GetSizes()[InRectangleIndex];
	const float BrushSize = InRectangles.GetBrushSizes()[InRectangleIndex];

	if (Size.X <= 0.f || Size.Y <= 0.f || BrushSize <= 0.f)
	{
		return;
	}

	const FVector2f Point       = InRectangles.GetPoints()[InRectangleIndex];
	const float FillOpacity     = InRectangles.GetFillOpacities()[InRectangleIndex];
	const FVector2f InnerOffset = FVector2f::Min(FVector2f(BrushSize), Size * 0.5f);

	const FVector2f VertexOTL = Point;
	const FVector2f VertexOBR = Point + Size;
	const FVector2f VertexITL = VertexOTL + InnerOffset;
	const FVector2f VertexIBR = VertexOBR - InnerOffset;

	// TL, TR, BR, BL mean Top Left, Top Right, Bottom Right, Bottom Left, respectively.
	// The prefix O and I mean whether it's Outer or Inner. E.g. OTL mean "Outer Top Left"
	// OTL-----------------------------------------------------------------------------OTR
	// |   \                                   (1)                                   /   |
	// |    ITL-------------------------------------------------------------------ITR    |
	// |     |                                                                     |     |
	// | (4) |                                                                     | (2) |
	// |     |                                                                     |     |
	// |    IBL-------------------------------------------------------------------IBR    |
	// |   /                                   (3)                                   \   |
	// OBL-----------------------------------------------------------------------------OBR

	const int32 BorderOTL = InBuilder.AddVertex(FVector2f(VertexOTL.X, VertexOTL.Y)); // Border Outer Top Left
	const int32 BorderOTR = InBuilder.AddVertex(FVector2f(VertexOBR.X, VertexOTL.Y)); // Border Outer Top Right
	const int32 BorderOBR = InBuilder.AddVertex(FVector2f(VertexOBR.X, VertexOBR.Y)); // Border Outer Bottom Right
	const int32 BorderOBL = InBuilder.AddVertex(FVector2f(VertexOTL.X, VertexOBR.Y)); // Border Outer Bottom Left

	const int32 BorderITL = InBuilder.AddVertex(FVector2f(VertexITL.X, VertexITL.Y)); // Border Inner Top Left
	const int32 BorderITR = InBuilder.AddVertex(FVector2f(VertexIBR.X, VertexITL.Y)); // Border Inner Top Right
	const int32 BorderIBR = InBuilder.AddVertex(FVector2f(VertexIBR.X, VertexIBR.Y)); // Border Inner Bottom Right
	const int32 BorderIBL = InBuilder.AddVertex(FVector2f(VertexITL.X, VertexIBR.Y)); // Border Inner Bottom Left

	// Border
	{
		// (1)
		InBuilder.AddTriangle(BorderOTL, BorderOTR, BorderITR);
		InBuilder.AddTriangle(BorderOTL, BorderITR, BorderITL);

		// (2)
		InBuilder.AddTriangle(BorderOTR, BorderIBR, BorderITR);
		InBuilder.AddTriangle(BorderOTR, BorderOBR, BorderIBR);

		// (3)
		InBuilder.AddTriangle(BorderOBR, BorderOBL, BorderIBL);
		InBuilder.AddTriangle(BorderOBR, BorderIBL, BorderIBR);

		// (4)
		InBuilder.AddTriangle(BorderOBL, BorderOTL, BorderITL);
		InBuilder.AddTriangle(BorderOBL, BorderITL, BorderIBL);
	}

	// Fill
	if (FillOpacity > 0.f)
	{
		InBuilder.SetVertexGroup(EVertexGroup::Fill);

		const int32 FillITL = InBuilder.AddVertex(FVector2f(VertexITL.X, VertexITL.Y)); // Fill Inner Top Left
		const int32 FillITR = InBuilder.AddVertex(FVector2f(VertexIBR.X, VertexITL.Y)); // Fill Inner Top Right
		const int32 FillIBR = InBuilder.AddVertex(FVector2f(VertexIBR.X, VertexIBR.Y)); // Fill Inner Bottom Right
		const int32 FillIBL = InBuilder.AddVertex(FVector2f(VertexITL.X, VertexIBR.Y)); // Fill Inner Bottom Left

		InBuilder.AddTriangle(FillITL, FillITR, FillIBR);
		InBuilder.AddTriangle(FillITL, FillIBR, FillIBL);
	}
}

FVertexColors GetVertexColors(const FDoodleRectangles& InRectangles, int32 InRectangleIndex)
{
	const FLinearColor BorderColor = InRectangles.GetBrushColors()[InRectangleIndex];
	return FVertexColors
		{
			.Stroke = BorderColor,
			.Fill = GetFillColor(BorderColor, InRectangles.GetFillOpacities()[InRectangleIndex]),
		};
}

} // UE::Doodle
