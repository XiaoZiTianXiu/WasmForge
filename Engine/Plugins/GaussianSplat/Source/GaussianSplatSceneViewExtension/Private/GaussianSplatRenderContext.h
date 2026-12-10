// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GaussianSplatRenderTile.h"
#include "RenderGraphFwd.h"

namespace GaussianSplat
{
	struct FRenderContext
	{
		uint32 SourceSplatCount;
		uint32 SourceClusterCount;
		uint32 SplatCapacity;
		uint32 ClusterCapacity;
		uint32 SplatIndexOffset;
		bool bGPUDriven;
		FRenderTile Tile;
	};

	struct FStatsSubmission
	{
		uint32 NumProxies = 0;
		uint32 NumClusters = 0;
		uint32 NumSplats = 0;
	};

	struct FRenderBuffers
	{
		FRDGBufferRef ClusterIndices = nullptr;
		FRDGBufferRef ClusterCount = nullptr;
		FRDGBufferRef ReservedSplatCount = nullptr;
		FRDGBufferRef ShadedSplats = nullptr;
		FRDGBufferRef SplatCount = nullptr;
		FRDGBufferRef SortKeys[2] = {};
		FRDGBufferRef SortValues[2] = {};
		FRDGBufferRef GatheredSplats = nullptr;
		FRDGBufferRef ShadeIndirectArgs = nullptr;
		FRDGBufferRef DrawIndirectArgs = nullptr;
		FRDGBufferRef Overflow = nullptr;
		FRDGTextureRef StochasticDepth = nullptr;

		uint64 GetSizeInBytes() const;
	};
}
