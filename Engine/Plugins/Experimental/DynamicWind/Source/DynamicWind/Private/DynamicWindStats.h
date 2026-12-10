// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIGPUReadback.h"
#include "Stats/Stats.h"

class FRDGBuilder;
class FRDGBuffer;
using FRDGBufferRef = FRDGBuffer*;

DECLARE_STATS_GROUP(TEXT("Dynamic Wind"), STATGROUP_DynamicWind, STATCAT_Advanced);

DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Active Forces"),         STAT_DynamicWind_ActiveForces,          STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Active Push Capsules"),  STAT_DynamicWind_ActivePushCapsules,    STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Registered Assets"),     STAT_DynamicWind_RegisteredAssets,      STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Active Batches"),        STAT_DynamicWind_ActiveBatches,         STATGROUP_DynamicWind, );

DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Visible Instances"),     STAT_DynamicWind_VisibleInstances,      STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Alive Slots"),           STAT_DynamicWind_AliveSlots,            STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Per-Slot Forces"),       STAT_DynamicWind_PerSlotForceMatches,   STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Per-Slot Capsules"),     STAT_DynamicWind_PerSlotCapsuleMatches, STATGROUP_DynamicWind, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Cardinals Emitted"),     STAT_DynamicWind_CardinalsEmitted,      STATGROUP_DynamicWind, );

DECLARE_MEMORY_STAT_EXTERN(TEXT("Bone State Buffer"),            STAT_DynamicWind_BoneStateBufferMem,    STATGROUP_DynamicWind, );
DECLARE_MEMORY_STAT_EXTERN(TEXT("Bone Data Buffer"),             STAT_DynamicWind_BoneDataBufferMem,     STATGROUP_DynamicWind, );
DECLARE_MEMORY_STAT_EXTERN(TEXT("Leaf Path Buffer"),             STAT_DynamicWind_LeafPathBufferMem,     STATGROUP_DynamicWind, );

namespace DynamicWind::Stats
{
	struct FPending
	{
		TUniquePtr<FRHIGPUBufferReadback> DispatchCounters;
	};

	struct FState
	{
		TArray<TUniquePtr<FPending>> Pending;
	};

	bool IsEnabled();
	void Drain(FState& State);
	void Queue(FState& State, FRDGBuilder& GraphBuilder, FRDGBufferRef DispatchCountersRDG);
	void Reset(FState& State);
}

#if STATS
	#define DYNAMICWIND_STATS_DRAIN(State) \
		do { if (DynamicWind::Stats::IsEnabled()) { DynamicWind::Stats::Drain(State); } } while (false)
	#define DYNAMICWIND_STATS_QUEUE(State, Builder, DispatchCounters) \
		do { if (DynamicWind::Stats::IsEnabled()) { DynamicWind::Stats::Queue(State, Builder, DispatchCounters); } } while (false)
	#define DYNAMICWIND_STATS_RESET(State) \
		DynamicWind::Stats::Reset(State)
#else
	#define DYNAMICWIND_STATS_DRAIN(...) do {} while (false)
	#define DYNAMICWIND_STATS_QUEUE(...) do {} while (false)
	#define DYNAMICWIND_STATS_RESET(...) do {} while (false)
#endif
