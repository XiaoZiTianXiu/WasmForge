// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindStats.h"

#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "Shared/DynamicWindCommon.h"

namespace DynamicWind::Stats
{
	bool IsEnabled()
	{
	#if STATS
		return FThreadStats::IsCollectingData(GET_STATID(STAT_DynamicWind_VisibleInstances));
	#else
		return false;
	#endif
	}

	void Reset(FState& State)
	{
		State.Pending.Empty();
	}

	void Drain(FState& State)
	{
		while (!State.Pending.IsEmpty()
			&& State.Pending[0]->DispatchCounters.IsValid()
			&& State.Pending[0]->DispatchCounters->IsReady())
		{
			TUniquePtr<FPending> Done = MoveTemp(State.Pending[0]);
			State.Pending.RemoveAt(0, EAllowShrinking::No);

			const uint32* Counters = (const uint32*)Done->DispatchCounters->Lock(DYNAMIC_WIND_NUM_DISPATCH_COUNTERS * sizeof(uint32));
			SET_DWORD_STAT(STAT_DynamicWind_VisibleInstances,      Counters[DYNAMIC_WIND_COUNTER_VISIBLE_COUNT]);
			SET_DWORD_STAT(STAT_DynamicWind_AliveSlots,            Counters[DYNAMIC_WIND_COUNTER_ALIVE_SLOTS]);
			SET_DWORD_STAT(STAT_DynamicWind_PerSlotForceMatches,   Counters[DYNAMIC_WIND_COUNTER_PER_SLOT_FORCES]);
			SET_DWORD_STAT(STAT_DynamicWind_PerSlotCapsuleMatches, Counters[DYNAMIC_WIND_COUNTER_PER_SLOT_CAPSULES]);
			SET_DWORD_STAT(STAT_DynamicWind_CardinalsEmitted,      Counters[DYNAMIC_WIND_COUNTER_CARDINALS_EMITTED]);
			Done->DispatchCounters->Unlock();
		}
	}

	void Queue(FState& State, FRDGBuilder& GraphBuilder, FRDGBufferRef DispatchCountersRDG)
	{
		if (!DispatchCountersRDG)
		{
			return;
		}

		TUniquePtr<FPending> Pending = MakeUnique<FPending>();
		Pending->DispatchCounters = MakeUnique<FRHIGPUBufferReadback>(TEXT("DynamicWind.Debug.DispatchCounters"));
		AddEnqueueCopyPass(GraphBuilder, Pending->DispatchCounters.Get(), DispatchCountersRDG,
			DYNAMIC_WIND_NUM_DISPATCH_COUNTERS * sizeof(uint32));

		State.Pending.Add(MoveTemp(Pending));
	}
}
