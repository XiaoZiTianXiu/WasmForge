// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Readers/TmvOverflowHysteresis.h"

#include "TmvMediaFrameInfo.h"
#include "TmvMediaTuningCVars.h"

void FTmvOverflowHysteresis::RecordFrame(int32 InTotalOverflowed)
{
	if (InTotalOverflowed > 0)
	{
		ConsecutiveCleanFrames.store(0, std::memory_order_relaxed);
		return;
	}

	// Saturate to avoid overflow on long-running clips. Compare-exchange so a concurrent overflow's reset (here or in
	// ClaimOverflowWarning) isn't overwritten with a stale count.
	int32 Current = ConsecutiveCleanFrames.load(std::memory_order_relaxed);
	while (Current < CleanFrameSaturation
		&& !ConsecutiveCleanFrames.compare_exchange_weak(Current, Current + 1, std::memory_order_relaxed))
	{
	}
}

bool FTmvOverflowHysteresis::ShouldForceUpscaleFallback() const
{
	if (!UE::TmvMedia::IsVirtualizationEnabled())
	{
		return false;
	}

	// Grow-on-demand off: deterministic budget, overflows are persistent across
	// frames, so the fallback must stay on whenever virtualization is enabled.
	if (!UE::TmvMedia::IsGrowOnDemandEnabled())
	{
		return true;
	}

	// Shared-pool mode, transient overflow: when many plates suddenly become
	// visible, every per-mip pool can hit AllocateSlot==INDEX_NONE in the same
	// frame (slots pinned to one owner's visible set, nothing evictable until
	// the next grow lands). Keep the fallback on for a short window after the
	// last overflow so the pool can grow and residency settle.
	return UE::TmvMedia::IsSharedTilePoolEnabled()
		&& ConsecutiveCleanFrames.load(std::memory_order_relaxed) < FallbackHysteresisFrames;
}
