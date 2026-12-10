// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTimer.h"
#include "UbaPlatform.h"
#include "UbaStringBuffer.h"

#include <wchar.h>
#if !PLATFORM_WINDOWS
#include <sys/time.h>
#endif

#define UBA_USE_GETTIMEOFDAY 0

namespace uba
{
	#if !PLATFORM_WINDOWS
	u64 GetRawTimeNs()
	{
		#if PLATFORM_MAC
		return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
		#else
		// CLOCK_REALTIME, not CLOCK_MONOTONIC: under WSL2/Hyper-V the kernel's
		// TSC calibration can be off by several percent, but CLOCK_REALTIME is
		// step-corrected to track the host wall-clock via host-time-integration.
		// Same vDSO cost (~17 ns/call), accurate units, agrees with the visualizer
		// running on the host.
		struct timespec ts;
		if (clock_gettime(CLOCK_REALTIME, &ts) == -1)
			FatalError(1401, TC("clock_gettime(CLOCK_REALTIME) failed"));
		return u64(ts.tv_sec * 1'000'000'000LL + ts.tv_nsec);
		#endif
	}
	#endif

	u64 GetTime()
	{
	#if PLATFORM_WINDOWS
		LARGE_INTEGER li;
		QueryPerformanceCounter(&li);
		return li.QuadPart;
	#elif UBA_USE_GETTIMEOFDAY
		timeval tv;
		gettimeofday(&tv, NULL); // Returns time in microseconds since 1 Jan 1970
		return u64(tv.tv_sec) * 1'000'000ull + u64(tv.tv_usec);
	#else
		return GetRawTimeNs();
	#endif
	}

	u64 GetFrequency()
	{
	#if PLATFORM_WINDOWS
		static u64 frequency = []() { LARGE_INTEGER li; QueryPerformanceFrequency(&li); return li.QuadPart; }();
		return frequency;
	#elif UBA_USE_GETTIMEOFDAY
		return 1000000LL;
	#else
		return 1'000'000'000LL;
	#endif
	}

	u64 GetSystemTimeUs()
	{
		#if PLATFORM_WINDOWS
		constexpr u64 EPOCH_DIFF = 11'644'473'600ull; // Seconds from 1 Jan. 1601 to 1970 (windows to linux)
		FILETIME st;
		GetSystemTimeAsFileTime(&st);
		return *(u64*)&st / 10 - (EPOCH_DIFF*1'000'000ull);
		#else
		timeval tv;
		gettimeofday(&tv, NULL); // Returns time in microseconds since 1 Jan 1970
		return u64(tv.tv_sec) * 1'000'000ull + u64(tv.tv_usec);
		#endif
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct IoTrackEntry
	{
		Atomic<u32> used;
		Atomic<u64> start;
		Atomic<const tchar*> op;
		Atomic<const tchar*> name; // Points at the tracked caller's buffer; only valid while start is unchanged
	};
	constexpr u32 IoTrackEntryCount = 64;
	IoTrackEntry g_ioTrackEntries[IoTrackEntryCount];

	IoTrackEntry* IoTrackClaim(const tchar* op, const tchar* name, u64 start)
	{
		for (u32 i = 0; i != IoTrackEntryCount; ++i)
		{
			IoTrackEntry& entry = g_ioTrackEntries[i];
			u32 expected = 0;
			if (entry.used.load(std::memory_order_relaxed) || !entry.used.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed))
				continue;
			entry.op.store(op, std::memory_order_relaxed);
			entry.name.store(name, std::memory_order_relaxed);
			entry.start.store(start, std::memory_order_release); // Publishes op/name; readers re-check start after reading them
			return &entry;
		}
		return nullptr;
	}

	void IoTrackRelease(IoTrackEntry* entry)
	{
		entry->start.store(0, std::memory_order_release);
		entry->used.store(0, std::memory_order_release);
	}

	u64 IoTrackGetOldest(StringBufferBase& outDesc)
	{
		outDesc.Clear();

		u64 now = GetTime();
		u64 oldest = 0;
		IoTrackEntry* oldestEntry = nullptr;
		for (u32 i = 0; i != IoTrackEntryCount; ++i)
		{
			IoTrackEntry& entry = g_ioTrackEntries[i];
			u64 start = entry.start.load(std::memory_order_acquire);
			if (!start || start > now)
				continue;
			if (!oldest || start < oldest)
			{
				oldest = start;
				oldestEntry = &entry;
			}
		}
		if (!oldest)
			return 0;

		// name points at the tracked caller's buffer; it stays valid while the call is in flight,
		// so re-check start after copying and discard the copy if the call finished meanwhile
		const tchar* op = oldestEntry->op.load(std::memory_order_relaxed);
		const tchar* name = oldestEntry->name.load(std::memory_order_relaxed);
		outDesc.Append(op ? op : TC("<unknown>"));
		if (name)
		{
			u64 nameLen = TStrlen(name);
			outDesc.Append('(').Append(name, nameLen < 400 ? nameLen : 400).Append(')');
		}
		if (oldestEntry->start.load(std::memory_order_acquire) != oldest)
			outDesc.Clear();

		return oldest;
	}
}