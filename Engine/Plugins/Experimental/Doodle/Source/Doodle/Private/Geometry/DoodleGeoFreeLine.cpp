// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoFreeLine.h"
#include "Containers/ArrayView.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoStroke.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Primitives/DoodleFreeLine.h"

namespace UE::Doodle
{

uint32 HashGeometry(const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex)
{
	uint32 Hash = HashCombineFast(HashBrushGeometry(InFreeLines.GetBrushStyles(), InFreeLineIndex), HashPoints(InFreeLines.GetPoints(InFreeLineIndex)));
	Hash = HashCombineFast(Hash, HashStrokeScales(InFreeLines.GetStrokeScales(InFreeLineIndex)));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleFreeLines& InFreeLines, const FGeometryOptions& InOptions)
{
	const TConstArrayView<int32> PointRanges = InFreeLines.GetPointRanges();
	const TConstArrayView<float> BrushSizes = InFreeLines.GetBrushSizes();

	const int32 FreeLineCount = ensure(PointRanges.Num() == BrushSizes.Num())
		? PointRanges.Num()
		: FMath::Min(PointRanges.Num(), BrushSizes.Num());

	FGeometrySize Size;

	for (int32 Index = 0; Index < FreeLineCount; ++Index)
	{
		// BuildGeometry earlies out for brush sizes less than 0
		if (BrushSizes[Index] <= 0.f)
		{
			continue;
		}

		Size.Accumulate(GetPolylineGeometrySize(InFreeLines.GetPoints(Index).Num(),
			{
				.BrushSize = BrushSizes[Index],
				.StrokeScales = InFreeLines.GetStrokeScales(Index),
			}));
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex, const FGeometryOptions& InOptions)
{
	const TConstArrayView<FVector2f> Points = InFreeLines.GetPoints(InFreeLineIndex);
	const float BrushSize = InFreeLines.GetBrushSizes()[InFreeLineIndex];
	if (Points.IsEmpty() || BrushSize <= 0.f)
	{
		return;
	}

	BuildPolylineGeometry(InBuilder, Points,
		{
			.BrushSize = BrushSize,
			.StrokeScales = InFreeLines.GetStrokeScales(InFreeLineIndex),
		});
}

FVertexColors GetVertexColors(const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex)
{
	return FVertexColors{ .Stroke = InFreeLines.GetBrushColors()[InFreeLineIndex] };
}

} // UE::Doodle
