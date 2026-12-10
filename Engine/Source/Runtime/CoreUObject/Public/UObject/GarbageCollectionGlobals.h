// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	GarbageCollectionGlobals.h: Garbage Collection Global State Vars
=============================================================================*/

#pragma once

#include "UObject/ObjectMacros.h"

/**
 * Whether the garbage collector's write barriers are compiled in. Always set by UnrealBuildTool from bWithGCBarrier,
 * which defaults to off for everything but the editor, so a target that wants the barriers has to ask for them. Having
 * them compiled in does not mean incremental reachability analysis is running: gc.AllowIncrementalReachability still
 * controls that, and the editor for instance ships the barriers with the setting off. Building without them however
 * makes GIsIncrementalReachabilityPending below a constant so the barriers fold away, and the feature can then no
 * longer be turned on at runtime.
 *
 * The fallback below only applies to tools that parse these headers outside of a build (or when someone includes the header
 * pathing to it directly without referencing the CoreUObject module), where compiling the barriers out would silently 
 * misrepresent the code, and it makes a build that somehow loses the definition fall back to the slower but correct behaviour.
 */
#ifndef UE_WITH_GC_BARRIER
	#define UE_WITH_GC_BARRIER 1
#endif

namespace UE::GC
{
#if UE_WITH_GC_BARRIER || USING_CODE_ANALYSIS
	/**
     * true if incremental reachability analysis is in progress (global for faster access in low level structs and functions otherwise use IsIncrementalReachabilityAnalisysPending())
	 * Declared as a variable rather than a constant while code analysis is running, prevent lots of '<constant> && <expr>' warnings
	 */
	extern COREUOBJECT_API TSAN_ATOMIC(bool) GIsIncrementalReachabilityPending;
#else
	inline constexpr bool GIsIncrementalReachabilityPending = false;
#endif
}
