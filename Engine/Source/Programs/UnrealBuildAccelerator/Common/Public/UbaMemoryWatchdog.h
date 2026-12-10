// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaEnvironment.h"
#include "UbaProcessStats.h"
#include "UbaSynchronization.h"
#include "UbaThread.h"
#include "UbaUnorderedMap.h"

namespace uba
{
	class ConfigTable;
	class Logger;
	class Trace;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	// Free functions so the arithmetic is unit testable without a watchdog or a build

	enum class MemEstimateMode : u8
	{
		Legacy, // Every group's peak average on top of measured usage, so a running process is counted twice
		Measured, // Measured usage plus only the growth the running processes have not reached yet
	};

	bool TryParseMemEstimateMode(MemEstimateMode& out, const tchar* str);

	struct MemTickGroup
	{
		u64 average = 0;
		u32 activeProcessCount = 0;
	};

	struct MemTickProcess
	{
		u64 groupAverage = 0;
		u64 sampledMemory = 0;
	};

	// A threshold only means something against the quantity it came from, so each axis carries its own pair and trips on whichever is reached first
	struct MemTickInput
	{
		u64 memTotal = 0; // What GetMemoryInfo calls the total
		u64 memUsed = 0; // Commit charge
		u64 physicalTotal = 0;
		u64 physicalUsed = 0;
		u64 commitLimit = 0;
		u64 trackedProcessMemory = 0; // Summed private commit of every process the watchdog managed to sample
		u64 untrackedMemory = 0;
		u64 pendingReserve = 0; // Measured only. Covers processes spawned since the last walk, which are not in processes yet
		const Vector<MemTickGroup>* groups = nullptr; // Legacy only
		const Vector<MemTickProcess>* processes = nullptr; // Measured only
		u8 headroomScale = 100; // Measured only. Above 100 covers processes that outgrow their group's peak
		u8 startWaitPercent = 0; // Of physical memory in Split, of memTotal in Legacy
		u8 startKillPercent = 0; // Of physical memory in Split, of memTotal in Legacy
		u8 commitWaitPercent = 100; // Split only
		u8 commitKillPercent = 100; // Split only. 100 cannot fire, since the commit charge can never exceed the commit limit

		// Headroom only. A zero wait reserve means "use the measured overshoot" rather than "no guard"
		u64 commitWaitReserve = 0;
		u64 commitKillReserve = 0;
		u64 physicalWaitReserve = 0;
		u64 physicalKillReserve = 0;
		u64 commitOvershoot = 0; // Used as the wait reserve when none is configured
		u64 physicalOvershoot = 0;
		u8 killReserveCapPercent = MemReserveCapPercent;
	};

	struct MemTickOutput
	{
		u64 estimate = 0; // Commit charge plus the growth still expected out of what is already running
		u64 physicalEstimate = 0; // That same growth applied to resident memory
		u64 estimatedProcessMemory = 0;
		u64 baseline = 0;
		u64 waitThreshold = 0; // Against estimate
		u64 killThreshold = 0; // Against memUsed, since killing answers what already happened rather than a prediction
		u64 physicalWaitThreshold = 0; // Against physicalEstimate. Zero disables the axis
		u64 physicalKillThreshold = 0; // Against physicalUsed. Zero disables the axis
	};

	MemTickOutput ComputeMemTick(const MemTickInput& input, MemEstimateMode estimateMode, MemThresholdMode thresholdMode);

	// Gives the memory back within seconds of a spawning burst instead of holding the build's worst moment against it all run
	constexpr u8 MemOvershootDecayPercent = 97;

	// How far measured usage ran past the estimate published for it, as a decaying running maximum. Undefined until something has been published, so the first tick skips it
	u64 UpdateMemOvershoot(u64 previousOvershoot, u64 measured, u64 publishedEstimate);

	// Taken by the spawning thread and given back by whichever of the watchdog, the exit path or the reuse path gets there first, so it must be safe to call from all at once
	void ReleaseMemReserve(Atomic<u64>& processReserve, Atomic<u64>& totalReserve);

