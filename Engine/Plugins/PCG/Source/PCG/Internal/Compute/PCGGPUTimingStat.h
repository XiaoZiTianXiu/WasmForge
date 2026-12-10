// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGCommon.h"

#if HAS_GPU_STATS && PCG_PROFILING_ENABLED

#include "Async/Future.h"
#include "GPUProfiler.h"

/** GPU stat that fulfils a TPromise<FPCGGPUTimingData> from the GPU profiler's end-of-pipe callback. Lifetime: allocate with `new` just before opening the RDG event scope,
* then pass the stat pointer to RDG_EVENT_SCOPE_IMPL, and the GPU profiler will later destroy the object after fulfilling the promise. */
struct FPCGGPUTimingStat : public UE::RHI::GPUProfiler::FGPUStat
{
	TPromise<FPCGGPUTimingData> Promise;

	// Queue type to collecting timing data from.
	UE::RHI::GPUProfiler::FQueue::EType QueueType = UE::RHI::GPUProfiler::FQueue::EType::Graphics;

	FPCGGPUTimingStat(const TCHAR* InStatName, const TCHAR* InDescription, TPromise<FPCGGPUTimingData>&& InPromise)
		: FGPUStat(InStatName, InDescription, /*DrawStatsCategory=*/nullptr)
		, Promise(MoveTemp(InPromise))
	{
		bEmitToEngineStats = false;
	}

	virtual EOnTimingResultsAction OnTimingResults(UE::RHI::GPUProfiler::FQueue Queue, double BusyMs, double /*IdleMs*/, double /*WaitMs*/) override
	{
		// GPU stat results are reported for all GPU queues that became active during RHICmdList recording while the stat was on the CPU stack. Since we only have a single promise, check the queue & GPU index so we only fulfil the promise once.
		// TODO: could support multiple queues
		// TODO: investigate multi-GPU support (for now forward timing data from first GPU only).
		// TODO: support multiple queues if we use them in the future
		if (Queue.GPU == 0 && Queue.Type == QueueType && Queue.Index == 0)
		{
			Promise.SetValue(FPCGGPUTimingData{ .BusyMs = BusyMs });
		}
		return EOnTimingResultsAction::Delete;
	}
};

#endif // HAS_GPU_STATS && PCG_PROFILING_ENABLED
