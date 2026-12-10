// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaLogger.h"

namespace uba
{
	enum MutexHandle : u64 {};
	inline constexpr MutexHandle InvalidMutexHandle = MutexHandle(0);
	MutexHandle CreateMutexW(bool bInitialOwner, const tchar* name);
	void ReleaseMutex(MutexHandle mutex);
	void CloseMutex(MutexHandle mutex);

	enum ProcHandle : u64 {};
	inline constexpr ProcHandle InvalidProcHandle = (ProcHandle)0ull;
	ProcHandle GetCurrentProcessHandle();

	u32 GetEnvironmentVariableW(const tchar* name, tchar* buffer, u32 nSize);
	bool SetEnvironmentVariableW(const tchar* name, const tchar* value);
	u32 ExpandEnvironmentStringsW(const tchar* lpSrc, tchar* lpDst, u32 nSize);
	u32 GetLogicalProcessorCount();
	u32 GetProcessorGroupCount();

	void ElevateCurrentThreadPriority();
	void PrefetchVirtualMemory(const void* mem, u64 size);

	void GetMachineId(StringBufferBase& out);
	bool GetMemoryInfo(Logger& logger, u64& outAvailable, u64& outTotal); // Total is the commit limit, or physical plus a page file guess when the page file cannot be queried. Prefer GetMemoryInfo2

	struct MemoryInfo
	{
		u64 physicalTotal = 0;
		u64 physicalAvailable = 0;
		u64 commitLimit = 0; // Physical plus page file. Equals physicalTotal where there is nothing to query, making commit guards no-ops there
		u64 commitAvailable = 0;
		u64 commitCharge = 0;
		u64 pageFileTotal = 0; // Page file or swap only, excluding physical. Zero where it cannot be queried, which is not the same as a machine with no page file
		u64 pageFileInUse = 0; // Bytes actually written out, unlike commitCharge minus physical use, which counts committed pages that were never touched
	};

	enum class MemThresholdMode : u8
	{
		Legacy, // Both percentages apply to GetMemoryInfo's total, so a kill percent under the commit-to-physical ratio cannot fire before the machine pages
		Split, // Physical and commit each get their own wait/kill pair, compared against their own measured quantity, whichever trips first
		Headroom, // Same two axes, but each threshold is its base minus a reserve in bytes rather than a fraction of it
	};

	bool GetMemoryInfo2(Logger& logger, MemoryInfo& out); // Raw numbers only, nothing derived and nothing latched
	bool TryParseMemThresholdMode(MemThresholdMode& out, const tchar* str);
	inline u64 MemPercentOf(u64 value, u8 percent) { return u64(double(value) * double(percent) / 100.0); }
	// Zero gives the base back, arming the axis at the limit rather than disabling it. At or above the base clamps to one byte, since zero is what a threshold comparison reads as "axis off"
	inline u64 MemReserveBelow(u64 value, u64 reserve) { return reserve < value ? value - reserve : 1; }

	// A reserve is configured in bytes, so on a small enough machine a few gb is a quarter of it. Every Headroom threshold, host or helper, has to pass its reserve through this against its own axis
	constexpr u8 MemReserveCapPercent = 10;
	inline u64 MemCapReserve(u64 reserve, u64 axisTotal, u8 capPercent = MemReserveCapPercent) { u64 cap = MemPercentOf(axisTotal, capPercent); return reserve < cap ? reserve : cap; }

	void GetSystemInfo(Logger& logger, StringBufferBase& out);
	bool GetCpuTime(u64& outTotalTime, u64& outIdleTime, u64* outIoWait = nullptr); // outIoWait set to ~0 on platforms without iowait accounting (everything but linux)
	u64 GetDiskFreeBytes(const tchar* dir);

	struct NicThrottleCounter // A nic driver stat indicating the hypervisor/network is throttling traffic (packets queued/dropped)
	{
		char interfaceName[16];
		char name[32]; // e.g. pps_allowance_exceeded - packet rate cap, the one jumbo frames help against (fewer packets per byte)
		u64 value;
	};
	u32 GetNicThrottleCounters(NicThrottleCounter* out, u32 capacity); // Scans ethtool stats on all nics for throttle counters (*allowance_exceeded*). Linux only; aws ena exposes these, gcp/azure drivers currently have no equivalent
	bool GetTcpTimestampsEnabled(bool& outEnabled); // Linux only; PAWS requires this. Returns false if not readable (non-linux)
	u32 GetMaxNicMtu(); // Largest MTU across non-loopback nics (linux). 0 if unknown. >=9000 == jumbo frames enabled
	bool GetMemoryMapCounts(u64& outCount, u64& outMax); // Process memory mapping (vma) count vs kernel limit (vm.max_map_count). Linux only. mmap fails with ENOMEM at the limit regardless of free ram

	void SetMemoryWorkingSet(Logger& logger, u64 minWorkingSet);
	void LockMemory(Logger& logger, void* dest, u64 size, const tchar* hint);

	#if PLATFORM_WINDOWS
	StringView GetUbaWineModulePath();
	void* GetUbaWineModule();
	#endif
}