	////////////////////////////////////////////////////////////////////////////////////////////////////

	// The memgroups file, a per-workspace cache of every group's peak average. Kept out of the watchdog so the version and pruning rules are testable

	constexpr u16 MemTrackTableVersion = 4;

	struct MemGroupRecord
	{
		u64 key = 0;
		u64 average = 0;
		u32 lastUsedBuildIndex = 0;
	};

	bool ParseMemTrackTable(Vector<MemGroupRecord>& outRecords, u32& outBuildIndex, const u8* data, u64 dataSize); // Reads versions 2 to 4. Version 2 has no build index, so outBuildIndex comes back zero. Versions 2 and 3 carry a dropped baseline field
	u64 GetMemTrackTableWriteSize(u64 recordCount);
	void WriteMemTrackTable(u8* data, u64 dataSize, u32 buildIndex, const Vector<MemGroupRecord>& records);
	void PruneMemTrackRecords(Vector<MemGroupRecord>& records, u32 buildIndex, u32 pruneBuilds, u32 maxEntries); // Drops records unused for pruneBuilds builds, then the least recently used once maxEntries is exceeded. Zero disables either limit

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct MemoryWatchdogCreateInfo
	{
		u8 tracingLevel = 0;
		u8 startWaitPercent = 85;
		u8 startKillPercent = 95;
		u8 commitWaitPercent = 100;
		u8 commitKillPercent = 100;
		u8 headroomScale = 100;
		MemThresholdMode thresholdMode = MemThresholdMode::Legacy;
		MemEstimateMode estimateMode = MemEstimateMode::Legacy;
		u32 pagefileActivityThreshold = 0;
		u32 sampleIntervalMs = 1000;
		u32 sampleIntervalBusyMs = 1000;
		u32 groupMaxEntries = 0;
		u32 groupPruneBuilds = 0;
		u64 commitWaitReserve = 0;
		u64 commitKillReserve = 0;
		u64 physicalWaitReserve = 0;
		u64 physicalKillReserve = 0;
	};

	void ApplyMemoryWatchdogConfig(MemoryWatchdogCreateInfo& out, const ConfigTable& table, Logger& logger);

	// The scheduler owns the start info, so the watchdog holds only the parts it reads
	struct MemoryAction
	{
		u64 memoryGroupId = 0;
		u64 predictedMemoryUsage = 0;
		Atomic<u64>* pendingReserve = nullptr;
	};

	struct MemoryProcessId
	{
		u32 pid = 0;
		u64 createTime = 0;

		bool IsValid() const { return createTime != 0; }
	};

	// The scheduler owns the processes, so a decision to stop spawning or to kill is handed back rather than acted on here
	struct MemoryWatchdogHooks
	{
		Function<void(const StringView& reason)> killNewestProcess;
		Function<u32()> getRunningLocalCount;
		Function<void()> wakeScheduler;
		Function<void(bool)> spawningDelayedChanged;

		// Paired around the tracking entry's lifetime, so the scheduler's exit info outlives the sampling of it
		Function<void(void* userData)> retainTrackedProcess;
		Function<void(void* userData)> releaseTrackedProcess;
	};

	class MemoryWatchdog
	{
	public:
		MemoryWatchdog(Logger& logger, Trace& trace);
		~MemoryWatchdog();

		bool Start(const MemoryWatchdogCreateInfo& info, const MemoryWatchdogHooks& hooks, const tchar* rootDir);
		void Stop();

		bool IsEnabled() const { return m_enabled; }

		// Spawn gate. The group's learned average floors the caller's prediction, one action's guess being the weaker evidence
		bool OkToSpawn(u32 runningLocalCount, u64 memoryGroupId, u64 predictedMemoryUsage);
		void SetSpawningDelayed(bool delayed);

		void ProcessStart(const MemoryAction& action);
		void ProcessGroupExit(const MemoryAction& action, u64 processPeakMemory);
		void ReleasePendingReserve(const MemoryAction& action);

