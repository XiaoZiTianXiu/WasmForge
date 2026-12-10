// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Time from emscripten_get_now() (milliseconds, microsecond resolution when the page is cross-origin isolated).

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformTime.h"
#include <emscripten/emscripten.h>
#include <time.h> // IWYU pragma: export

struct FWasmPlatformTime : public FGenericPlatformTime
{
	static CORE_API double InitTiming();

	/**
	 * Seconds since the first time query, plus GetSecondsTimeOffset() as on Windows and Apple. emscripten_get_now() counts
	 * milliseconds since 1970 in a pthread build (performance.timeOrigin + performance.now()); at that size a double resolves
	 * only about 0.24 microseconds, so every time difference the engine takes (a fixed frame rate's delta time among them)
	 * was off by up to that much.
	 */
	static inline double Seconds()
	{
		return GetMillisecondsSinceOrigin() * 0.001 + GetSecondsTimeOffset();
	}

	static inline uint32 Cycles()
	{
		return static_cast<uint32>(static_cast<uint64>(GetMillisecondsSinceOrigin() * 1000.0));
	}

	/** Microseconds since the first time query (SecondsPerCycle64 is 1e-6) */
	static inline uint64 Cycles64()
	{
		return static_cast<uint64>(GetMillisecondsSinceOrigin() * 1000.0);
	}

	/** Seconds() == Cycles64() * SecondsPerCycle64 + GetSecondsTimeOffset() */
	static inline double GetSecondsTimeOffset()
	{
		return 16777216.0;
	}

private:
	static inline double GetMillisecondsSinceOrigin()
	{
		// emscripten_get_now() is the same clock on every thread, so the origin is too, whichever thread asks first
		static const double OriginMs = emscripten_get_now();
		return emscripten_get_now() - OriginMs;
	}
};

typedef FWasmPlatformTime FPlatformTime;
