// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NameTypes.h"

struct FDynamicWindTracksAssetRow
{
	FName  AssetName;
	uint32 AssetId = 0;
	uint32 Committed = 0;
	uint32 MinCommitted = 0;
	uint32 Peak = INDEX_NONE;
	uint32 Unmet = 0;
	uint64 BoneStateBytes = 0;

	// Tier 3 pool diagnostics.
	uint32 RequestedAnimationCount = 0;      // last count this asset asked the skinning extension for (0 = never)
	uint32 AppliedAnimationCount = 0;        // count the batch actually resized to
	uint32 OccupiedBits = INDEX_NONE;        // set bits in the occupancy bitmap (GPU audit; INDEX_NONE = no data)
	uint32 LeakedBits = 0;                   // set bits whose slot is not alive
	uint32 DemandReadbackAgeFrames = INDEX_NONE; // frames since a demand readback last landed for this asset
	float  TimeBelowTrim = 0.0f;
};

struct FDynamicWindTracksSpan
{
	uint32 Offset = 0;
	uint32 Size = 0;
	bool bIsCardinal = false;
};

struct FDynamicWindTracksSnapshot
{
	uint32 Capacity = 0;
	uint32 TotalCommitted = 0;
	uint32 TotalUnmet = 0;
	uint32 BoneStateUsed = 0;
	uint32 BoneStateWatermark = 0;
	uint32 BoneStateCardinal = 0;
	uint32 BoneStateBytesPerElement = 0;
	uint32 BoneStateLargestFreeRun = 0;
	uint32 BoneStateFreeRunCount = 0;
	TArray<FDynamicWindTracksSpan> BoneStateSpans;
	TArray<FDynamicWindTracksAssetRow> Rows;

	// Tier 3: demand readback queue and GPU pipeline stage counters.
	uint32 DemandReadbacksPending = 0;
	uint32 OldestDemandReadbackAgeFrames = 0;
	bool bPipelineDiagnosticsRequested = false;  // tier 3 was on when the render thread built this snapshot
	bool bPipelineShadersAvailable = false;
	uint32 PipelineCountersAgeFrames = INDEX_NONE;
	TArray<uint32> PipelineCounters;       // DYNAMIC_WIND_DEBUG_NUM_COUNTERS entries when valid
};

namespace DynamicWindTracksHUD
{
	/** Hooks the canvas callback. Called from the module's startup. */
	void Register();

	/** Releases the canvas callback and drops the retained snapshot. */
	void Unregister();

	/** True when the CVar asks for any tier of the readout. The provider checks this before building a
	 *  snapshot so a disabled HUD costs nothing beyond the branch. */
	bool IsEnabled();

	/** True at tier 3, which adds the GPU pipeline counters and the pool audit. The provider switches to the
	 *  debug shader permutations while this holds. */
	bool WantsPipelineDiagnostics();

	/** Hands the render thread's snapshot over for the game thread to draw. Safe to call every frame. */
	void Publish(FDynamicWindTracksSnapshot&& Snapshot);
}