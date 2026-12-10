// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatRenderTile.h"

#include "Math/UnrealMathUtility.h"

namespace GaussianSplat
{
	TArray<FRenderTile> BuildRenderTiles(const FIntRect& ViewRect, int32 SubdivisionLevel, uint32 SortKeyMask)
	{
		TArray<FRenderTile> Tiles;
		if (ViewRect.IsEmpty())
		{
			return Tiles;
		}

		// Bound CPU metadata and pass count while the topology is fixed rather than adaptive.
		const int32 Dimension = 1 << FMath::Clamp(SubdivisionLevel, 0, 2);
		const uint64 NumKeys = uint64(SortKeyMask) + 1;
		for (int32 Depth = 0; Depth < Dimension; ++Depth)
		{
			const uint32 MinKey = uint32(NumKeys * Depth / Dimension);
			const uint32 MaxKey = uint32(NumKeys * (Depth + 1) / Dimension - 1);
			for (int32 Y = 0; Y < Dimension; ++Y)
			{
				for (int32 X = 0; X < Dimension; ++X)
				{
					const FIntPoint Min = ViewRect.Min + FIntPoint(ViewRect.Width() * X / Dimension, ViewRect.Height() * Y / Dimension);
					const FIntPoint Max = ViewRect.Min + FIntPoint(ViewRect.Width() * (X + 1) / Dimension, ViewRect.Height() * (Y + 1) / Dimension);
					if (Min.X < Max.X && Min.Y < Max.Y)
					{
						Tiles.Add({ FIntRect(Min, Max), MinKey, MaxKey, uint32(Depth) });
					}
				}
			}
		}

		return Tiles;
	}

	uint32 CalcTileSplatCapacity(uint64 BudgetInBytes, uint64 SubmittedSplatCount, uint64 MaxSplatsPerBuffer, bool bGatherShadedSplats)
	{
		// Packed shading (24B), two uint32 key/value pairs (16B), and optional gathered shading (24B).
		const uint32 BytesPerSplat = 40 + (bGatherShadedSplats ? 24 : 0);
		const uint64 Capacity = FMath::Min3(BudgetInBytes / BytesPerSplat, SubmittedSplatCount, MaxSplatsPerBuffer);
		return uint32(FMath::Min<uint64>(Capacity, MAX_uint32));
	}
}
