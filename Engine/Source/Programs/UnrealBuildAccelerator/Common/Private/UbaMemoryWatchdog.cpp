// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaMemoryWatchdog.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaConfig.h"
#include "UbaFileAccessor.h"
#include "UbaLogger.h"
#include "UbaTrace.h"
#include <algorithm>

#if PLATFORM_WINDOWS
#include <winternl.h>
#endif

namespace uba
{
	#if PLATFORM_WINDOWS
	constexpr u32 CreateTimeOffset = 32;
	constexpr u32 PidOffset = 80;
	constexpr u32 PagefileUsageOffset = 184;
	static_assert(offsetof(SYSTEM_PROCESS_INFORMATION, UniqueProcessId) == PidOffset);

	struct UBA_SYSTEM_PERFORMANCE_INFORMATION
	{
		LARGE_INTEGER IdleTime;
		LARGE_INTEGER ReadTransferCount;
		LARGE_INTEGER WriteTransferCount;
		LARGE_INTEGER OtherTransferCount;
		ULONG ReadOperationCount;
		ULONG WriteOperationCount;
		ULONG OtherOperationCount;
		ULONG AvailablePages;
		ULONG TotalCommittedPages;
		ULONG TotalCommitLimit;
		ULONG PeakCommitment;
		ULONG PageFaults;
		ULONG WriteCopyFaults;
		ULONG TransitionFaults;
		ULONG CacheTransitionFaults;
		ULONG DemandZeroFaults;
		ULONG PagesRead;
		ULONG PageReadIos;
		ULONG CacheReads;
		ULONG CacheIos;
		ULONG PagefilePagesWritten;
	};
	static_assert(sizeof(UBA_SYSTEM_PERFORMANCE_INFORMATION) <= sizeof(SYSTEM_PERFORMANCE_INFORMATION));
	#endif

	constexpr u32 TraceStartRow = 20;
	constexpr u64 KillCooldownMs = 3000;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	bool TryParseMemEstimateMode(MemEstimateMode& out, const tchar* str)
	{
		if (Equals(str, TC("Legacy")))
			out = MemEstimateMode::Legacy;
		else if (Equals(str, TC("Measured")))
			out = MemEstimateMode::Measured;
		else
			return false;
		return true;
	}

	void ReleaseMemReserve(Atomic<u64>& processReserve, Atomic<u64>& totalReserve)
	{
		if (u64 reserve = processReserve.exchange(0))
			totalReserve -= reserve;
	}

	u64 UpdateMemOvershoot(u64 previousOvershoot, u64 measured, u64 publishedEstimate)
	{
		u64 overshoot = measured - Min(publishedEstimate, measured);
		return Max(overshoot, MemPercentOf(previousOvershoot, MemOvershootDecayPercent));
	}

