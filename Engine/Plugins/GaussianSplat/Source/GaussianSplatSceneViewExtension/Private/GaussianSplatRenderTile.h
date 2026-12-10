// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Math/IntRect.h"

namespace GaussianSplat
{
	struct FRenderTile
	{
		FIntRect Rect;
		uint32 MinSortKey = 0;
		uint32 MaxSortKey = MAX_uint32;
		uint32 DepthSlice = 0;
	};

	TArray<FRenderTile> BuildRenderTiles(const FIntRect& ViewRect, int32 SubdivisionLevel, uint32 SortKeyMask);
	uint32 CalcTileSplatCapacity(uint64 BudgetInBytes, uint64 SubmittedSplatCount, uint64 MaxSplatsPerBuffer, bool bGatherShadedSplats);
}