		void TrackProcess(const MemoryProcessId& id, AtomicU64* peakMemory, const MemoryAction& action, bool isScheduled, void* releaseUserData);
		void UntrackProcess(const MemoryProcessId& id);
		void SetProcessAction(const MemoryProcessId& id, const MemoryAction& action);

		u64 GetLeakedProcessCounts() const { return m_leakedProcessCounts; }

	private:
		struct GroupStats;
		struct GroupTraceRow { u64 key; u64 average; };
		struct GroupEntry;
		struct TrackedProcess;

		// Only the per-process walk reads these records, so there is nothing to keep where it does not run or has stopped. UntrackProcess stays ungated and balances itself on the lookup
		bool IsTrackingProcesses() const { return IsWindows && m_enabled; }

		u64 GetGroupAverage(u64 memoryGroupId);
		// Every atomic the gate needs, read once so a scan can test it against each candidate's prediction without re-reading them
		struct SpawnGate
		{
			u64 commitFloor = 0; // What the estimate and the unabsorbed reserve already account for on the commit axis
			u64 physicalFloor = 0;
			u64 waitThreshold = 0;
			u64 physicalWaitThreshold = 0;
			bool inKillCooldown = false;
		};

		SpawnGate LoadSpawnGate();
		static bool IsWithinThresholds(const SpawnGate& gate, u32 runningLocalCount, u64 predictedMemoryUsage);
		void ThreadLoop();
		void SnapshotGroups(Vector<MemTickGroup>& outGroups, UnorderedMap<u64, u64>& outAverages, Vector<GroupTraceRow>& outTraceRows);
		void SampleProcesses(Vector<MemTickProcess>& outProcesses, const UnorderedMap<u64, u64>& groupAverages, u8* snapshot, u64& outTrackedMemory, u64& outUntrackedMemory, u32& outProcessCount);
		void PublishTick(const MemTickOutput& tick, u64 pendingReserve);
		void ReportLeakedGroupCounts();
		void LoadTrackTable(const tchar* rootDir);
		void SaveTrackTable();

		Logger& m_logger;
		Trace& m_trace;

		Atomic<bool> m_enabled = false;
		bool m_started = false;
		Atomic<bool> m_delaySpawning = false;
		Event m_threadEvent;
		Thread m_thread;
		MemoryWatchdogHooks m_hooks;
		TString m_trackTablePath;

		Atomic<u64> m_sampleCount = 0; // Start waits on this rather than the estimate, which can legitimately be zero
		Atomic<u64> m_estimatedUsage = 0;
		Atomic<u64> m_estimatedPhysicalUsage = 0;
		// Not m_estimatedUsage, which Legacy moves on every spawn and exit between ticks. Overshoot against a moved number reads those spawns as accuracy
		Atomic<u64> m_publishedEstimate = 0;
		Atomic<u64> m_waitThreshold = 0;
		Atomic<u64> m_physicalWaitThreshold = 0;
		Atomic<u64> m_pendingReserve = 0; // Covers processes spawned since the last walk, which have no sample of their own yet
		Atomic<u64> m_publishedReserve = 0; // How much of the above the published estimate already covers, so the gate adds only what came after
		Atomic<u64> m_lastKillTime = 0;
		Atomic<u64> m_maxGroupAverage = 0; // Bound for the lock-free gate, so it can only be too pessimistic. Converges to the largest average on record, which is one action's peak rather than anything cumulative

		MemoryWatchdogCreateInfo m_settings;

		u64 m_commitOvershoot = 0; // What an unset wait reserve falls back to. Watchdog thread only
		u64 m_physicalOvershoot = 0;

		Futex m_groupLock;
		UnorderedMap<u64, GroupStats> m_groups;
		UnorderedMap<u64, GroupEntry> m_groupDb;
		u64 m_leakedProcessCounts = 0; // Result of the shutdown check, so a test can assert the reuse path balanced
		u32 m_buildIndex = 1; // This build's stamp, one past whatever the loaded file carried

		Futex m_processLock;
		UnorderedMap<StringKey, TrackedProcess> m_processes;
	};
}