	MemTickOutput ComputeMemTick(const MemTickInput& input, MemEstimateMode estimateMode, MemThresholdMode thresholdMode)
	{
		MemTickOutput out;

		switch (thresholdMode)
		{
		case MemThresholdMode::Legacy:
			out.waitThreshold = MemPercentOf(input.memTotal, input.startWaitPercent);
			out.killThreshold = MemPercentOf(input.memTotal, input.startKillPercent);
			break;

		case MemThresholdMode::Split:
			out.waitThreshold = MemPercentOf(input.commitLimit, input.commitWaitPercent);
			out.killThreshold = MemPercentOf(input.commitLimit, input.commitKillPercent);
			out.physicalWaitThreshold = MemPercentOf(input.physicalTotal, input.startWaitPercent);
			out.physicalKillThreshold = MemPercentOf(input.physicalTotal, input.startKillPercent);
			break;

		case MemThresholdMode::Headroom:
		{
			// Floored at the kill reserve, or the gate would spawn past the line the killer fires at
			u64 commitKillReserve = MemCapReserve(input.commitKillReserve, input.commitLimit, input.killReserveCapPercent);
			u64 physicalKillReserve = MemCapReserve(input.physicalKillReserve, input.physicalTotal, input.killReserveCapPercent);
			u64 commitWaitReserve = Max(input.commitWaitReserve ? input.commitWaitReserve : input.commitOvershoot, commitKillReserve);
			u64 physicalWaitReserve = Max(input.physicalWaitReserve ? input.physicalWaitReserve : input.physicalOvershoot, physicalKillReserve);

			out.waitThreshold = MemReserveBelow(input.commitLimit, commitWaitReserve);
			out.killThreshold = MemReserveBelow(input.commitLimit, commitKillReserve);
			out.physicalWaitThreshold = MemReserveBelow(input.physicalTotal, physicalWaitReserve);
			out.physicalKillThreshold = MemReserveBelow(input.physicalTotal, physicalKillReserve);
			break;
		}
		}

		out.baseline = input.memUsed - Min(input.trackedProcessMemory, input.memUsed);

		switch (estimateMode)
		{
		case MemEstimateMode::Legacy:
			if (input.groups)
				for (const MemTickGroup& group : *input.groups)
					out.estimatedProcessMemory += group.activeProcessCount * group.average;
			out.estimate = Max(input.memUsed, out.baseline + input.untrackedMemory + out.estimatedProcessMemory);
			break;

		case MemEstimateMode::Measured:
		{
			// Growth already reached is inside memUsed, so only the distance left is added
			u64 headroom = input.pendingReserve;
			if (input.processes)
				for (const MemTickProcess& process : *input.processes)
					headroom += process.groupAverage - Min(process.sampledMemory, process.groupAverage);
			out.estimatedProcessMemory = MemPercentOf(headroom, input.headroomScale);
			out.estimate = input.memUsed + out.estimatedProcessMemory;
			break;
		}
		}

		// Untouched commit carried onto resident memory, which is the pessimistic reading
		out.physicalEstimate = input.physicalUsed + (out.estimate - Min(input.memUsed, out.estimate));

		return out;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	constexpr u64 MemTrackRecordSize = sizeof(u64)*2 + sizeof(u32);

	bool ParseMemTrackTable(Vector<MemGroupRecord>& outRecords, u32& outBuildIndex, const u8* data, u64 dataSize)
	{
		if (dataSize < sizeof(u16))
			return false;

		BinaryReader reader(data, 0, dataSize);
		u16 version = reader.ReadU16();
		if (version != 2 && version != 3 && version != MemTrackTableVersion)
			return false;

		bool hasBuildIndex = version >= 3;
		bool hasBaseline = version <= 3; // Read past rather than reinterpreted, or every field after it shifts
		outBuildIndex = 0;
		if (hasBuildIndex)
		{
			if (reader.GetLeft() < sizeof(u32))
				return false;
			outBuildIndex = reader.ReadU32();
		}

		u64 recordSize = MemTrackRecordSize + (hasBaseline ? sizeof(u64) : 0) - (hasBuildIndex ? 0 : sizeof(u32));
		while (reader.GetLeft() >= recordSize)
		{
			MemGroupRecord& record = outRecords.emplace_back();
			record.key = reader.ReadU64();
			if (hasBaseline)
				reader.ReadU64();
			record.average = reader.ReadU64();
			// A missing stamp is not evidence of age, so it counts as used by the reading build
			record.lastUsedBuildIndex = hasBuildIndex ? reader.ReadU32() : outBuildIndex + 1;
		}
		return true;
	}

	u64 GetMemTrackTableWriteSize(u64 recordCount)
	{
		return sizeof(u16) + sizeof(u32) + recordCount*MemTrackRecordSize;
	}

	void WriteMemTrackTable(u8* data, u64 dataSize, u32 buildIndex, const Vector<MemGroupRecord>& records)
	{
		BinaryWriter writer(data, 0, dataSize);
		writer.WriteU16(MemTrackTableVersion);
		writer.WriteU32(buildIndex);
		for (const MemGroupRecord& record : records)
		{
			writer.WriteU64(record.key);
			writer.WriteU64(record.average);
			writer.WriteU32(record.lastUsedBuildIndex);
		}
	}

	void PruneMemTrackRecords(Vector<MemGroupRecord>& records, u32 buildIndex, u32 pruneBuilds, u32 maxEntries)
	{
		if (pruneBuilds)
		{
			// A stamp ahead of this build outlived a counter reset, so it counts as fresh
			auto isStale = [buildIndex, pruneBuilds](const MemGroupRecord& record) { return record.lastUsedBuildIndex < buildIndex && buildIndex - record.lastUsedBuildIndex >= pruneBuilds; };
			records.erase(std::remove_if(records.begin(), records.end(), isStale), records.end());
		}

		if (!maxEntries || records.size() <= maxEntries)
			return;

		// The key breaks ties so two machines that saw the same builds keep the same entries
		std::sort(records.begin(), records.end(), [](const MemGroupRecord& a, const MemGroupRecord& b) { return a.lastUsedBuildIndex != b.lastUsedBuildIndex ? a.lastUsedBuildIndex > b.lastUsedBuildIndex : a.key < b.key; });
		records.resize(maxEntries);
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct MemoryWatchdog::GroupStats
	{
		u64 average = 0;
		u64 history[10] = { 0 };
		u32 historyCounter = 0;
		u32 activeProcessCount = 0;
	};

	struct MemoryWatchdog::GroupEntry
	{
		u64 average = 0;
		u32 lastUsedBuildIndex = 0;
	};

	struct MemoryWatchdog::TrackedProcess
	{
		AtomicU64* peakMemory;
		Atomic<u64>* pendingReserve; // Null for a detoured child, and between a reuse hand-off and the action that follows it
		void* releaseUserData;
		u64 memoryGroupId;
		bool isScheduled;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void ApplyMemoryWatchdogConfig(MemoryWatchdogCreateInfo& out, const ConfigTable& table, Logger& logger)
	{
		u32 tracingLevel = 0;
		if (table.GetValueAsU32(tracingLevel, TC("MemTracingLevel")))
			out.tracingLevel = u8(Min(tracingLevel, 255u));

		GetValueAsMemPercent(out.startWaitPercent, table, TC("MemStartWaitPercent"), logger);
		GetValueAsMemPercent(out.startKillPercent, table, TC("MemStartKillPercent"), logger);
		GetValueAsMemPercent(out.commitWaitPercent, table, TC("MemCommitWaitPercent"), logger);
		GetValueAsMemPercent(out.commitKillPercent, table, TC("MemCommitKillPercent"), logger);
		GetValueAsU8InRange(out.headroomScale, table, TC("MemHeadroomScale"), 1, 255, logger);
		table.GetValueAsU32(out.pagefileActivityThreshold, TC("MemPagefileActivityThreshold"));
		table.GetValueAsU32(out.sampleIntervalMs, TC("MemSampleIntervalMs"));
		table.GetValueAsU32(out.sampleIntervalBusyMs, TC("MemSampleIntervalBusyMs"));
		table.GetValueAsU32(out.groupMaxEntries, TC("MemGroupMaxEntries"));
		table.GetValueAsU32(out.groupPruneBuilds, TC("MemGroupPruneBuilds"));
		table.GetValueAsBytes(out.commitWaitReserve, TC("MemCommitWaitReserve"));
		table.GetValueAsBytes(out.commitKillReserve, TC("MemCommitKillReserve"));
		table.GetValueAsBytes(out.physicalWaitReserve, TC("MemPhysicalWaitReserve"));
		table.GetValueAsBytes(out.physicalKillReserve, TC("MemPhysicalKillReserve"));

		const tchar* thresholdModeStr = nullptr;
		if (table.GetValueAsString(thresholdModeStr, TC("MemThresholdMode")) && !TryParseMemThresholdMode(out.thresholdMode, thresholdModeStr))
			logger.Warning(TC("Unknown MemThresholdMode '%s', using Legacy"), thresholdModeStr);

		const tchar* estimateModeStr = nullptr;
		if (table.GetValueAsString(estimateModeStr, TC("MemEstimateMode")) && !TryParseMemEstimateMode(out.estimateMode, estimateModeStr))
			logger.Warning(TC("Unknown MemEstimateMode '%s', using Legacy"), estimateModeStr);
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	MemoryWatchdog::MemoryWatchdog(Logger& logger, Trace& trace)
	:	m_logger(logger)
	,	m_trace(trace)
	{
	}

	MemoryWatchdog::~MemoryWatchdog()
	{
		Stop();
	}

	bool MemoryWatchdog::Start(const MemoryWatchdogCreateInfo& info, const MemoryWatchdogHooks& hooks, const tchar* rootDir)
	{
		UBA_ASSERT(hooks.killNewestProcess && hooks.getRunningLocalCount && hooks.wakeScheduler && hooks.spawningDelayedChanged && hooks.retainTrackedProcess && hooks.releaseTrackedProcess);

		m_settings = info;
		m_settings.sampleIntervalMs = Max(info.sampleIntervalMs, 1u);
		m_settings.sampleIntervalBusyMs = Max(info.sampleIntervalBusyMs, 1u);
		m_hooks = hooks;
		m_enabled = true;

		LoadTrackTable(rootDir);

		m_threadEvent.Create(EventResetType_Manual);
		m_thread.Start([this]() { ThreadLoop(); return 0; }, TC("UbaMemTrackLoop"));
		m_started = true;

		while (!m_thread.Wait(1) && !m_sampleCount)
			;
		return true;
	}

	void MemoryWatchdog::Stop()
	{
		// m_enabled can be cleared by the thread itself, so joining keys off a flag only Start and Stop touch
		if (!m_started)
			return;
		m_started = false;

		m_threadEvent.Set();
		m_thread.Wait();
		m_enabled = false;

		ReportLeakedGroupCounts();
		SaveTrackTable();
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	u64 MemoryWatchdog::GetGroupAverage(u64 memoryGroupId)
	{
		SCOPED_FUTEX_READ(m_groupLock, lock);
		if (auto findIt = m_groups.find(memoryGroupId); findIt != m_groups.end())
			return findIt->second.average;
		if (auto dbIt = m_groupDb.find(memoryGroupId); dbIt != m_groupDb.end())
			return dbIt->second.average;
		return 0;
	}

	bool MemoryWatchdog::OkToSpawn(u32 runningLocalCount, u64 memoryGroupId, u64 predictedMemoryUsage)
	{
		if (!m_enabled)
			return true;

		SpawnGate gate = LoadSpawnGate();
		if (!memoryGroupId)
			return IsWithinThresholds(gate, runningLocalCount, predictedMemoryUsage);

		// A lock-free bound first, since this runs per candidate under the queue's lock. The test only tightens as the prediction grows, so a yes for the largest group on record is a yes here
		if (IsWithinThresholds(gate, runningLocalCount, Max(predictedMemoryUsage, m_maxGroupAverage.load())))
			return true;

		return IsWithinThresholds(gate, runningLocalCount, Max(predictedMemoryUsage, GetGroupAverage(memoryGroupId)));
	}

	void MemoryWatchdog::SetSpawningDelayed(bool delayed)
	{
		if (m_delaySpawning.exchange(delayed) == delayed)
			return;
		m_hooks.spawningDelayedChanged(delayed);
	}

	MemoryWatchdog::SpawnGate MemoryWatchdog::LoadSpawnGate()
	{
		// Otherwise a burst of spawns between two walks is gated on numbers predating all of them. Only what the estimate has not absorbed counts, or each is charged twice
		u64 liveReserve = m_pendingReserve.load();
		u64 publishedReserve = m_publishedReserve.load();
		u64 pendingReserve = liveReserve - Min(publishedReserve, liveReserve);

		SpawnGate gate;
		gate.commitFloor = pendingReserve + m_estimatedUsage.load();
		gate.physicalFloor = pendingReserve + m_estimatedPhysicalUsage.load();
		gate.waitThreshold = m_waitThreshold.load();
		gate.physicalWaitThreshold = m_physicalWaitThreshold.load();
		gate.inKillCooldown = m_lastKillTime != 0;
		return gate;
	}

	bool MemoryWatchdog::IsWithinThresholds(const SpawnGate& gate, u32 runningLocalCount, u64 predictedMemoryUsage)
	{
		if (!gate.waitThreshold && !gate.physicalWaitThreshold)
			return true;

		// A prediction is memory that has been neither committed nor touched, so it counts against both axes
		bool withinCommit = !gate.waitThreshold || predictedMemoryUsage + gate.commitFloor < gate.waitThreshold;
		bool withinPhysical = !gate.physicalWaitThreshold || predictedMemoryUsage + gate.physicalFloor < gate.physicalWaitThreshold;

		if (withinCommit && withinPhysical && !gate.inKillCooldown)
			return true;

		return !runningLocalCount; // Always let one run so it can finish eventually
	}

	void MemoryWatchdog::ProcessStart(const MemoryAction& action)
	{
		// Not gated on m_enabled, which the thread can clear mid build. ProcessGroupExit has to be able to book out whatever this booked in
		if (!IsWindows || !action.memoryGroupId)
			return;

		u64 reserveDelta = 0;
		bool reserveGrew = false;

		{
			SCOPED_FUTEX(m_groupLock, lock);
			auto insres = m_groups.try_emplace(action.memoryGroupId);
			GroupStats& stats = insres.first->second;
			if (insres.second)
			{
				auto findIt = m_groupDb.find(action.memoryGroupId);
				if (findIt != m_groupDb.end())
				{
					stats.average = findIt->second.average;
					stats.history[0] = stats.average;
					stats.historyCounter = 1;
				}
			}

			// Only a group with no history takes the prediction, or one high guess raises a measured average and persists
			if (!stats.historyCounter && action.predictedMemoryUsage > stats.average)
				stats.average = action.predictedMemoryUsage;

			AtomicMax(m_maxGroupAverage, stats.average);
			++stats.activeProcessCount;

			if (m_settings.estimateMode == MemEstimateMode::Legacy)
			{
				m_estimatedUsage += stats.average;
				return;
			}

			if (!action.pendingReserve)
				return;

			// An unsampled process is not in the commit charge yet, so its whole average is reserved. Written as a difference to stay balanced against a racing release
			u64 prevReserve = action.pendingReserve->exchange(stats.average);
			reserveGrew = stats.average > prevReserve;
			reserveDelta = reserveGrew ? stats.average - prevReserve : prevReserve - stats.average;
		}

		if (reserveGrew)
			m_pendingReserve += reserveDelta;
		else
			m_pendingReserve -= reserveDelta;
	}

	void MemoryWatchdog::ProcessGroupExit(const MemoryAction& action, u64 processPeakMemory)
	{
		if (!IsWindows || !action.memoryGroupId)
			return;

		ReleasePendingReserve(action);

		SCOPED_FUTEX(m_groupLock, lock);
		GroupStats& stats = m_groups[action.memoryGroupId];

		UBA_ASSERT(stats.activeProcessCount);
		--stats.activeProcessCount;

		// A process that never reported memory is not a measurement of zero
		if (processPeakMemory)
		{
			u64& peakMemory = stats.history[stats.historyCounter % sizeof_array(stats.history)];
			peakMemory = processPeakMemory;
			++stats.historyCounter;

			u32 count = Min(u32(sizeof_array(stats.history)), stats.historyCounter);
			u64 average = 0;
			for (u32 i=0;i!=count;++i)
				average += stats.history[i];
			stats.average = average / count;
			AtomicMax(m_maxGroupAverage, stats.average);
		}

		if (m_settings.estimateMode == MemEstimateMode::Legacy)
			m_estimatedUsage -= stats.average;
	}

	void MemoryWatchdog::ReleasePendingReserve(const MemoryAction& action)
	{
		if (action.pendingReserve)
			ReleaseMemReserve(*action.pendingReserve, m_pendingReserve);
	}

	void MemoryWatchdog::TrackProcess(const MemoryProcessId& id, AtomicU64* peakMemory, const MemoryAction& action, bool isScheduled, void* releaseUserData)
	{
		if (!IsTrackingProcesses() || !id.IsValid())
			return;

		SCOPED_FUTEX(m_processLock, lock);
		if (!m_processes.try_emplace(StringKey(id.pid, id.createTime), TrackedProcess{ peakMemory, action.pendingReserve, releaseUserData, action.memoryGroupId, isScheduled }).second)
			return;

		// Under the lock, since the exit path needs it to find the entry and so cannot release first
		if (releaseUserData)
			m_hooks.retainTrackedProcess(releaseUserData);
	}

	void MemoryWatchdog::UntrackProcess(const MemoryProcessId& id)
	{
		// Not gated on m_enabled, which the thread can clear mid build. Whatever was retained has to be released either way
		if (!id.IsValid())
			return;

		void* releaseUserData = nullptr;
		{
			SCOPED_FUTEX(m_processLock, lock);
			auto findIt = m_processes.find(StringKey(id.pid, id.createTime));
			if (findIt == m_processes.end())
				return;
			releaseUserData = findIt->second.releaseUserData;
			m_processes.erase(findIt);
		}

		if (releaseUserData)
			m_hooks.releaseTrackedProcess(releaseUserData);
	}

	void MemoryWatchdog::SetProcessAction(const MemoryProcessId& id, const MemoryAction& action)
	{
		if (!IsTrackingProcesses() || !id.IsValid())
			return;

		SCOPED_FUTEX(m_processLock, lock);
		auto findIt = m_processes.find(StringKey(id.pid, id.createTime));
		if (findIt == m_processes.end())
			return;
		findIt->second.memoryGroupId = action.memoryGroupId;
		findIt->second.pendingReserve = action.pendingReserve;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void MemoryWatchdog::SnapshotGroups(Vector<MemTickGroup>& outGroups, UnorderedMap<u64, u64>& outAverages, Vector<GroupTraceRow>& outTraceRows)
	{
		outGroups.clear();
		outAverages.clear();
		outTraceRows.clear();

		SCOPED_FUTEX(m_groupLock, lock);
		outGroups.reserve(m_groups.size());
		for (auto& kv : m_groups)
		{
			GroupStats& stats = kv.second;
			outGroups.push_back(MemTickGroup{ stats.average, stats.activeProcessCount });

			if (stats.activeProcessCount) // Only a group with something running can be looked up by the walk
				outAverages.try_emplace(kv.first, stats.average);

			// A row per group is unusable at thousands of them, so level 3 emits one line per tick instead
			if (m_settings.tracingLevel == 2)
				outTraceRows.push_back({ kv.first, stats.average });
		}
	}

	void MemoryWatchdog::SampleProcesses(Vector<MemTickProcess>& outProcesses, const UnorderedMap<u64, u64>& groupAverages, u8* snapshot, u64& outTrackedMemory, u64& outUntrackedMemory, u32& outProcessCount)
	{
		outProcesses.clear();
		outTrackedMemory = 0;
		outUntrackedMemory = 0;

		#if PLATFORM_WINDOWS
		u8* it = snapshot;
		ULONG nextEntryOffset = *(ULONG*)it;

		SCOPED_FUTEX(m_processLock, lock);
		outProcessCount = u32(m_processes.size());

		while (nextEntryOffset)
		{
			u64 createTime = *(u64*)(it + CreateTimeOffset);
			u32 pid = *(u32*)(it + PidOffset);
			auto procIt = m_processes.find(StringKey(pid, createTime));
			if (procIt != m_processes.end())
			{
				TrackedProcess& rec = procIt->second;
				u64 procMem = *(u64*)(it + PagefileUsageOffset);
				if (rec.isScheduled && !rec.memoryGroupId)
					outUntrackedMemory += procMem;
				if (rec.peakMemory)
					AtomicMax(*rec.peakMemory, procMem);
				outTrackedMemory += procMem;

				// A detoured child has no group of its own, and giving it one would count its parent group's average twice
				if (rec.isScheduled && rec.memoryGroupId && rec.pendingReserve)
				{
					auto averageIt = groupAverages.find(rec.memoryGroupId);
					outProcesses.push_back(MemTickProcess{ averageIt != groupAverages.end() ? averageIt->second : 0, procMem });
					ReleaseMemReserve(*rec.pendingReserve, m_pendingReserve);
				}
			}

			nextEntryOffset = *(ULONG*)it;
			it += nextEntryOffset;
		}
		#else
		(void)snapshot;
		(void)groupAverages;
		SCOPED_FUTEX(m_processLock, lock);
		outProcessCount = u32(m_processes.size());
		#endif
	}

	void MemoryWatchdog::PublishTick(const MemTickOutput& tick, u64 pendingReserve)
	{
		// Thresholds before the estimates, or a spawning thread sees a non-zero estimate against a zero threshold and skips the gate
		m_waitThreshold = tick.waitThreshold;
		m_physicalWaitThreshold = tick.physicalWaitThreshold;
		m_estimatedUsage = tick.estimate;
		m_estimatedPhysicalUsage = tick.physicalEstimate;
		m_publishedEstimate = tick.estimate;

		// Published last, so a gate that reads it before the estimate lands only ever over-counts
		m_publishedReserve = pendingReserve;
	}

	void MemoryWatchdog::ReportLeakedGroupCounts()
	{
		// Every process has finished, so a count still held was booked in and never out
		u64 leakedGroups = 0;
		u64 leakedCount = 0;
		SCOPED_FUTEX(m_groupLock, lock);
		for (auto& kv : m_groups)
		{
			if (!kv.second.activeProcessCount)
				continue;
			++leakedGroups;
			leakedCount += kv.second.activeProcessCount;
		}

		m_leakedProcessCounts = leakedCount;

		if (leakedGroups)
			m_logger.Warning(TC("%llu memory group(s) still held %llu process count(s) at shutdown. The memory estimate was too high by their averages for the rest of the build"), leakedGroups, leakedCount);

		// A tracked process outliving every exit means its retained reference was never given back
		SCOPED_FUTEX(m_processLock, processLock);
		if (!m_processes.empty())
			m_logger.Warning(TC("%llu process(es) were still tracked at shutdown, leaking one reference each"), u64(m_processes.size()));
	}

	void MemoryWatchdog::LoadTrackTable(const tchar* rootDir)
	{
		if (!IsWindows)
			return;

		StringBuffer<> fileName;
		fileName.Append(rootDir).Append("memgroups");
		m_trackTablePath = fileName.data;

		FileAccessor file(m_logger, fileName.data);
		if (!file.OpenMemoryRead(0, false) || !file.GetSize())
			return;

		Vector<MemGroupRecord> records;
		u32 fileBuildIndex = 0;
		if (!ParseMemTrackTable(records, fileBuildIndex, file.GetData(), file.GetSize()))
			return;

		m_buildIndex = fileBuildIndex + 1;

		u64 maxAverage = 0;
		for (const MemGroupRecord& record : records)
		{
			m_groupDb[record.key] = GroupEntry{ record.average, record.lastUsedBuildIndex };
			maxAverage = Max(maxAverage, record.average);
		}

		// Groups not yet seen this build still answer from the file, so the bound covers those too
		m_maxGroupAverage = maxAverage;
	}

	void MemoryWatchdog::SaveTrackTable()
	{
		if (m_trackTablePath.empty())
			return;

		for (auto& kv : m_groups)
			m_groupDb[kv.first] = GroupEntry{ kv.second.average, m_buildIndex };

		Vector<MemGroupRecord> records;
		records.reserve(m_groupDb.size());
		for (auto& kv : m_groupDb)
			records.push_back(MemGroupRecord{ kv.first, kv.second.average, kv.second.lastUsedBuildIndex });

		PruneMemTrackRecords(records, m_buildIndex, m_settings.groupPruneBuilds, m_settings.groupMaxEntries);

		FileAccessor file(m_logger, m_trackTablePath.c_str());
		u64 fileSize = GetMemTrackTableWriteSize(records.size());
		if (!file.CreateMemoryWrite(false, DefaultAttributes(), fileSize))
			return;

		WriteMemTrackTable(file.GetData(), fileSize, m_buildIndex, records);
		file.Close();
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void MemoryWatchdog::ThreadLoop()
	{
		u64 memAvail;
		u64 memTotal;
		MemoryInfo memInfo;
		if (!GetMemoryInfo(m_logger, memAvail, memTotal) || !GetMemoryInfo2(m_logger, memInfo))
		{
			m_enabled = false;
			m_logger.Warning(TC("GetMemoryInfo failed. Memory tracking disabled."));
			m_sampleCount = 1; // Nothing else will raise it, and Start is waiting
			m_hooks.wakeScheduler();
			return;
		}

		if (m_settings.tracingLevel >= 1)
		{
			m_trace.StatusUpdate(TraceStartRow, 1, TCV("MemTot"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+1, 1, TCV("MemTot Est"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow, 10, TCV("MemProc"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+1, 10, TCV("MemProc Est"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+2, 1, TCV("MemBaseline"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+3, 1, TCV("MemUntrack"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+4, 1, TCV("MemStartWait"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+5, 1, TCV("MemStartKill"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+6, 1, TCV("PagefileRead"), LogEntryType_Info);
			m_trace.StatusUpdate(TraceStartRow+7, 1, TCV("PagefileWrite"), LogEntryType_Info);
		}

		Vector<u8> queryBuffer(1024 * 1024);
		Vector<MemTickGroup> tickGroups;
		Vector<MemTickProcess> tickProcesses;
		UnorderedMap<u64, u64> groupAverages; // Copied so the process walk needs no second lock
		Vector<GroupTraceRow> groupTraceRows;
		UnorderedMap<u64, u32> groupToTraceIndex;
		StringBuffer<> str;

		#if PLATFORM_WINDOWS
		UBA_SYSTEM_PERFORMANCE_INFORMATION prevPerfInfo = {};
		bool firstPerfInfo = true;
		#endif

		u8 startWaitPercent = m_settings.startWaitPercent;
		#if PLATFORM_WINDOWS
		// Stops the ratchet dropping the threshold below physical memory, which only means anything while the percent applies to the commit limit
		u8 startWaitPercentMin = m_settings.thresholdMode != MemThresholdMode::Legacy ? 1 : u8(double(memInfo.physicalTotal)/double(memTotal) * 100.0f);
		#endif
		u64 lastPageFileWriteTimeMs = 0;
		u32 timeoutMs = 0;

		while (!m_threadEvent.IsSet(timeoutMs))
		{
			// A stalled tick idles every local slot for its duration, so throttled spawning ticks faster
			timeoutMs = m_delaySpawning ? m_settings.sampleIntervalBusyMs : m_settings.sampleIntervalMs;

			if (!m_enabled)
				continue;

			GetMemoryInfo(m_logger, memAvail, memTotal);
			GetMemoryInfo2(m_logger, memInfo);

			SnapshotGroups(tickGroups, groupAverages, groupTraceRows);

			for (auto& row : groupTraceRows)
			{
				constexpr u32 colIndex = 25;
				auto res = groupToTraceIndex.try_emplace(row.key, 0u);
				u32& index = res.first->second;
				if (res.second)
				{
					index = TraceStartRow + u32(groupToTraceIndex.size() - 1);
					str.Clear().AppendValue(row.key);
					m_trace.StatusUpdate(index, colIndex, str, LogEntryType_Info);
				}
				str.Clear().Append(BytesToText(row.average).str);
				m_trace.StatusUpdate(index, colIndex + 5, str, LogEntryType_Info);
			}

			#if PLATFORM_WINDOWS
			ULONG returnedSize;
			bool snapshotOk = false;
			while (true)
			{
				NTSTATUS res = NtQuerySystemInformation(SystemProcessInformation, queryBuffer.data(), (u32)queryBuffer.size(), &returnedSize);
				if (res == STATUS_SUCCESS)
				{
					snapshotOk = true;
					break;
				}
				if (res == STATUS_INFO_LENGTH_MISMATCH)
				{
					queryBuffer.resize(returnedSize + (10*PagefileUsageOffset));
					continue;
				}
				m_logger.Warning(TC("NtQuerySystemInformation failed. Memory tracking disabled."));
				break;
			}

			if (snapshotOk && *(ULONG*)queryBuffer.data() < PagefileUsageOffset + 8)
			{
				m_logger.Warning(TC("NtQuerySystemInformation does not contain PageFileUsage. Memory tracking disabled."));
				snapshotOk = false;
			}

			if (!snapshotOk)
			{
				m_enabled = false;
				m_sampleCount = 1; // Nothing else will raise it, and Start is waiting
				m_hooks.wakeScheduler();
				return;
			}
			#endif

			u64 trackedProcessMemory = 0;
			u64 untrackedMemory = 0;
			u32 activeProcessCount = 0;
			SampleProcesses(tickProcesses, groupAverages, queryBuffer.data(), trackedProcessMemory, untrackedMemory, activeProcessCount);

			u64 memUsed = memTotal - memAvail;
			u64 memPhysicalUsed = memInfo.physicalTotal - Min(memInfo.physicalAvailable, memInfo.physicalTotal);

			// Before the first tick this would read the whole idle commit charge as overshoot and reserve it
			if (m_sampleCount)
			{
				m_commitOvershoot = UpdateMemOvershoot(m_commitOvershoot, memUsed, m_publishedEstimate);
				m_physicalOvershoot = UpdateMemOvershoot(m_physicalOvershoot, memPhysicalUsed, m_estimatedPhysicalUsage);
			}

			MemTickInput tickInput;
			tickInput.memTotal = memTotal;
			tickInput.memUsed = memUsed;
			tickInput.physicalTotal = memInfo.physicalTotal;
			tickInput.physicalUsed = memPhysicalUsed;
			tickInput.commitLimit = memInfo.commitLimit;
			tickInput.trackedProcessMemory = trackedProcessMemory;
			tickInput.untrackedMemory = untrackedMemory;
			// Read after the walk released what it had samples for, so only the unseen remains
			tickInput.pendingReserve = m_pendingReserve;
			tickInput.groups = &tickGroups;
			tickInput.processes = &tickProcesses;
			tickInput.headroomScale = m_settings.headroomScale;
			tickInput.startWaitPercent = startWaitPercent;
			tickInput.startKillPercent = m_settings.startKillPercent;
			tickInput.commitWaitPercent = m_settings.commitWaitPercent;
			tickInput.commitKillPercent = m_settings.commitKillPercent;
			tickInput.commitWaitReserve = m_settings.commitWaitReserve;
			tickInput.commitKillReserve = m_settings.commitKillReserve;
			tickInput.physicalWaitReserve = m_settings.physicalWaitReserve;
			tickInput.physicalKillReserve = m_settings.physicalKillReserve;
			tickInput.commitOvershoot = m_commitOvershoot;
			tickInput.physicalOvershoot = m_physicalOvershoot;

			MemTickOutput tick = ComputeMemTick(tickInput, m_settings.estimateMode, m_settings.thresholdMode);
			PublishTick(tick, tickInput.pendingReserve);

			// Incremented after the estimate is published, so Start's wait guarantees a usable one
			u64 tickIndex = ++m_sampleCount;

			if (m_settings.tracingLevel >= 1)
			{
				m_trace.StatusUpdate(TraceStartRow, 6, BytesToText(memUsed), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+1, 6, BytesToText(tick.estimate), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow, 15, BytesToText(trackedProcessMemory), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+1, 15, BytesToText(tick.estimatedProcessMemory), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+2, 6, BytesToText(tick.baseline), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+3, 6, BytesToText(untrackedMemory), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+4, 6, BytesToText(tick.waitThreshold), LogEntryType_Info);
				m_trace.StatusUpdate(TraceStartRow+5, 6, BytesToText(tick.killThreshold), LogEntryType_Info);
			}

			if (m_settings.tracingLevel >= 3)
			{
				if (tickIndex == 1)
					m_logger.Info(TC("UbaMemHeader,tick,memTotal,memAvail,memUsed,estimate,trackedProcessMemory,untracked,waitThreshold,activeCount,delaySpawning,groupCount,killThreshold,physicalTotal,commitLimit,commitCharge,physicalUsed,physicalEstimate,physicalWaitThreshold,physicalKillThreshold"));
				m_logger.Info(TC("UbaMem,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%u,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu"), tickIndex, memTotal, memAvail, memUsed, tick.estimate, trackedProcessMemory, untrackedMemory, tick.waitThreshold, activeProcessCount, u32(m_delaySpawning.load()), u32(tickGroups.size()), tick.killThreshold, memInfo.physicalTotal, memInfo.commitLimit, memInfo.commitCharge, memPhysicalUsed, tick.physicalEstimate, tick.physicalWaitThreshold, tick.physicalKillThreshold);
			}

			if (tick.killThreshold || tick.physicalKillThreshold)
			{
				if (m_lastKillTime && m_lastKillTime + MsToTime(KillCooldownMs) < GetTime())
				{
					m_lastKillTime = 0;
					m_hooks.wakeScheduler();
				}

				while ((tick.killThreshold && memUsed > tick.killThreshold) || (tick.physicalKillThreshold && memPhysicalUsed > tick.physicalKillThreshold))
				{
					if (m_hooks.getRunningLocalCount() <= 1)
						break;
					m_lastKillTime = GetTime();

					str.Clear().Appendf(TC("Low on memory (commit %s/%s, physical %s/%s). Kill thresholds are %s and %s"), BytesToText(memUsed).str, BytesToText(memTotal).str, BytesToText(memPhysicalUsed).str, BytesToText(memInfo.physicalTotal).str, BytesToText(tick.killThreshold).str, BytesToText(tick.physicalKillThreshold).str);
					m_hooks.killNewestProcess(str);

					if (!GetMemoryInfo(m_logger, memAvail, memTotal) || !GetMemoryInfo2(m_logger, memInfo))
						break;
					memUsed = memTotal - memAvail;
					memPhysicalUsed = memInfo.physicalTotal - Min(memInfo.physicalAvailable, memInfo.physicalTotal);
				}
			}

			#if PLATFORM_WINDOWS
			if (m_settings.pagefileActivityThreshold)
			{
				// Sized for the full struct the kernel writes, which continues well past the fields declared above, and aligned for the overlay that reads them
				alignas(UBA_SYSTEM_PERFORMANCE_INFORMATION) u8 perfInfoBuffer[sizeof(SYSTEM_PERFORMANCE_INFORMATION)] = {};
				auto& currPerfInfo = *(UBA_SYSTEM_PERFORMANCE_INFORMATION*)perfInfoBuffer;
				if (NtQuerySystemInformation(SystemPerformanceInformation, perfInfoBuffer, sizeof(perfInfoBuffer), NULL) == STATUS_SUCCESS)
				{
					if (!firstPerfInfo)
					{
						ULONG reads = currPerfInfo.PagesRead - prevPerfInfo.PagesRead;
						ULONG writes = currPerfInfo.PagefilePagesWritten - prevPerfInfo.PagefilePagesWritten;

						if (m_settings.tracingLevel >= 1)
						{
							m_trace.StatusUpdate(TraceStartRow+6, 6, CountToText(reads), LogEntryType_Info);
							m_trace.StatusUpdate(TraceStartRow+7, 6, CountToText(writes), LogEntryType_Info);
						}

						if (memUsed > memInfo.physicalTotal && activeProcessCount > 6 && writes > m_settings.pagefileActivityThreshold)
						{
							// Snapping the percent to where usage is right now only works against the base that percent is measured on
							startWaitPercent = m_settings.thresholdMode != MemThresholdMode::Legacy ? u8(double(memPhysicalUsed)/double(memInfo.physicalTotal) * 100.0f) : u8(double(memUsed)/double(memTotal) * 100.0f);
							str.Clear().Appendf(TC("Pagefile activity high (%lu writes). MemUsed %s, MemPhys %s, MemTot %s"), writes, BytesToText(memUsed).str, BytesToText(memInfo.physicalTotal).str, BytesToText(memTotal).str);
							m_hooks.killNewestProcess(str);
							lastPageFileWriteTimeMs = TimeToMs(GetTime());
						}
						else if (writes > 0)
						{
							if (startWaitPercent > startWaitPercentMin)
								--startWaitPercent;
							lastPageFileWriteTimeMs = TimeToMs(GetTime());
						}
						else if (TimeToMs(GetTime()) - lastPageFileWriteTimeMs > 5*1000)
						{
							if (startWaitPercent < m_settings.startWaitPercent)
								++startWaitPercent;
						}
					}

					// Only a sample that arrived can be a baseline. Advancing these on a failed query makes the next delta the whole counter since boot
					firstPerfInfo = false;
					prevPerfInfo = currPerfInfo;
				}
			}
			#endif
		}
	}
}
