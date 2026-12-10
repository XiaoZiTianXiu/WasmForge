// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EngineDefines.h"

#if UE_ENABLE_DEBUG_DRAWING

#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RHIGPUReadback.h"
#include "Shared/DynamicWindCommon.h"

/** Per-asset diagnostics for the tracks HUD, embedded in the provider's asset state entry. */
struct FDynamicWindAssetDebugState
{
	// FAssetKey is a bare uint32 and the mesh is reachable solely at registration, so the row name has to be
	// captured there or not at all.
	FName AssetName;

	uint32 RequestedAnimationCount = 0;
	uint32 OccupiedBits = INDEX_NONE;
	uint32 LeakedBits = 0;
	uint64 LastDemandReadbackFrame = 0;
};

/** Diagnostics the provider keeps for the debug view and tracks HUD. Data only; the provider fills it in. */
struct FDynamicWindProviderDebugState
{
	TArray<uint64> ForceSourceIds;

	/** Last frame's cull volumes, forces first and push capsules after, as uploaded to the GPU cull. */
	TArray<FDynamicWindCullVolume> CullVolumes;

	/** External volume occupancy mask, kept alive for the overlay until the graph finishes. */
	TRefCountPtr<FRDGPooledBuffer> ExternalOccupancyBuffer;

	/** Per-instance outcome buffer for the instance-state overlay: (InstanceId, state) pairs, cleared each frame. */
	TRefCountPtr<FRDGPooledBuffer> InstanceStatesBuffer;
	uint32 InstanceStatesCapacity = 0;

	struct FPendingPipelineReadback
	{
		TUniquePtr<FRHIGPUBufferReadback> Readback;
		int32 NumBytes = 0;
		TArray<uint32> Generations;
		uint64 EnqueueFrame = 0;
		bool bHasAssetAudit = false;   // HighWater wrote the per-asset region this frame
	};
	TArray<FPendingPipelineReadback> PendingPipelineReadbacks;

	/** Latest global stage counters (DYNAMIC_WIND_DEBUG_NUM_COUNTERS) and the frame they were captured on. */
	TArray<uint32> PipelineCounters;
	uint64 PipelineCountersFrame = 0;

	/** Whether the debug permutations ran last frame, so turning them off clears the stale audit once. */
	bool bPipelineWasActive = false;

	/** Registers a buffer into the graph so a draw reads this frame's writes. Null when the buffer isn't alive. */
	static FRDGBufferRef RegisterBuffer(FRDGBuilder& GraphBuilder, const TRefCountPtr<FRDGPooledBuffer>& Buffer)
	{
		if (!Buffer.IsValid())
		{
			return nullptr;
		}

		FRDGBufferRef Registered = GraphBuilder.FindExternalBuffer(Buffer.GetReference());
		return Registered != nullptr ? Registered : GraphBuilder.RegisterExternalBuffer(Buffer);
	}
};

#endif // UE_ENABLE_DEBUG_DRAWING
