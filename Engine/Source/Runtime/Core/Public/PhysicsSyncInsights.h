// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "HAL/Platform.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Trace/Trace.h"

// Opt-in Unreal Insights instrumentation along the
//     game thread -> physics thread -> SyncBodies -> render thread
// handoff, for profiling the physics-thread sync point.
//
// Shape mirrors r.VsyncInformationInsights (see RHIUtilities.cpp) so Vsync and
// PhysSync bookmarks can be read on one timeline.
//
// Three gates, all of which must hold for a bookmark to emit:
//   1. Compile-time UE_PHYSICS_SYNC_INSIGHTS (= !UE_BUILD_SHIPPING). Symbols
//      and CVar are compiled out of Shipping.
//   2. Runtime CVar r.PhysicsSyncInformationInsights (tri-state 0/1/2).
//   3. Trace channel PhysicsSyncChannel enabled in the capture, e.g.
//      -trace=default,bookmark,cpu,PhysicsSync .
//
// CVar values:
//   0 - Off (default)
//   1 - Per-stage bookmarks carrying frame counter
//   2 - Per-stage bookmarks plus per-stage delta-ms in the bookmark name

#if !UE_BUILD_SHIPPING
	#define UE_PHYSICS_SYNC_INSIGHTS 1
#else
	#define UE_PHYSICS_SYNC_INSIGHTS 0
#endif

#if UE_PHYSICS_SYNC_INSIGHTS

extern CORE_API int32 GPhysicsSyncInformationInsights;

UE_TRACE_CHANNEL_EXTERN(PhysicsSyncChannel, CORE_API);

// Emit a bookmark at the current cycle, gated on the CVar and PhysicsSyncChannel.
//   PHYS_SYNC_BOOKMARK(TEXT("PhysSync GT SyncBodiesBegin F:%u"), (uint32)GFrameCounter);
#define PHYS_SYNC_BOOKMARK(Format, ...) \
	do { \
		if (GPhysicsSyncInformationInsights && UE_TRACE_CHANNELEXPR_IS_ENABLED(PhysicsSyncChannel)) \
		{ \
			TRACE_BOOKMARK_CYCLES(FPlatformTime::Cycles64(), Format, ##__VA_ARGS__); \
		} \
	} while (0)

// Backdate a bookmark to a specific cycle, e.g. when emitting a physics-thread
// event from the game thread after the async wait completes.
#define PHYS_SYNC_BOOKMARK_AT(Cycle, Format, ...) \
	do { \
		if (GPhysicsSyncInformationInsights && UE_TRACE_CHANNELEXPR_IS_ENABLED(PhysicsSyncChannel)) \
		{ \
			TRACE_BOOKMARK_CYCLES((Cycle), Format, ##__VA_ARGS__); \
		} \
	} while (0)

// Scoped CPU timing event on PhysicsSyncChannel (and CpuChannel), gated on the CVar.
// Produces the colored bars in Insights Timing view; duration is what the
// frame-of-latency measurement is actually read off of.
#define PHYS_SYNC_SCOPE(NameStr) \
	TRACE_CPUPROFILER_EVENT_SCOPE_STR_ON_CHANNEL_CONDITIONAL( \
		NameStr, PhysicsSyncChannel, GPhysicsSyncInformationInsights != 0)

#else // !UE_PHYSICS_SYNC_INSIGHTS

#define PHYS_SYNC_BOOKMARK(Format, ...)            do {} while (0)
#define PHYS_SYNC_BOOKMARK_AT(Cycle, Format, ...)  do {} while (0)
#define PHYS_SYNC_SCOPE(NameStr)

#endif // UE_PHYSICS_SYNC_INSIGHTS
