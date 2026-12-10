// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaScheduler.h"
#include "UbaApplicationRules.h"
#include "UbaCacheClient.h"
#include "UbaConfig.h"
#include "UbaEnvironment.h"
#include "UbaFileAccessor.h"
#include "UbaNetworkMessage.h"
#include "UbaProcess.h"
#include "UbaProcessStartInfoHolder.h"
#include "UbaRootPaths.h"
#include "UbaSessionServer.h"
#include "UbaStringBuffer.h"

#if PLATFORM_WINDOWS
#include <winternl.h>
#endif

#define UBA_SCHEDULER_PROCESS_QUEUES \
			UBA_SCHEDULER_PROCESS_QUEUE(TestCache) \
			UBA_SCHEDULER_PROCESS_QUEUE(DownloadCache) \
			UBA_SCHEDULER_PROCESS_QUEUE(CompleteFromCache) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunLocal) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunRemote) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunCrossArchitecture) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunCrossPlatform) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunCrossArchAndPlatform) \
			UBA_SCHEDULER_PROCESS_QUEUE(RunHostExcluded) \
			UBA_SCHEDULER_PROCESS_QUEUE(Skip) \

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	static inline void AtomicStatsAdd(u32& field, int delta)
	{
		std::atomic_ref<u32>(field).fetch_add(u32(delta), std::memory_order_relaxed);
	}
	static inline void AtomicStatsAdd(float& field, float delta)
	{
		if (delta == 0.0f)
			return;
		std::atomic_ref<float> ref(field);
		float expected = ref.load(std::memory_order_relaxed);
		while (!ref.compare_exchange_weak(expected, expected + delta, std::memory_order_relaxed, std::memory_order_relaxed))
			;
	}
	static inline u32   AtomicStatsLoad(const u32& field)   { return std::atomic_ref<u32>(const_cast<u32&>(field)).load(std::memory_order_relaxed); }
	static inline float AtomicStatsLoad(const float& field) { return std::atomic_ref<float>(const_cast<float&>(field)).load(std::memory_order_relaxed); }

	#if PLATFORM_WINDOWS
	#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct Scheduler::CacheFetchInfo : CacheClient::FetchContext
	{
		CacheFetchInfo(const ProcessStartInfo& i, Session& s, RootsHandle rh, MessagePriority mp) : CacheClient::FetchContext(i, s, rh, mp) {}
		CacheResult result;
		CacheClient* client;
		u64 speculativeOutputId = 0;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct Scheduler::ProcessStartInfo2 : ProcessStartInfoHolder
	{
		ProcessStartInfo2(const ProcessStartInfo& si, const u8* ki, u32 kic, const u8* ko, u32 koc)
		:	ProcessStartInfoHolder(si)
		, knownInputs(ki)
		, knownOutputs(ko)
		, knownInputsCount(kic)
		, knownOutputsCount(koc)
		{
		}

		~ProcessStartInfo2() { delete[] knownInputs; delete[] knownOutputs; }

		CacheFetchInfo* cacheInfo = nullptr;

		u64 predictedMemoryUsage = 0;
		const u8* knownInputs;
		const u8* knownOutputs;
		u32 knownInputsCount;
		u32 knownOutputsCount;
		float weight = 1.0f;
		u32 cacheBucketId = 0; // Zero means this process will not check cache
		u64 memoryGroupId = 0; // Zero means no memory group so this process will not be taken into account in memory allocations
		Atomic<u64> pendingReserve = 0; // Measured mode. Taken at spawn, given back once the watchdog has its own sample or the process is gone
		bool skipAsSuccessWhenScheduled = false;
		bool hasUpdatedPredictedMemoryUsage = false;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class SkippedProcess : public Process
	{
	public:
		SkippedProcess(const ProcessStartInfo& i, u32 exitCode) : m_startInfo(i), m_exitCode(exitCode) {}
		virtual u32 GetExitCode() override { return m_exitCode; }
		virtual bool HasExited() override { return true; }
		virtual bool WaitForExit(u32 millisecondsTimeout) override{ return true; }
		virtual const ProcessStartInfo& GetStartInfo() const override { return m_startInfo; }
		virtual const Vector<ProcessLogLine>& GetLogLines() const override { static Vector<ProcessLogLine> v{ProcessLogLine{TC("Skipped"), LogEntryType_Warning}}; return v; }
		virtual const Vector<u8>& GetTrackedInputs() const override { static Vector<u8> v; return v;}
		virtual const Vector<u8>& GetTrackedOutputs() const override { static Vector<u8> v; return v;}
		virtual u64 GetTotalWallTime() const override { return 0; }
		virtual bool IsRemote() const override { return false; }
		virtual ProcessExecutionType GetExecutionType() const override { return ProcessExecutionType_Skipped; }
		ProcessStartInfoHolder m_startInfo;
		u32 m_exitCode;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class CachedProcess : public Process
	{
	public:
		CachedProcess(const ProcessStartInfo& i) : startInfo(i) {}
		virtual u32 GetExitCode() override { return 0; }
		virtual bool HasExited() override { return true; }
		virtual bool WaitForExit(u32 millisecondsTimeout) override{ return true; }
		virtual const ProcessStartInfo& GetStartInfo() const override { return startInfo; }
		virtual const Vector<ProcessLogLine>& GetLogLines() const override { return logLines; }
		virtual const Vector<u8>& GetTrackedInputs() const override { static Vector<u8> v; return v;}
		virtual const Vector<u8>& GetTrackedOutputs() const override { static Vector<u8> v; return v;}
		virtual bool IsRemote() const override { return false; }
		virtual ProcessExecutionType GetExecutionType() const override { return ProcessExecutionType_FromCache; }
		ProcessStartInfoHolder startInfo;
		Vector<ProcessLogLine> logLines;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void SchedulerCreateInfo::Apply(const Config& config)
	{
		if (const ConfigTable* table = config.GetTable(TC("Scheduler")))
		{
			table->GetValueAsBool(enableProcessReuse, TC("EnableProcessReuse"));
			table->GetValueAsBool(forceRemote, TC("ForceRemote"));
			table->GetValueAsBool(forceNative, TC("ForceNative"));
			table->GetValueAsU32(maxLocalProcessors, TC("MaxLocalProcessors"));
			table->GetValueAsU32(maxParallelCacheQueries, TC("MaxParallelCacheQueries"));
			table->GetValueAsBool(useThreadToExitRemoteProcess, TC("UseThreadToExitRemoteProcess"));
			table->GetValueAsU32(maxRacingPercent, TC("MaxRacingPercent"));

			table->GetValueAsBool(memWatchdog, TC("MemTrack")); // Legacy

			table->GetValueAsBool(memWatchdog, TC("MemWatchdog"));

			table->GetValueAsBool(writeTrackedInputs, TC("WriteTrackedInputs"));
			table->GetValueAsBool(deferRemoteCapableProcesses, TC("DeferRemoteCapableProcesses"));
			table->GetValueAsBool(enableSpeculativeCacheTest, TC("EnableSpeculativeCacheTest"));
			table->GetValueAsBool(traceDetails, TC("TraceDetails"));
			table->GetValueAsBool(leakMemoryAtShutdown, TC("LeakMemoryAtShutdown"));

			table->GetValueAsU32(memQueueScanDepth, TC("MemQueueScanDepth"));
			table->GetValueAsU32(memQueueMaxSkips, TC("MemQueueMaxSkips"));

			ApplyMemoryWatchdogConfig(memWatchdogInfo, *table, session.GetLogger());
		}
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct Scheduler::ProcessLink
	{
		ProcessLink* next;
		u32 entryIndex;

		static void DeleteAll(ProcessLink* first)
		{
			ProcessLink* it = first;
			while (it)
			{
				ProcessLink* next = it->next;
				delete it;
				it = next;
			}
		}

		template<typename Func>
		static void Traverse(ProcessLink* first, const Func& func)
		{
			for (ProcessLink* it = first; it; it = it->next)
				func(it->entryIndex);
		}
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	Scheduler::Scheduler(const SchedulerCreateInfo& info)
	:	m_session(info.session)
	,	m_maxLocalProcessors(info.maxLocalProcessors != ~0u ? info.maxLocalProcessors : GetLogicalProcessorCount())
	,	m_maxRacingWeight(float(info.maxRacingPercent)*float(m_maxLocalProcessors)/100.0f)
	,	m_maxParallelCacheQueries(Max(info.maxParallelCacheQueries, 4u))
	,	m_updateThreadWakeup(EventResetType_Auto)
	,	m_enableProcessReuse(info.enableProcessReuse)
	,	m_forceRemote(info.forceRemote)
	,	m_forceNative(info.forceNative)
	,	m_useThreadToExitRemoteProcess(info.useThreadToExitRemoteProcess)
	,	m_writeTrackedInputs(info.writeTrackedInputs)
	,	m_deferRemoteCapableProcesses(info.deferRemoteCapableProcesses)
	,	m_enableSpeculativeCacheTest(info.enableSpeculativeCacheTest)
	,	m_leakMemoryAtShutdown(info.leakMemoryAtShutdown)
	,	m_traceDetails(info.traceDetails)
	,	m_processConfigs(info.processConfigs)
	,	m_writeToCache(info.writeToCache && info.cacheClientCount)
	,	m_memoryWatchdog(info.session.GetLogger(), info.session.GetTrace())
	{
		m_cacheClients.insert(m_cacheClients.end(), info.cacheClients, info.cacheClients + info.cacheClientCount);
		m_session.RegisterGetNextProcess([this](Process& process, NextProcessInfo& outNextProcess, u32 prevExitCode, BinaryReader& prevStats, u32 timeoutMs, bool& outShouldExit)
			{
				if (HandleGetNextProcess(process, outNextProcess, prevExitCode, prevStats, timeoutMs))
					return true;
				outShouldExit = m_cancelled;
				return false;
			});

		m_memQueueScanDepth = Max(info.memQueueScanDepth, 1u);
		m_memQueueMaxSkips = info.memQueueMaxSkips;

		#if PLATFORM_LINUX // Only implemented for normal windows for now
		constexpr bool supportsMemoryWatchdog = false;
		#else
		bool supportsMemoryWatchdog = !IsRunningWine();
		#endif
		if (info.memWatchdog && supportsMemoryWatchdog)
		{
			m_memoryWatchdogInfo = info.memWatchdogInfo;
			m_useMemoryWatchdog = true;
		}

		if (m_writeTrackedInputs)
			DirectoryCache().CreateDirectory(m_session.GetLogger(), StringBuffer<>(m_session.GetSessionDir()).Append(TCV("inputs")).data);

		m_session.SetOuterScheduler(this);

		if (m_maxRacingWeight != 0)
		{
			if (!m_session.AllowKeepFilesInMemory())
			{
				m_maxRacingWeight = 0;
				m_session.GetLogger().Warning(TC("Session has keepFilesInMemoryDisabled. Racing will not work and has been disabled"));
			}
			if (m_forceRemote) // We don't want to race if we are also forcing remote
				m_maxRacingWeight = 0;
		}
	}

	Scheduler::~Scheduler()
	{
		Stop();
		for (auto rt : m_rootPaths)
			delete rt;
	}

	void Scheduler::Start()
	{
		m_session.SetRemoteProcessReturnedEvent([this](Process& process) { ProcessReturned(process, false); });
		m_session.SetRemoteProcessSlotAvailableEvent([this](OperatingSystem os, ProcessorArchitecture arch) { RemoteSlotAvailable(os, arch); });

		if (!m_cacheClients.empty())
			m_cacheWorkManager = new WorkManagerImpl(m_maxParallelCacheQueries, TC("UbaSchedCach"));

		if (m_useMemoryWatchdog)
		{
			MemoryWatchdogHooks hooks;
			hooks.killNewestProcess = [this](const StringView& reason) { KillNewestLocalProcess(reason); };
			hooks.getRunningLocalCount = [this]() { return AtomicStatsLoad(m_stats.runningLocalCount); };
			hooks.wakeScheduler = [this]() { m_updateThreadWakeup.Set(); };
			hooks.spawningDelayedChanged = [this](bool delayed) { m_session.GetTrace().SchedulerUpdate(delayed); };
			hooks.retainTrackedProcess = [](void* userData) { ++((ExitProcessInfo*)userData)->refCount; };
			hooks.releaseTrackedProcess = [](void* userData) { auto ep = (ExitProcessInfo*)userData; UBA_ASSERT(ep->refCount); if (!--ep->refCount) delete ep; };

			m_session.SetNativeProcessCreatedFunc([this](ProcessImpl& process) { NativeProcessCreated(process); });
			m_memoryWatchdog.Start(m_memoryWatchdogInfo, hooks, m_session.GetRootDir());
		}

		if (m_maxRacingWeight != 0)
		{
			m_racingThreadEvent.Create(EventResetType_Manual);
			m_racingThread.Start([this]() { ThreadRacingCheckLoop(); return 0; }, TC("UbaSchedRacing"));
		}

		m_loop = true;
		m_updateThread.Start([this]() { ThreadLoop(); return 0; }, TC("UbaSchedLoop"));
	}

	void Scheduler::Stop()
	{
		m_loop = false;
		m_cancelled = true;
		WakeIdleReuseProcesses();

		m_updateThreadWakeup.Set();
		m_updateThread.Wait();
		if (m_cacheWorkManager)
		{
			m_cacheWorkManager->FlushWork(60*1000);
			delete m_cacheWorkManager;
			m_cacheWorkManager = nullptr;
		}
		m_session.WaitOnAllTasks();
		SkipAllQueued();

		if (m_session.GetRemoteTraceEnabled())
		{
			m_session.DisableRemoteExecution();
			m_session.WaitOnAllClients();
		}

		m_session.SetRemoteProcessReturnedEvent({});
		m_session.SetRemoteProcessSlotAvailableEvent({});

		if (m_maxRacingWeight != 0)
		{
			m_racingThreadEvent.Set();
			m_racingThread.Wait();
		}

		if (m_useMemoryWatchdog)
		{
			m_session.SetNativeProcessCreatedFunc({});
			m_memoryWatchdog.Stop();
			if (m_memoryWatchdogInfo.tracingLevel && (m_memQueueOvertakes || m_memQueueHeadWaits))
				m_session.GetLogger().Info(TC("Queue scan: %llu overtake(s), deepest %llu, %llu wait(s) for the head"), m_memQueueOvertakes.load(), m_memQueueMaxSkipsSeen.load(), m_memQueueHeadWaits.load());
		}

		{
			SCOPED_FUTEX(m_processEntriesLock, lock);
			for (auto& entry : m_processEntries)
			{
				UBA_ASSERTF(entry.runStatus > RunStatus_Running, TC("Found process in queue/running state when stopping scheduler. (%u)"), u32(entry.runStatus));
				if (!m_leakMemoryAtShutdown)
				{
					ProcessLink::DeleteAll(entry.firstDependent);
					delete entry.info;
				}
			}
			m_processEntries.clear();
			m_session.SetOuterScheduler(nullptr);
		}
	}

	void Scheduler::Cancel()
	{
		m_cancelled = true;
		m_enableProcessReuse = false;
		WakeIdleReuseProcesses();
		SkipAllQueued();
		m_session.CancelAllProcesses();
	}

	Scheduler::ProcessEntry Scheduler::CreateProcessEntry(const EnqueueProcessInfo& info)
	{
		u8* ki = nullptr;
		if (info.knownInputsCount)
		{
			ki = new u8[info.knownInputsBytes];
			memcpy(ki, info.knownInputs, info.knownInputsBytes);
		}
		u8* ko = nullptr;
		if (info.knownOutputsCount)
		{
			ko = new u8[info.knownOutputsBytes];
			memcpy(ko, info.knownOutputs, info.knownOutputsBytes);
		}

		auto info2 = new ProcessStartInfo2(info.info, ki, info.knownInputsCount, ko, info.knownOutputsCount);
		info2->Expand();
		info2->weight = info.weight;
		info2->cacheBucketId = info.cacheBucketId;
		info2->memoryGroupId = info.memoryGroupId;
		info2->skipAsSuccessWhenScheduled = info.skipAsSuccessWhenScheduled;
		info2->predictedMemoryUsage = info.predictedMemoryUsage;

		const ApplicationRules* rules = m_session.GetRules(*info2);
		info2->rules = rules;

		bool useCache = info.cacheBucketId && !m_cacheClients.empty() && rules->IsCacheable();
		bool canDetour = info.canDetour;
		bool canExecuteRemotely = info.canExecuteRemotely && info.canDetour;
		bool canCrossArchitecture = info.canCrossArchitecture;
		bool canCrossPlatform = info.canCrossPlatform;

		info2->trackInputs |= m_writeTrackedInputs;

		if (m_processConfigs)
		{
			auto name = info2->application;
			if (auto lastSeparator = TStrrchr(name, PathSeparator))
				name = lastSeparator + 1;
			StringBuffer<128> lower(name);
			lower.MakeLower();
			lower.Replace('.', '_');
			if (const ConfigTable* processConfig = m_processConfigs->GetTable(lower.data))
			{
				processConfig->GetValueAsBool(canExecuteRemotely, TC("CanExecuteRemotely"));
				processConfig->GetValueAsBool(canDetour, TC("CanDetour"));
			}
		}

		auto GetCapabilityCategory = [](bool canExecuteRemotely, bool canCrossArchitecture, bool canCrossPlatform) -> Category
		{
			if (!canExecuteRemotely) return Category_Local;
			if (canCrossArchitecture && canCrossPlatform) return Category_RemoteCrossArchAndPlatform;
			if (canCrossArchitecture) return Category_RemoteCrossArch;
			if (canCrossPlatform) return Category_RemoteCrossPlatform;
			return Category_Remote;
		};

		CrossCapabilities crossCapabilities = canExecuteRemotely ? info.crossCapabilities : 0;
		UBA_ASSERTF(!(crossCapabilities & ~AllCrossCapabilities), TC("crossCapabilities 0x%x names an unknown machine kind"), crossCapabilities);

		// The bools are all the older api provides, so they only stand in when there is no set
		if (crossCapabilities)
		{
			// A set, not one bit: on a mac either architecture launches the host's own paths, and both
			// PopFromQueueForHelper and dispatch refuse a helper whose bit is missing
			if (crossCapabilities & HostCrossCapabilities)
				crossCapabilities |= HostCrossCapabilities;
			canCrossArchitecture = HasCrossArchitectureCapability(crossCapabilities);
			canCrossPlatform = HasCrossPlatformCapability(crossCapabilities);
		}

		ProcessEntry entry;
		entry.info = info2;
		entry.firstDependent = nullptr;
		entry.dependencyCount = 0;
		entry.speculativeDependencyCount = 0;
		entry.runStatus = RunStatus_QueuedForRun;
		entry.cacheStatus = useCache ? CacheStatus_QueuedForTest : CacheStatus_Failed;
		entry.statsState = StatsState_None;
		entry.category = GetCapabilityCategory(canExecuteRemotely, canCrossArchitecture, canCrossPlatform);
		entry.crossCapabilities = crossCapabilities;
		entry.canDetour = canDetour;
		entry.shouldSkip = false;
		return entry;
	}

	Scheduler::ProcessQueue& Scheduler::GetReadyToRunQueue(ProcessEntry& entry)
	{
		if (!entry.canDetour || entry.category == Category_Local)
			return m_readyToRunLocal;
		if (entry.crossCapabilities && !(entry.crossCapabilities & HostCrossCapabilities))
			return m_readyToRunHostExcluded;
		switch (entry.category)
		{
		case Category_RemoteCrossArchAndPlatform:
			return m_readyToRunCrossArchAndPlatform;
		case Category_RemoteCrossPlatform:
			return m_readyToRunCrossPlatform;
		case Category_RemoteCrossArch:
			return m_readyToRunCrossArchitecture;
		default:
			return m_readyToRunRemote;
		}
	}

	void Scheduler::AddToQueue(ProcessQueue& queue, u32 entryIndex)
	{
		// A rerun waits its turn afresh, or it reaches the head already out of credit and stops a scan that never overtook it
		m_processEntries[entryIndex].memSkipCount = 0;
		m_processEntries[entryIndex].memHeadWaited = false;

		SCOPED_FUTEX(queue.lock, l);
		UBA_FOR_ASSERT(auto res =) queue.insert(entryIndex);
		UBA_ASSERT(res.second);
	}

	u32 Scheduler::PopFromQueue(ProcessQueue& queue)
	{
		SCOPED_FUTEX(queue.lock, l);
		if (queue.empty())
			return ~0u;
		auto it = queue.begin();
		u32 entryIndex = *it;
		queue.erase(it);
		return entryIndex;
	}

	template<typename AcceptFunc>
	u32 Scheduler::PopFromQueueScanned(ProcessQueue& queue, u32 scanDepth, u32 maxSkips, const AcceptFunc& accept)
	{
		SCOPED_FUTEX(queue.lock, l);
		auto it = queue.begin();
		if (it == queue.end())
			return ~0u;

		u32 headIndex = *it;
		if (accept(m_processEntries[headIndex]))
		{
			queue.erase(it);
			return headIndex;
		}

		// Overtaking the head forever makes the longest action in the build the last one started, which only wall clock notices
		if (m_processEntries[headIndex].memSkipCount >= maxSkips)
		{
			if (!m_processEntries[headIndex].memHeadWaited)
			{
				m_processEntries[headIndex].memHeadWaited = true;
				++m_memQueueHeadWaits;
			}
			return ~0u;
		}

		u32 scanned = 1;
		for (++it; it != queue.end() && scanned != scanDepth; ++it, ++scanned)
		{
			u32 entryIndex = *it;
			if (!accept(m_processEntries[entryIndex]))
				continue;
			u32 skips = ++m_processEntries[headIndex].memSkipCount;
			++m_memQueueOvertakes;
			AtomicMax(m_memQueueMaxSkipsSeen, u64(skips));
			queue.erase(it);
			return entryIndex;
		}
		return ~0u;
	}

	bool Scheduler::IsReachableByHelper(const ProcessEntry& entry) const
	{
		// An older api entry declares nothing, so every kind that asked is a candidate until a pop records it cannot run it
		CrossCapabilities caps = entry.crossCapabilities ? entry.crossCapabilities : AllCrossCapabilities;
		return (caps & m_requestedHelperCaps & ~entry.unrunnableCaps) != 0;
	}

	u32 Scheduler::PopFromQueueForHelper(ProcessQueue& queue, OperatingSystem os, ProcessorArchitecture arch, u64 processReuseKey)
	{
		// Sets without the host's own kind are queued in m_readyToRunHostExcluded, which these helpers never poll, but reuse
		// requests still filter by protocol key.
		if (processReuseKey == 0 && os == HostOperatingSystem && arch == HostProcessorArchitecture)
			return PopFromQueue(queue);

		CrossCapabilities helperBit = MakeCrossCapability(os, arch);

		// Read before any lookup below, so a mapping registered mid-scan is picked up by the next call rather than
		// leaving the misses recorded here permanent
		u64 generation = m_session.GetCrossArchitectureMappingsGeneration();
		if (generation != m_crossArchitectureGeneration)
		{
			for (ProcessEntry& entry : m_processEntries)
				entry.unrunnableCaps = 0;
			m_crossArchitectureGeneration = generation;
		}

		// A universal helper launches the host's own paths, so nothing has to resolve for it whatever the entry declares
		bool needsMapping = !CanRunHostBinaries(os, arch);

		for (u32 searchFrom = 0;;)
		{
			u32 entryIndex = ~0u;
			ProcessStartInfo2* info = nullptr;
			{
				SCOPED_FUTEX(queue.lock, l);
				for (auto it = queue.lower_bound(searchFrom); it != queue.end(); ++it)
				{
					ProcessEntry& entry = m_processEntries[*it];
					if (processReuseKey != 0 && entry.info && entry.info->processReuseKey != processReuseKey)
						continue;

					// Older api entries carry no capabilities, so their queue placement stays authoritative
					CrossCapabilities caps = entry.crossCapabilities;
					if (caps != 0 && (caps & helperBit) == 0)
						continue;
					if ((entry.unrunnableCaps & helperBit) != 0)
						continue;

					entryIndex = *it;
					info = entry.info;
					if (!info || !needsMapping)
					{
						queue.erase(it);
						return entryIndex;
					}
					break;
				}
				if (entryIndex == ~0u)
					return ~0u;
			}

			// Capabilities say an alternative exists, not that this host can point the helper at one. Offering it
			// anyway gets it refused at dispatch and handed straight back into this queue, on every poll.
			// Hits the file system, so it stays outside queue.lock.
			if (m_session.CanHelperRunApplication(info->application, info->workingDir, os, arch))
			{
				SCOPED_FUTEX(queue.lock, l);
				if (queue.erase(entryIndex))
					return entryIndex;
			}
			else
			{
				m_processEntries[entryIndex].unrunnableCaps |= helperBit;
			}

			searchFrom = entryIndex + 1;
		}
	}

	void Scheduler::EraseFromQueue(ProcessQueue& queue, u32 entryIndex)
	{
		SCOPED_FUTEX(queue.lock, l);
		queue.erase(entryIndex);
	}

	void Scheduler::ClearQueue(ProcessQueue& queue)
	{
		SCOPED_FUTEX(queue.lock, l);
		queue.clear();
	}

	u32 Scheduler::GetQueueCount(ProcessQueue& queue)
	{
		SCOPED_FUTEX_READ(queue.lock, l);
		return u32(queue.size());
	}

	void Scheduler::SetupDependents(ProcessEntry& entry, u32 entryIndex, const EnqueueProcessInfo& info)
	{
		// Go through all the processes and see if we have dependencies and if we should just skip this
		u32 dependencyCount = 0;
		u32 speculativeDependencyCount = 0;
		for (const u32* i=info.dependencies, *e=i+info.dependencyCount; i!=e; ++i)
		{
			auto& dependency = m_processEntries[*i];
			if (dependency.runStatus == RunStatus_Success)
				continue;
			if (dependency.runStatus == RunStatus_Failed || dependency.runStatus == RunStatus_Skipped || m_cancelled)
			{
				entry.cacheStatus = CacheStatus_Failed;
				AddToQueue(m_readyToSkip, entryIndex);
				return; // Not counted in stats — will be skipped immediately
			}
			++dependencyCount;
			// Speculative count only includes deps that haven't yet confirmed a cache hit.
			// Deps at QueuedForDownload or beyond already fired UpdateSpeculativeDependentsOnCacheHit.
			if (dependency.cacheStatus < CacheStatus_QueuedForDownload)
				++speculativeDependencyCount;
		}

		float weight = entry.info->weight;

		if (!dependencyCount)
		{
			if (entry.cacheStatus == CacheStatus_QueuedForTest)
			{
				// Cache outcome not yet known — enters pending state until miss confirmed
				TransitionStats(entry, StatsState_Pending, weight);
				AddToQueue(m_readyToTestCache, entryIndex);
			}
			else
			{
				// No cache query — ready immediately
				TransitionStats(entry, StatsState_Ready, weight);
				AddToQueue(GetReadyToRunQueue(entry), entryIndex);
			}
			return;
		}

		// Has unsatisfied deps — process enters the left state
		TransitionStats(entry, StatsState_Pending, weight);
		entry.dependencyCount = dependencyCount;
		entry.speculativeDependencyCount = speculativeDependencyCount;

		for (const u32* i=info.dependencies, *e=i+info.dependencyCount; i!=e; ++i)
		{
			auto& dependency = m_processEntries[*i];
			if (dependency.runStatus > RunStatus_Running)
				continue;
			dependency.firstDependent = new ProcessLink { dependency.firstDependent, entryIndex };
		}

		// If all deps already confirmed cache hits, speculatively test now even though deps are still downloading.
		if (m_enableSpeculativeCacheTest && !speculativeDependencyCount && entry.cacheStatus == CacheStatus_QueuedForTest)
		{
			AddToQueue(m_readyToTestCache, entryIndex);
			entry.cacheStatus = CacheStatus_QueuedForTestSpeculative;
		}
	}

	void Scheduler::UpdateDependents(RunStatus newRunStatus, ProcessLink* firstDependent, bool hadCacheHit)
	{
		bool shouldSkip = newRunStatus == RunStatus_Failed || newRunStatus == RunStatus_Skipped;
		for (ProcessLink* it = firstDependent; it; it = it->next)
		{
			u32 dependentIndex = it->entryIndex;
			bool specHitZero = false;

			SCOPED_FUTEX_READ(m_processEntriesLock, lock);
			auto& dependent = m_processEntries[dependentIndex];

			if (shouldSkip)
				std::atomic_ref<bool>(dependent.shouldSkip).store(true, std::memory_order_release);

			// Speculative count: count may already be 0 (entry had no speculative deps, or
			// they all already completed). CAS-decrement-if-positive avoids underflow.
			if (m_enableSpeculativeCacheTest && !hadCacheHit)
			{
				std::atomic_ref<u32> specRef(dependent.speculativeDependencyCount);
				u32 expected = specRef.load(std::memory_order_relaxed);
				while (expected > 0)
				{
					if (!specRef.compare_exchange_weak(expected, expected - 1, std::memory_order_acq_rel, std::memory_order_relaxed))
						continue;
					if (expected == 1)
						specHitZero = true;
					break;
					// CAS failed; expected updated, retry.
				}
			}

			// Main count: state machine guarantees > 0 here (each dep's setup gave us a slot).
			u32 oldCount = std::atomic_ref<u32>(dependent.dependencyCount).fetch_sub(1, std::memory_order_acq_rel);
			bool mainHitZero = (oldCount == 1);
				
			if (!specHitZero && !mainHitZero)
				continue; // common case: no transition.

			// One or both counters hit zero — do the state transition under READ lock too. Atomicity for
			// THIS dependent is provided by the state-machine guarantee that only one thread brought the
			// counter to zero (the unique handler). Stats are atomic. AddToQueue uses per-queue lock.
			// cacheStatus / runStatus are plain fields, but only this thread will mutate them at this
			// state-machine point — other paths handle different states (Running, Testing, Downloading)
			// and can't be concurrently mutating this dependent.
			bool dependentShouldSkip = std::atomic_ref<bool>(dependent.shouldSkip).load(std::memory_order_acquire);

			if (specHitZero && dependent.cacheStatus == CacheStatus_QueuedForTest && !dependentShouldSkip && !shouldSkip)
			{
				AddToQueue(m_readyToTestCache, dependentIndex);
				dependent.cacheStatus = CacheStatus_QueuedForTestSpeculative;
			}

			if (!mainHitZero)
				continue;

			float weight = dependent.info ? dependent.info->weight : 0.0f;

			if (!shouldSkip && !dependentShouldSkip && newRunStatus == RunStatus_Success)
			{
				switch (dependent.cacheStatus)
				{
				case CacheStatus_QueuedForTest:
					AddToQueue(m_readyToTestCache, dependentIndex); // stays pending
					break;
				case CacheStatus_QueuedForTestSpeculative:
				case CacheStatus_Testing:
				case CacheStatus_QueuedForDownload:
				case CacheStatus_Downloading:
					break; // in-flight, stays pending
				case CacheStatus_PendingCompletion:
					AddToQueue(m_readyToCompleteFromCache, dependentIndex); // stays pending
					break;
				default: // CacheStatus_Suspended (non-cacheable) or CacheStatus_Failed (cache miss confirmed)
					TransitionStats(dependent, StatsState_Ready, weight); // pending → ready
					AddToQueue(GetReadyToRunQueue(dependent), dependentIndex);
					break;
				}
				continue;
			}

			// Dep failed/skipped, or this dependent itself should be skipped.
			if (dependent.cacheStatus == CacheStatus_Testing
				|| dependent.cacheStatus == CacheStatus_QueuedForDownload
				|| dependent.cacheStatus == CacheStatus_Downloading)
			{
				TransitionStats(dependent, StatsState_None, weight); // worker will handle skip
				std::atomic_ref<bool>(dependent.shouldSkip).store(true, std::memory_order_release);
			}
			else if (dependent.cacheStatus == CacheStatus_QueuedForTestSpeculative)
			{
				TransitionStats(dependent, StatsState_None, weight);
				EraseFromQueue(m_readyToTestCache, dependentIndex);
				dependent.cacheStatus = CacheStatus_Failed;
				AddToQueue(m_readyToSkip, dependentIndex);
			}
			else if (dependent.runStatus == RunStatus_QueuedForRun)
			{
				TransitionStats(dependent, StatsState_None, weight);
				dependent.cacheStatus = CacheStatus_Failed;
				AddToQueue(m_readyToSkip, dependentIndex);
			}
			else if (dependent.cacheStatus == CacheStatus_PendingCompletion)
			{
				TransitionStats(dependent, StatsState_None, weight);
				dependent.runStatus = RunStatus_Skipped;
				AddToQueue(m_readyToSkip, dependentIndex);
			}
		}
	}

	void Scheduler::UpdateSpeculativeDependentsOnCacheHit(ProcessLink* firstDependent)
	{
		// Called under m_processEntriesLock when an entry confirms a cache hit (-> QueuedForDownload).
		// Decrements speculativeDependencyCount for each dependent; promotes to cache test when it hits zero.
		// Caller holds m_processEntriesLock (write). Use atomic_ref on speculativeDependencyCount /
		// shouldSkip for consistency with UpdateDependents — both touch these fields, and even
		// though they're mutually exclusive via the lock, mixed atomic + plain access to the same
		// memory is technically UB per the C++ standard.
		for (ProcessLink* it = firstDependent; it; it = it->next)
		{
			u32 dependentIndex = it->entryIndex;
			auto& dependent = m_processEntries[dependentIndex];
			if (dependent.runStatus >= RunStatus_Success)
				continue; // already terminal

			std::atomic_ref<u32> specRef(dependent.speculativeDependencyCount);
			u32 expected = specRef.load(std::memory_order_relaxed);
			if (expected == 0)
				continue; // already at zero (already promoted, or never had speculative deps)

			bool hitZero = false;
			while (expected > 0)
				if (specRef.compare_exchange_weak(expected, expected - 1, std::memory_order_acq_rel, std::memory_order_relaxed))
				{
					if (expected == 1)
						hitZero = true;
					break;
				}

			if (m_enableSpeculativeCacheTest && hitZero && dependent.cacheStatus == CacheStatus_QueuedForTest && !std::atomic_ref<bool>(dependent.shouldSkip).load(std::memory_order_acquire))
			{
				AddToQueue(m_readyToTestCache, dependentIndex);
				dependent.cacheStatus = CacheStatus_QueuedForTestSpeculative;
			}
		}
	}

	void Scheduler::SkipAllQueued()
	{
		struct Skipped { u32 index; ProcessStartInfo2* si; };
		Vector<Skipped> skipped;
		SCOPED_FUTEX(m_processEntriesLock, lock);
		for (u32 i=0, e=u32(m_processEntries.size()); i!=e; ++i)
		{
			auto& entry = m_processEntries[i];
			if (entry.runStatus != RunStatus_QueuedForRun)
				continue;

			if (entry.cacheStatus == CacheStatus_Testing
				|| entry.cacheStatus == CacheStatus_Downloading
				|| entry.cacheStatus == CacheStatus_QueuedForDownload)
			{
				// Worker thread is in-flight. Set shouldSkip so the worker detects it on completion.
				entry.shouldSkip = true;
				continue;
			}

			if (entry.cacheStatus == CacheStatus_PendingCompletion)
			{
				UBA_ASSERT(entry.info->cacheInfo);
				delete entry.info->cacheInfo;
				entry.info->cacheInfo = nullptr;
			}

			TransitionStats(entry, StatsState_None, entry.info ? entry.info->weight : 0.0f);
			entry.cacheStatus = CacheStatus_Failed;
			entry.runStatus = RunStatus_Skipped;
			// UpdateDependentsNoLock(RunStatus_Skipped, firstDependent); // No need to do this, all following entries are cancelled
			skipped.push_back({i, entry.info});
		}
		ClearQueue(m_readyToTestCache);
		ClearQueue(m_readyToDownloadCache);
		ClearQueue(m_readyToRunLocal);
		ClearQueue(m_readyToRunRemote);
		ClearQueue(m_readyToRunCrossArchitecture);
		ClearQueue(m_readyToRunCrossPlatform);
		ClearQueue(m_readyToRunCrossArchAndPlatform);
		ClearQueue(m_readyToRunHostExcluded);
		ClearQueue(m_readyToSkip);
		ClearQueue(m_readyToCompleteFromCache);

		lock.Leave();
		for (auto& pi : skipped)
			SkipProcess(pi.index, *pi.si);
	}

	void Scheduler::SetMaxLocalProcessors(u32 maxLocalProcessors)
	{
		m_maxLocalProcessors = maxLocalProcessors;
		m_updateThreadWakeup.Set();
	}

	void Scheduler::SetAllowDisableRemoteExecution(bool allow)
	{
		m_allowDisableRemoteExecution = allow;
	}

	u32 Scheduler::EnqueueProcess(const EnqueueProcessInfo& info)
	{
		ProcessEntry entry = CreateProcessEntry(info);

		SCOPED_FUTEX(m_processEntriesLock, lock);
		u32 index = u32(m_processEntries.size());
		SetupDependents(m_processEntries.emplace_back(entry), index, info);
		lock.Leave();
		++m_totalProcesses;
		UpdateQueueCounter();
		m_updateThreadWakeup.Set();
		return index;
	}

	u32 Scheduler::EnqueueSuspendedProcess()
	{
		SCOPED_FUTEX(m_processEntriesLock, lock);
		UBA_ASSERT(!m_cancelled);
		u32 index = u32(m_processEntries.size());
		auto& entry = m_processEntries.emplace_back();
		entry.dependencyCount = 0;
		entry.speculativeDependencyCount = 0;
		entry.firstDependent = nullptr;
		entry.runStatus = RunStatus_Suspended;
		entry.cacheStatus = CacheStatus_Suspended;
		++m_totalProcesses;
		UpdateQueueCounter();
		return index;
	}

	void Scheduler::ResumeQueuedProcess(u32 index, const EnqueueProcessInfo& info)
	{
		auto newEntry = CreateProcessEntry(info);
		SCOPED_FUTEX(m_processEntriesLock, lock);
		auto& entry = m_processEntries[index];
		ProcessLink* firstDependent = entry.firstDependent;
		UBA_ASSERT(entry.dependencyCount == 0);
		entry = newEntry;
		entry.firstDependent = firstDependent;

		if (m_cancelled)
		{
			entry.runStatus = RunStatus_Skipped;
			entry.firstDependent = nullptr;
			auto pi = entry.info;
			entry.info = nullptr;
			lock.Leave();
			UpdateDependents(RunStatus_Skipped, firstDependent, false); // walk outside lock; per-dep re-acquire
			ProcessLink::DeleteAll(firstDependent);
			SkipProcess(index, *pi);
			delete pi;
			return;
		}

		SetupDependents(entry, index, info);
		m_updateThreadWakeup.Set();
	}

	u32 Scheduler::GetTotalProcesses()
	{
		return m_totalProcesses;
	}

	void Scheduler::GetStats(u32& outQueued, u32& outActiveLocal, u32& outActiveRemote, u32& outFinished)
	{
		// Stats are atomic — slightly inconsistent snapshot acceptable for telemetry. Read lock
		// kept for m_finishedProcesses / m_totalProcesses coherence with each other.
		SCOPED_FUTEX_READ(m_processEntriesLock, lock);
		outActiveLocal  = AtomicStatsLoad(m_stats.runningLocalCount);
		outActiveRemote = AtomicStatsLoad(m_stats.runningRemoteCount) + AtomicStatsLoad(m_stats.runningRemoteCrossArchCount) + AtomicStatsLoad(m_stats.runningRemoteCrossPlatformCount) + AtomicStatsLoad(m_stats.runningRemoteCrossArchAndPlatformCount);
		outFinished     = m_finishedProcesses;
		outQueued       = m_totalProcesses - outFinished - outActiveLocal - outActiveRemote;
	}

	void Scheduler::GetResults(u32& outSucceeded, u32& outFailed, u32& outSkipped)
	{
		outSucceeded = 0;
		outFailed = 0;
		outSkipped = 0;
		SCOPED_FUTEX_READ(m_processEntriesLock, lock);
		for (auto& entry : m_processEntries)
		{
			outSucceeded += entry.runStatus == RunStatus_Success;
			outFailed += entry.runStatus == RunStatus_Failed;
			outSkipped += entry.runStatus == RunStatus_Skipped;
		}
	}

	bool Scheduler::IsEmpty()
	{
		SCOPED_FUTEX_READ(m_processEntriesLock, lock);
		bool isEmpty = m_processEntries.size() <= m_finishedProcesses;
		if (isEmpty)
			return true;
			
		#if UBA_DEBUG
		if (m_cancelled)
		{
			u32 index = 0;
			for (auto& entry : m_processEntries)
			{
				if (entry.runStatus != RunStatus_Skipped && entry.runStatus != RunStatus_Failed && entry.runStatus != RunStatus_Success)
				{
					m_session.GetLogger().Error(TC("Entry %u: Run: %u Cache: %u"), index, u32(entry.runStatus), u32(entry.cacheStatus));
					break;
				}
				++index;
			}
		}
		#endif
		
		return false;
	}

	void Scheduler::SetProcessFinishedCallback(const Function<void(u32 processIndex, const ProcessHandle&)>& processFinished)
	{
		m_processFinished = processFinished;
	}

	void Scheduler::SetPredictedMemoryCallback(const Function<u64(void* userData)>& predictedMemory)
	{
		m_predictedMemoryFunc = predictedMemory;
	}

	void Scheduler::GetStats(SchedulerStats& outStats)
	{
		// Stats fields are atomically updated; struct copy gives a per-field-atomic snapshot
		// (fields may be slightly inconsistent across each other — acceptable for telemetry).
		outStats = m_stats;
	}

	u32 Scheduler::GetProcessCountThatCanRunRemotelyNow()
	{
		if (m_session.IsRemoteExecutionDisabled())
			return 0;
		// Stats are atomic — no lock needed.
		// This is the total number of remote cores wanted (coordinators compare it against cores they already hold), so it is
		// ready remote-capable processes plus processes currently running on helpers. Use "running" (by helper location), not
		// "active" (by capability) - active includes remote-capable processes running locally, which made farm machines keep
		// requesting help they didn't need.
		return	AtomicStatsLoad(m_stats.readyRemoteCount)   + AtomicStatsLoad(m_stats.readyRemoteCrossArchCount)   + AtomicStatsLoad(m_stats.readyRemoteCrossPlatformCount)   + AtomicStatsLoad(m_stats.readyRemoteCrossArchAndPlatformCount) +
				AtomicStatsLoad(m_stats.runningRemoteCount) + AtomicStatsLoad(m_stats.runningRemoteCrossArchCount) + AtomicStatsLoad(m_stats.runningRemoteCrossPlatformCount) + AtomicStatsLoad(m_stats.runningRemoteCrossArchAndPlatformCount);
	}

	void Scheduler::GetProcessWeightThatCanRunRemotelyNow(float& outTotal, float& outCrossArchitecture, float& outCrossPlatform)
	{
		float crossArchAndPlatform;
		GetProcessWeightThatCanRunRemotelyNow(outTotal, outCrossArchitecture, outCrossPlatform, crossArchAndPlatform);
	}

	void Scheduler::GetProcessWeightThatCanRunRemotelyNow(float& outTotal, float& outCrossArchitecture, float& outCrossPlatform, float& outCrossArchAndPlatform)
	{
		outTotal = 0;
		outCrossArchitecture = 0;
		outCrossPlatform = 0;
		outCrossArchAndPlatform = 0;
		if (m_session.IsRemoteExecutionDisabled())
			return;
		// Stats are atomic — no lock needed.
		// Only ready weights here — active processes are already executing somewhere and can't be picked up by a new helper.
		// (Coordinators use this to decide how many additional helper cores to request; including active weight made
		// them keep requesting helpers while everything was in flight and the remote queue was empty.)
		float archAndPlatformWeight = AtomicStatsLoad(m_stats.readyRemoteCrossArchAndPlatformWeight);
		outCrossArchitecture = AtomicStatsLoad(m_stats.readyRemoteCrossArchWeight);
		outCrossPlatform     = AtomicStatsLoad(m_stats.readyRemoteCrossPlatformWeight);
		outTotal             = AtomicStatsLoad(m_stats.readyRemoteWeight) + outCrossArchitecture + outCrossPlatform
		                     + archAndPlatformWeight;
		outCrossArchitecture += archAndPlatformWeight;
		outCrossPlatform     += archAndPlatformWeight;
		outCrossArchAndPlatform = archAndPlatformWeight;
	}

	void Scheduler::GetProcessWeightRemainingRemotely(float& outTotal, float& outCrossArchitecture, float& outCrossPlatform, float& outCrossArchAndPlatform)
	{
		outTotal = 0;
		outCrossArchitecture = 0;
		outCrossPlatform = 0;
		outCrossArchAndPlatform = 0;
		if (m_session.IsRemoteExecutionDisabled())
			return;
		// Running counts by where work runs, so remote-capable work running locally is left out.
		// A weight counts only while its state holds processes: float add/subtract residue would otherwise round up to a core of work.
		#define UBA_STATE_WEIGHT(state, cat) (AtomicStatsLoad(m_stats.state##cat##Count) ? std::max(0.0f, AtomicStatsLoad(m_stats.state##cat##Weight)) : 0.0f)
		#define UBA_REMAINING_WEIGHT(cat) (UBA_STATE_WEIGHT(ready, cat) + UBA_STATE_WEIGHT(pending, cat) + UBA_STATE_WEIGHT(running, cat))
		float archAndPlatformWeight = UBA_REMAINING_WEIGHT(RemoteCrossArchAndPlatform);
		outCrossArchitecture = UBA_REMAINING_WEIGHT(RemoteCrossArch);
		outCrossPlatform     = UBA_REMAINING_WEIGHT(RemoteCrossPlatform);
		outTotal             = UBA_REMAINING_WEIGHT(Remote) + outCrossArchitecture + outCrossPlatform + archAndPlatformWeight;
		#undef UBA_REMAINING_WEIGHT
		#undef UBA_STATE_WEIGHT
		outCrossArchitecture += archAndPlatformWeight;
		outCrossPlatform     += archAndPlatformWeight;
		outCrossArchAndPlatform = archAndPlatformWeight;
	}

	void Scheduler::ThreadLoop()
	{
		auto& trace = m_session.GetTrace();
		#define UBA_SCHEDULER_PROCESS_QUEUE(queue) u32 queue##Len = 0;
		UBA_SCHEDULER_PROCESS_QUEUES
		#undef UBA_SCHEDULER_PROCESS_QUEUE
		SchedulerStats lastStats = {};
		bool queuesChanged = true;
		const u32 startRow = 20;

		if (m_traceDetails)
		{
			u32 row = startRow;
			trace.StatusUpdate(row++, 1, TCV("Running"),  LogEntryType_Info);
			trace.StatusUpdate(row++, 1, TCV("Queues"),  LogEntryType_Info);
			trace.StatusUpdate(row, 1, TCV("Category"),  LogEntryType_Info);
			trace.StatusUpdate(row, 13, TCV("Pending"),  LogEntryType_Info);
			trace.StatusUpdate(row, 17, TCV("Ready"),  LogEntryType_Info);
			trace.StatusUpdate(row, 21, TCV("Active"),  LogEntryType_Info);
			row++;
			#define UBA_PROCESS_CATEGORY(cat) trace.StatusUpdate(row++, 1, TCV("  " #cat),  LogEntryType_Info);
			UBA_PROCESS_CATEGORIES
			#undef UBA_PROCESS_CATEGORY
		}
		while (m_loop)
		{
			if (!m_updateThreadWakeup.IsSet())
				break;

			m_session.FlushDeadProcesses(true);
			m_session.UpdateDirTableSnapshot(false);

			while (DrainCompleteFromCache())
				;

			while (RunCacheQuery())
				;

			while (RunQueuedProcess(true, HostOperatingSystem, HostProcessorArchitecture))
				;

			if (m_traceDetails)
			{
				// Telemetry — per-field atomic loads of stats accept slight inconsistency across fields.
				// Queue sizes use the per-queue lock via GetQueueCount.
				SchedulerStats stats = m_stats; // struct copy; fields atomically updated by writers (relaxed)
				#define UBA_SCHEDULER_PROCESS_QUEUE(queue) u32 queue##LenNew = GetQueueCount(m_readyTo##queue); queuesChanged |= queue##LenNew != queue##Len; queue##Len = queue##LenNew;
				UBA_SCHEDULER_PROCESS_QUEUES
				#undef UBA_SCHEDULER_PROCESS_QUEUE
				StringBuffer<> temp;
				if (queuesChanged)
				{
					queuesChanged = false;
					#define UBA_SCHEDULER_PROCESS_QUEUE(queue) temp.Append(TC("") #queue ": ").AppendValue(queue##Len).Append(TCV("  "));
					UBA_SCHEDULER_PROCESS_QUEUES
					#undef UBA_SCHEDULER_PROCESS_QUEUE
					trace.StatusUpdate(startRow+1, 6, temp, LogEntryType_Info);
				}

				if (memcmp(&stats, &lastStats, sizeof(stats)) != 0)
				{
					u32 row = startRow;
					lastStats = stats;

					temp.Clear();
					temp.Appendf(TC("TestCache: %u "), stats.activeCacheQueries - stats.activeCacheDownloads);
					temp.Appendf(TC("DownloadCache: %u "), stats.activeCacheDownloads);
					#define UBA_PROCESS_CATEGORY(cat) temp.Appendf(TC(#cat ": %u "), stats.running##cat##Count);
					UBA_PROCESS_CATEGORIES
					#undef UBA_PROCESS_CATEGORY
					trace.StatusUpdate(row,  6, temp, LogEntryType_Info);
					row += 3;

					auto traceValue = [&](u32 row, u32 col, u32 value) { temp.Clear().AppendValue(value); trace.StatusUpdate(row,  13 + col*4, temp, LogEntryType_Info); };
					#define UBA_PROCESS_CATEGORY(cat) traceValue(row, 0, stats.pending##cat##Count);traceValue(row, 1, stats.ready##cat##Count);traceValue(row, 2, stats.active##cat##Count); ++row;
					UBA_PROCESS_CATEGORIES
					#undef UBA_PROCESS_CATEGORY
				}
			}				

		}
	}

	bool Scheduler::ProcessReturned(Process& process, bool isLocal)
	{
		auto& si = process.GetStartInfo();

		if (!si.userData)
		{
			if (!isLocal)
				process.Cancel(); // This can happen when racing process won.. then remote process callback already called so userData is nullptr
			return false;
		}
		
		auto& ei = *(ExitProcessInfo*)si.userData;
		float processWeight = 0;
		u32 processIndex;

		++ei.refCount;
		auto eig = MakeGuard([&]() { UBA_ASSERT(ei.refCount); if (!--ei.refCount) delete &ei; });

		// We can end up here at the same time for both remote and racing process pointing to the same ExitProcessInfo
		// The last one of them needs to update the process entries lock, the first needs to early exit
		// Note that local process does not affect processCount until ProcessExit which is called in parallel between Cancel and WaitForExit

		// Remote processes can only end up here from disconnect or network message. so a remote process can't finish and return at the same time

		// Local processes can only end up here from race/memtrack killing them. They can also not finish at the same time since the Cancel call
		// will fail if process is about to finish.


		if (isLocal)
		{
			processWeight = ei.weight;
			processIndex = ei.processIndex; // Must be fetched before cancel

			SCOPED_CRITICAL_SECTION(m_wasReturnedLock, lock);
			if (ei.hasCheckedWasReturned)
				return false;
			if (!process.Cancel())
				return false;
			ei.wasReturned = true;
		}
		else
		{
			processIndex = ei.processIndex; // Must be fetched before cancel

			SCOPED_CRITICAL_SECTION(m_wasReturnedLock, lock);
			ei.wasReturned = true;
			lock.Leave();

			bool res = process.Cancel(); // Cancel will call ProcessExited
			UBA_ASSERTF(res, TC("Failed to cancel remote process?"));(void)res;
		}
		
		if (processIndex == ~0u)
		{
			UBA_ASSERT(!isLocal);
			return false;
		}

		if (isLocal)
		{
			if (!process.WaitForExit(8*60*60*1000)) // 8 hours, hopefully someone will come and get me so I can debug :)
			{
				m_updateThreadWakeup.Set();
				return m_session.GetLogger().Error(TC("Took more than 8 hours to wait for process to exit (%s)"), si.GetDescription());
			}
		}

		// We let the process that matches ei.runningCategory do the return of process
		// .. if remote process cancels first it will give over ownership to local race process
		// .. if race process cancels first ei.runningCategory will still be remote and remote will clean up
		if ((ei.runningCategory == Category_Local) != isLocal)
			return true;

		UBA_ASSERT(ei.processCount == 0);

		SCOPED_FUTEX(m_processEntriesLock, lock);

		ProcessEntry& entry = m_processEntries[processIndex];
		if (entry.runStatus != RunStatus_Running)
			return m_session.GetLogger().Error(TC("This should not happen (%u)"), entry.runStatus);

		// Entry still running means ExitProcess has not returned the weight. A reuse hand-off runs on the process's
		// message thread, which WaitForExit above waits for, so a hand-off that won the race has already finished the
		// entry and we returned above.
		if (isLocal)
			m_activeLocalProcessWeight -= processWeight;

		StatsRunning(m_stats, ei.runningCategory, -1, ei.weight);

		ProcessLink* firstDependent = entry.firstDependent;
		if (!m_cancelled)
		{
			entry.runStatus = RunStatus_QueuedForRun;
			TransitionStats(entry, StatsState_Ready, ei.weight);
			AddToQueue(GetReadyToRunQueue(entry), processIndex);
			lock.Leave();
		}
		else
		{
			m_session.GetLogger().Error(TC("Here to check this path works"));
			entry.runStatus = RunStatus_Skipped;
			TransitionStats(entry, StatsState_None, ei.weight);
			ProcessHandle ph(&process);
			FinishProcess(processIndex, ph);

			entry.firstDependent = nullptr;
			lock.Leave();
			UpdateDependents(RunStatus_Skipped, firstDependent, false); // walk outside lock; per-dep re-acquire
			ProcessLink::DeleteAll(firstDependent);
		}

		m_updateThreadWakeup.Set();
		return true;
	}

	void Scheduler::HandleCacheMissed(u32 processIndex)
	{
		SCOPED_FUTEX(m_processEntriesLock, lock);
		auto& entry = m_processEntries[processIndex];
		UBA_ASSERTF((entry.cacheStatus == CacheStatus_Testing || entry.cacheStatus == CacheStatus_Downloading) && entry.runStatus == RunStatus_QueuedForRun, TC("Unexpected entry state. Run: %u Cache: %u"), u32(entry.runStatus), u32(entry.cacheStatus));

		if (entry.cacheStatus == CacheStatus_Downloading)
			AtomicStatsAdd(m_stats.activeCacheDownloads, -1);

		AtomicStatsAdd(m_stats.activeCacheQueries, -1);

		// Capture before overwrite: Testing->Failed = unconfirmed (must decrement speculative);
		// Downloading→Failed = confirmed (UpdateSpeculativeDependentsOnCacheHit already ran).
		bool hadCacheHit = (entry.cacheStatus == CacheStatus_Downloading);

		entry.cacheStatus = CacheStatus_Failed;

		if (m_cancelled || entry.shouldSkip)
		{
			entry.runStatus = RunStatus_Skipped;
			auto pi = entry.info;
			TransitionStats(entry, StatsState_None, pi->weight);
			entry.info = nullptr;
			ProcessLink* firstDependent = entry.firstDependent;
			entry.firstDependent = nullptr;
			lock.Leave();
			UpdateDependents(RunStatus_Skipped, firstDependent, hadCacheHit); // walk outside lock; per-dep re-acquire
			ProcessLink::DeleteAll(firstDependent);
			SkipProcess(processIndex, *pi);
			delete pi;
			return;
		}

		UBA_ASSERT(entry.runStatus == RunStatus_QueuedForRun);

		// Only add to run queue if all dependencies have completed.
		// With speculative cache testing, dependencyCount can be > 0 here; UpdateDependents
		// will promote to the run queue when the last dep completes (cacheStatus == Failed case).
		if (entry.dependencyCount == 0)
		{
			TransitionStats(entry, StatsState_Ready, entry.info->weight); // pending → ready (cache miss confirmed)
			AddToQueue(GetReadyToRunQueue(entry), processIndex);
		}

		lock.Leave();

		m_updateThreadWakeup.Set();
	}

	void Scheduler::RemoteSlotAvailable(OperatingSystem os, ProcessorArchitecture arch)
	{
		if (RunQueuedProcess(false, os, arch))
			return;
		if (!m_allowDisableRemoteExecution)
			return;
		if (m_session.IsRemoteExecutionDisabled())
			return;
		// Stats are atomic — no lock needed.
		u32 count =
				AtomicStatsLoad(m_stats.activeRemoteCount)                        + AtomicStatsLoad(m_stats.readyRemoteCount)                        + AtomicStatsLoad(m_stats.pendingRemoteCount) +
				AtomicStatsLoad(m_stats.activeRemoteCrossArchCount)               + AtomicStatsLoad(m_stats.readyRemoteCrossArchCount)               + AtomicStatsLoad(m_stats.pendingRemoteCrossArchCount) +
				AtomicStatsLoad(m_stats.activeRemoteCrossPlatformCount)           + AtomicStatsLoad(m_stats.readyRemoteCrossPlatformCount)           + AtomicStatsLoad(m_stats.pendingRemoteCrossPlatformCount) +
				AtomicStatsLoad(m_stats.activeRemoteCrossArchAndPlatformCount)    + AtomicStatsLoad(m_stats.readyRemoteCrossArchAndPlatformCount)    + AtomicStatsLoad(m_stats.pendingRemoteCrossArchAndPlatformCount);
				
		// Memory can hold the local machine well below its processor count, and work it can't start would sit queued behind helpers that left
		u32 localCapacity = m_maxLocalProcessors;
		if (u32 memoryLimitedCount = m_memoryLimitedLocalCount)
			localCapacity = Min(localCapacity, Max(memoryLimitedCount, 1u));
		if (count < localCapacity)
			m_session.DisableRemoteExecution();
		else
			m_session.SetMaxRemoteProcessCount(count);
	}

	void Scheduler::ProcessExited(ExitProcessInfo* info, const ProcessHandle& handle)
	{
		auto ig = MakeGuard([info]() { UBA_ASSERT(info->refCount);if (!--info->refCount) delete info; });

		// HandleGetNextProcess unregisters on every way out, so this only guards against a process left registered. Work
		// assigned to a process that is gone goes back to the queue.
		if (u32 assigned = UnregisterIdleReuseProcess(*info); assigned != ~0u)
			RequeueAssignedEntry(assigned);

		auto si = info->startInfo;

		// Not gated on si: a reuse chain whose last hand-off found no work leaves it null, and the tracking still has to end
		if (!handle.IsRemote())
			LocalProcessExit(si, handle);

		u32 processCount = info->processCount--;

		if (processCount == 2)
		{
			UBA_ASSERT(handle.GetExitCode() == ProcessCancelExitCode);

			UBA_ASSERT(si);
			float weight = info->weight;

			if (handle.IsRemote()) // Racing process won. Let's make it a "real" local process
			{
				// handle.HasExited() returns true before we get in here.. so might not found racing process
				SCOPED_FUTEX(m_racingProcessesLock, lock);
				for (auto i=m_racingProcesses.begin(),e=m_racingProcesses.end(); i!=e; ++i)
				{
					auto& rp = *(ProcessImpl*)i->m_process;
					if (rp.m_startInfo.userData != info)
						continue;
					m_racingProcesses.erase(i);
					break;
				}

				// A watchdog can finish returning the local race while we wait
				// for m_racingProcessesLock. It then leaves requeueing to the
				// remote owner. Do not hand ownership back to an exited process:
				// both ProcessReturned calls would otherwise skip the requeue.
				if (info->processCount != 0)
				{
					const Category prevRunningCategory = info->runningCategory;
					info->runningCategory = Category_Local;

					m_activeLocalProcessWeight += weight;

					SCOPED_FUTEX(m_processEntriesLock, entriesLock);
					StatsRunning(m_stats, prevRunningCategory, -1, weight);
					StatsRunning(m_stats, Category_Local, 1, weight);
				}
			}

			m_activeRacingProcessWeight -= weight;

			SCOPED_CRITICAL_SECTION(m_wasReturnedLock, lock);
			info->wasReturned = false;
			info->hasCheckedWasReturned = false;
			return;
		}

		{
			SCOPED_CRITICAL_SECTION(m_wasReturnedLock, lock);
			if (info->wasReturned)
				return;
			info->hasCheckedWasReturned = true;
		}

		if (!si) // Can be a remote process or a failed reuse
		{
			UBA_ASSERT(info->processIndex == ~0u);
			
			// Have to return the weight here if local. This means that this is a failed reuse and process has already been "exited" but we've kept process weight alive
			if (info->runningCategory == Category_Local)
			{
				m_activeLocalProcessWeight -= info->weight;
				UBA_ASSERTF(m_activeLocalProcessWeight >= 0, TC("Active process weight is below zero (%f)"), m_activeLocalProcessWeight.load());
				info->weight = 0;
				m_updateThreadWakeup.Set();
			}
			return;
		}

		if (!m_useThreadToExitRemoteProcess || info->runningCategory == Category_Local)
		{
			#if 0
			static int counter = 0;
			StringBuffer<> buf;
			buf.Appendf("/Users/henrik.karlsson/access/action%u.txt", counter++);
			FileAccessor f(m_session.GetLogger(), buf.data);
			if (f.CreateWrite())
			{
				Set<TString> files;
				auto& inputs = handle.m_process->GetTrackedInputs();
				BinaryReader reader(inputs.data(), 0, inputs.size());
				while (reader.GetLeft())
					files.insert(reader.ReadString());

				for (auto& input : files)
				{
					f.Write(input.data(), input.size());
					f.Write("\n", 1);
				}
				f.Close();
			}
			#endif

			ExitProcess(*info, *handle.m_process, handle.m_process->GetExitCode(), false);
			return;
		}

		// If process is remote we want to return as soon as possible to return worker thread
		ig.Cancel();

		m_finishedRemoteProcessThreads.emplace_back([this, handle = handle, info]()
			{
				ExitProcess(*info, *handle.m_process, handle.m_process->GetExitCode(), false);
				UBA_ASSERT(info->refCount);
				if (!--info->refCount)
					delete info;
				return 0;

			}, TC("UbaScheRemFin"));
	}

	u32 Scheduler::PopProcessNoLock(bool isLocal, OperatingSystem os, ProcessorArchitecture arch, RunStatus& outPrevStatus, u64 processReuseKey, bool& outMemoryBlocked, ProcessLink*& outSkipFirstDependent)
	{
		outMemoryBlocked = false;
		outSkipFirstDependent = nullptr;

		u32 skipEntry = processReuseKey == 0
			? PopFromQueue(m_readyToSkip)
			: PopFromQueueScanned(m_readyToSkip, ~0u, ~0u,
				[&](ProcessEntry& entry) { return entry.info && entry.info->processReuseKey == processReuseKey; });
		if (skipEntry != ~0u)
		{
			auto& entry = m_processEntries[skipEntry];
			outPrevStatus = entry.runStatus;
			entry.runStatus = RunStatus_Skipped;
			// Detach chain; caller walks it (and deletes) AFTER releasing m_processEntriesLock.
			outSkipFirstDependent = entry.firstDependent;
			entry.firstDependent = nullptr;
			return skipEntry;
		}

		if (m_cancelled)
			return ~0u;

		auto returnEntry = [&](u32 index)
			{
				if (index == ~0u)
					return index;
				auto& entry = m_processEntries[index];
				UBA_ASSERT(entry.cacheStatus == CacheStatus_Failed);
				outPrevStatus = entry.runStatus;
				UBA_ASSERT(!m_cancelled);
				entry.runStatus = RunStatus_Running;
				return index;
			};

		if (!isLocal)
		{
			// Legacy entries nobody marked cross architecture are unreachable for a helper classified as cross
			bool isCrossArchitecture = arch != HostProcessorArchitecture && !CanRunHostBinaries(os, arch);
			bool isCrossPlatform = os != HostOperatingSystem;

			auto pop = [&](ProcessQueue& queue) { return returnEntry(PopFromQueueForHelper(queue, os, arch, processReuseKey)); };

			// A single-axis queue holds nothing a helper differing in both can run
			if (isCrossArchitecture && isCrossPlatform)
			{
				u32 index = pop(m_readyToRunCrossArchAndPlatform);
				if (index != ~0u) return index;
				return pop(m_readyToRunHostExcluded);
			}

			if (isCrossArchitecture)
			{
				u32 index = pop(m_readyToRunCrossArchitecture);
				if (index != ~0u) return index;
				index = pop(m_readyToRunCrossArchAndPlatform);
				if (index != ~0u) return index;
				return pop(m_readyToRunHostExcluded);
			}

			if (isCrossPlatform)
			{
				u32 index = pop(m_readyToRunCrossPlatform);
				if (index != ~0u) return index;
				index = pop(m_readyToRunCrossArchAndPlatform);
				if (index != ~0u) return index;
				return pop(m_readyToRunHostExcluded);
			}

			// No m_readyToRunHostExcluded here: CanRunHostBinaries only accepts another architecture on a mac, both of whose bits are in
			// HostCrossCapabilities, and that queue only holds sets without any of them
			u32 index = pop(m_readyToRunRemote);
			if (index != ~0u) return index;
			index = pop(m_readyToRunCrossArchitecture);
			if (index != ~0u) return index;
			index = pop(m_readyToRunCrossPlatform);
			if (index != ~0u) return index;
			return pop(m_readyToRunCrossArchAndPlatform);
		}

		if (!m_maxLocalProcessors)
			return ~0u;

		// A candidate is only runnable if both its weight fits in the remaining budget and, when throttling,
		// its predicted memory usage keeps us under the memory threshold.
		auto getEntry = [&](float weightLeft, bool applyThrottle, bool& outMemoryBlocked)
			{
				outMemoryBlocked = false;
				auto canRun = [&](ProcessEntry* entry)
					{
						if (entry->info->weight > weightLeft)
							return false;

						// In previous refactorings m_forceRemote broke.. don't have time to fix it properly but it should be something like this:

						//if (isLocal && m_forceRemote && entry->category != Category_Local)
						//	return false;

						if (applyThrottle && !m_memoryWatchdog.OkToSpawn(AtomicStatsLoad(m_stats.runningLocalCount), entry->info->memoryGroupId, entry->info->predictedMemoryUsage))
						{
							outMemoryBlocked = true;
							return false;
						}
						return true;
					};

				auto pop = [&](ProcessQueue& queue, auto&& isEligible)
					{
						auto accept = [&](ProcessEntry& entry) { return isEligible(entry) && canRun(&entry); };
						return PopFromQueueScanned(queue, m_memQueueScanDepth, m_memQueueMaxSkips, accept);
					};

				auto anyEntry = [](ProcessEntry&) { return true; };

				if (u32 index = pop(m_readyToRunLocal, anyEntry); index != ~0u) // Check local only first
					return index;
				// The cross queues need the same escape hatch as the remote queue below, since each helper kind only polls the queues it can run
				bool forceRemoteBlocks = m_forceRemote && (m_hadMatchingSystemRequest || m_hadCrossSystemRequest);
				auto crossEligible = [&](ProcessEntry& entry) { return !forceRemoteBlocks || !IsReachableByHelper(entry); };
				// Tools the host only runs under emulation (x64 ISPC on arm64) often generate headers other compiles wait on, and no helper of the host's kind can take them
				if (u32 index = pop(m_readyToRunHostExcluded, crossEligible); index != ~0u)
					return index;
				// Force remote must still yield an entry no requesting helper kind can cover, or nothing ever runs it
				// If force remote but we've had cross system requests we let local machine pop non-cross system queue
				auto remoteEligible = [&](ProcessEntry& entry) { return !m_forceRemote || (!m_hadMatchingSystemRequest && m_hadCrossSystemRequest) || !IsReachableByHelper(entry); };
				if (u32 index = pop(m_readyToRunRemote, remoteEligible); index != ~0u)
					return index;
				if (u32 index = pop(m_readyToRunCrossArchitecture, crossEligible); index != ~0u)
					return index;
				if (u32 index = pop(m_readyToRunCrossPlatform, crossEligible); index != ~0u)
					return index;
				if (u32 index = pop(m_readyToRunCrossArchAndPlatform, crossEligible); index != ~0u)
					return index;
				return ~0u;
			};

		float activeWeight = m_activeLocalProcessWeight;
		float maxWeight = float(m_maxLocalProcessors) + 0.9f;

		// Only start throttling once we already have one process running.
		// Below that we always allow a process to run so the build keeps making progress.
		bool applyThrottle = activeWeight > 0.0f;
		if (applyThrottle && activeWeight >= maxWeight)
			return ~0u;
		if (activeWeight == 0)
			maxWeight = 100000.0f; // If we are not running anything we must pick up the last process regardless of weight

		u32 entry = getEntry(maxWeight - activeWeight, applyThrottle, outMemoryBlocked);

		// Update the spawn-delay throttle once, after all queues were considered. We only delay if a candidate could have
		// run but was held back by memory, and we didn't end up picking anything else.
		outMemoryBlocked = entry == ~0u && outMemoryBlocked;
		m_memoryWatchdog.SetSpawningDelayed(outMemoryBlocked);

		// Not cleared on a spawn, since a throttled build alternates one exit and one spawn. Raising instead lets it climb back once memory frees up
		u32 runningLocalCount = AtomicStatsLoad(m_stats.runningLocalCount);
		if (outMemoryBlocked)
			m_memoryLimitedLocalCount = runningLocalCount;
		else if (entry != ~0u && m_memoryLimitedLocalCount)
			AtomicMax(m_memoryLimitedLocalCount, runningLocalCount + 1);

		if (entry != ~0u)
			m_activeLocalProcessWeight += m_processEntries[entry].info->weight;
		return returnEntry(entry);
	}

	bool Scheduler::DrainCompleteFromCache()
	{
		SCOPED_FUTEX(m_processEntriesLock, entriesLock);
		u32 idx = PopFromQueue(m_readyToCompleteFromCache);
		if (idx == ~0u)
			return false;

		auto& entry = m_processEntries[idx];
		UBA_ASSERT(entry.cacheStatus == CacheStatus_PendingCompletion);
		UBA_ASSERT(entry.runStatus == RunStatus_QueuedForRun);
		UBA_ASSERT(entry.dependencyCount == 0);
		UBA_ASSERT(entry.info->cacheInfo);

		// Running while the exit callback decides: SkipAllQueued leaves it alone and new dependents wait on it
		entry.runStatus = RunStatus_Running;
		ProcessStartInfo2* si = entry.info;
		auto cacheInfo = si->cacheInfo;
		si->cacheInfo = nullptr;

		entriesLock.Leave();

		auto process = new CachedProcess(*si);
		process->logLines.swap(cacheInfo->result.logLines);
		delete cacheInfo;
		ProcessHandle ph(process);
		ProcessExitedResponse exitedResponse = ProcessExitedResponse_None;
		if (auto func = si->exitedFunc)
			func(si->userData, ph, exitedResponse);

		entriesLock.Enter();
		auto& doneEntry = m_processEntries[idx];
		if (exitedResponse != ProcessExitedResponse_None)
		{
			doneEntry.cacheStatus = CacheStatus_Failed;
			doneEntry.runStatus = RunStatus_QueuedForRun;
			doneEntry.canDetour = exitedResponse != ProcessExitedResponse_RerunNative;
			QueueRerunNoLock(doneEntry, idx, si->weight, false);
			entriesLock.Leave();
			m_updateThreadWakeup.Set();
			return true;
		}

		doneEntry.cacheStatus = CacheStatus_Success;
		doneEntry.runStatus = RunStatus_Success;
		ProcessLink* firstDependent = doneEntry.firstDependent;
		doneEntry.firstDependent = nullptr;
		TransitionStats(doneEntry, StatsState_None, si->weight);
		doneEntry.info = nullptr;

		entriesLock.Leave();

		if (!m_cancelled)
			UpdateDependents(RunStatus_Success, firstDependent, true); // hadCacheHit=true; per-dep re-acquire

		ProcessLink::DeleteAll(firstDependent);
		m_updateThreadWakeup.Set();

		if (m_writeTrackedInputs)
		{
			Vector<u8> inputs;
			Vector<u8> outputs;
			CreateCacheInputsAndOutputs(inputs, outputs, *si, *process);
			WriteTrackedInputs(inputs,outputs, *process);
		}

		FinishProcess(idx, ph);
		delete si;
		return true;
	}

	Scheduler::CacheFetchInfo* Scheduler::CreateCacheFetchInfo(ProcessStartInfo2& info, MessagePriority priority)
	{
		return new CacheFetchInfo(info, m_session, info.rootsHandle, priority);
	}

	Scheduler::CacheFetchInfo*& Scheduler::GetCacheFetchInfo(ProcessStartInfo2& info)
	{
		return info.cacheInfo;
	}

	bool Scheduler::RunCacheQuery()
	{
		SCOPED_FUTEX(m_processEntriesLock, lock);

		if (AtomicStatsLoad(m_stats.activeCacheQueries) >= m_maxParallelCacheQueries)
			return false;

		u32 entryToProcess = ~0u;

		// Some hard coded constants here.
		// We want to some downloading while testing ahead.. so we always try to use half of the slots for downloading
		if (AtomicStatsLoad(m_stats.activeCacheDownloads) < m_maxParallelCacheQueries/2)
			entryToProcess = PopFromQueue(m_readyToDownloadCache);

		if (entryToProcess == ~0u)
		{
			entryToProcess = PopFromQueue(m_readyToTestCache);
			if (entryToProcess == ~0u)
			{
				// We always reserve two entries in the worker for testing when speculative testing is enabled. Because sometimes there are bottlenecks where testing will happen sequentially
				// and if we don't reserve these slots we might catch up with testing which we don't want in order to keep bandwidth maxed out
				if (m_enableSpeculativeCacheTest && AtomicStatsLoad(m_stats.activeCacheDownloads) >= m_maxParallelCacheQueries - 2)
					return false;
				entryToProcess = PopFromQueue(m_readyToDownloadCache);
			}
			if (entryToProcess == ~0u)
				return false;
		}

		auto& entry = m_processEntries[entryToProcess];
		auto info = entry.info;

		if (entry.cacheStatus == CacheStatus_QueuedForTest || entry.cacheStatus == CacheStatus_QueuedForTestSpeculative)
		{
			entry.cacheStatus = CacheStatus_Testing;
			AtomicStatsAdd(m_stats.activeCacheQueries, 1);
			lock.Leave();

			m_cacheWorkManager->AddWork([this, info, entryToProcess](const WorkContext&)
				{
					ProcessStartInfo2& si = *info;

					MessagePriority priority = AtomicStatsLoad(m_stats.activeCacheDownloads) != 0 ? HasPriority : NormalPriority;
					auto cacheInfo = CreateCacheFetchInfo(si, priority);

					for (auto cacheClient : m_cacheClients)
					{
						if (!cacheClient->FetchEntryFromCache(cacheInfo->result, *cacheInfo, si.cacheBucketId) || !cacheInfo->result.hit)
							continue;

						cacheInfo->client = cacheClient;

						if (m_cancelled)
							break;

						info->cacheInfo = cacheInfo; // After the cancel check, which deletes cacheInfo below

						SCOPED_FUTEX(m_processEntriesLock, lock);
						auto& hitEntry = m_processEntries[entryToProcess];
						hitEntry.cacheStatus = CacheStatus_QueuedForDownload;
						AddToQueue(m_readyToDownloadCache, entryToProcess);
						AtomicStatsAdd(m_stats.activeCacheQueries, -1);
						// Register A's expected output CAS keys so speculative dependents
						// see them instead of stale on-disk values during their cache test.
						if (m_enableSpeculativeCacheTest)
							cacheInfo->speculativeOutputId = cacheInfo->client->RegisterSpeculativeOutputs(*cacheInfo);
						// Allow dependents to start speculative cache tests now that this entry has a confirmed hit.
						UpdateSpeculativeDependentsOnCacheHit(hitEntry.firstDependent);
						lock.Leave();

						m_updateThreadWakeup.Set();
						return;
					}

					delete cacheInfo;
					HandleCacheMissed(entryToProcess);
					++m_cacheMissCount;
					UpdateStatusHitMissCount();

				}, 1, TC("UbaSchedTest"), ColorWork, WorkPriority_High);
		}
		else if (entry.cacheStatus == CacheStatus_QueuedForDownload)
		{
			entry.cacheStatus = CacheStatus_Downloading;
			AtomicStatsAdd(m_stats.activeCacheQueries, 1);
			AtomicStatsAdd(m_stats.activeCacheDownloads, 1);
			lock.Leave();

			m_cacheWorkManager->AddWork([this, info, entryToProcess](const WorkContext&)
				{
					auto cacheInfo = info->cacheInfo;
					info->cacheInfo = nullptr; // Deleted below or parked again for DrainCompleteFromCache, and a rejected hit keeps info alive for its rerun

					ProcessStartInfo2& si = *info;

					bool success = cacheInfo->client->FetchFilesFromCache(cacheInfo->result, *cacheInfo, m_session.WritePlaceholders());
					if (cacheInfo->speculativeOutputId)
						cacheInfo->client->UnregisterSpeculativeOutputs(cacheInfo->speculativeOutputId);

					if (success)
					{
						SCOPED_FUTEX(m_processEntriesLock, lock);
						auto& entry = m_processEntries[entryToProcess];

						AtomicStatsAdd(m_stats.activeCacheDownloads, -1);

						if (m_cancelled || entry.shouldSkip)
						{
							// Build is being cancelled or a dep failed; skip the process.
							AtomicStatsAdd(m_stats.activeCacheQueries, -1);
							entry.cacheStatus = CacheStatus_Success;
							entry.runStatus = RunStatus_Skipped;
							ProcessLink* firstDependent = entry.firstDependent;
							entry.firstDependent = nullptr;
							TransitionStats(entry, StatsState_None, entry.info->weight);
							entry.info = nullptr;
							lock.Leave();
							UpdateDependents(RunStatus_Skipped, firstDependent, true); // walk outside lock; per-dep re-acquire
							ProcessLink::DeleteAll(firstDependent);
							SkipProcess(entryToProcess, *info);
							delete cacheInfo;
							delete info;
							++m_cacheHitCount;
							UpdateStatusHitMissCount();
							return;
						}

						if (entry.dependencyCount > 0)
						{
							// Speculative path: dependencies are still in flight.
							// Park cacheInfo (which holds the log lines) in info; DrainCompleteFromCache
							// will create the CachedProcess and clean up when the last dep finishes.
							AtomicStatsAdd(m_stats.activeCacheQueries, -1);
							info->cacheInfo = cacheInfo;
							entry.cacheStatus = CacheStatus_PendingCompletion;
							lock.Leave();
							m_updateThreadWakeup.Set();
							++m_cacheHitCount;
							UpdateStatusHitMissCount();
							return;
						}

						// dependencyCount == 0: fall through to the existing ExitProcess path.
						// ExitProcess will handle cacheStatus, m_stats.activeCacheQueries, and completion.
						lock.Leave();

						auto process = new CachedProcess(si);
						process->logLines.swap(cacheInfo->result.logLines);
						ProcessHandle ph(process);
						ExitProcessInfo exitInfo;
						exitInfo.scheduler = this;
						exitInfo.startInfo = info;
						exitInfo.processIndex = entryToProcess;
						ExitProcess(exitInfo, *process, 0, true);
						++m_cacheHitCount;
					}
					else
					{
						HandleCacheMissed(entryToProcess);
						++m_cacheMissCount;
					}

					delete cacheInfo;
					UpdateStatusHitMissCount();

				}, 1, TC("UbaSchedDlwd"));
		}
		else
		{
			UBA_ASSERT(entry.cacheStatus == CacheStatus_Failed);
			UBA_ASSERTF(entry.runStatus == RunStatus_Skipped, TC("Expected process to be skipped: %u"), u32(entry.runStatus));
			UBA_ASSERT(!info->cacheInfo);
			lock.Leave();
			SkipProcess(entryToProcess, *info);
		}

		return true;
	}

	bool Scheduler::RunQueuedProcess(bool isLocal, OperatingSystem os, ProcessorArchitecture arch, ExitProcessInfo* preferredIdle, bool allowRace)
	{
		while (true)
		{
			RunStatus prevStatus;
			SCOPED_FUTEX(m_processEntriesLock, lock);

			if (!isLocal)
			{
				// Must agree with PopProcessNoLock, or force remote lets the host drain a queue these helpers serve
				if (!CanRunHostBinaries(os, arch))
					m_hadCrossSystemRequest = true;
				else
					m_hadMatchingSystemRequest = true;

				m_requestedHelperCaps |= MakeCrossCapability(os, arch);
			}
			bool memoryBlocked;
			ProcessLink* skipFirstDependent = nullptr;
			u32 indexToRun = PopProcessNoLock(isLocal, os, arch, prevStatus, 0, memoryBlocked, skipFirstDependent);
			if (indexToRun == ~0u)
			{
				lock.Leave();

				if (!isLocal || !allowRace)
					return false;

				if (memoryBlocked) // Ready processes exist but are memory-throttled. Racing a remote process costs the same memory as running one of them, so starting a race here would starve the actual queue.
					return false;

				return RaceRemoteProcess();
			}

			auto GetRunningCategory = [](bool isLocal, bool isCrossArchitecture, bool isCrossPlatform)
			{
				if (isLocal) return Category_Local;
				if (isCrossArchitecture && isCrossPlatform) return Category_RemoteCrossArchAndPlatform;
				if (isCrossArchitecture) return Category_RemoteCrossArch;
				if (isCrossPlatform) return Category_RemoteCrossPlatform;
				return Category_Remote;
			};


			auto& processEntry = m_processEntries[indexToRun];
			auto info = processEntry.info;
			bool canDetour = processEntry.canDetour && !m_forceNative;
			bool wasSkipped = processEntry.runStatus == RunStatus_Skipped;
			// m_processEntries can realloc on an enqueue, so nothing may read through the reference past lock.Leave()
			const Category entryCategory = processEntry.category;
			const CrossCapabilities entryCaps = processEntry.crossCapabilities;
			UBA_ASSERTF(processEntry.cacheStatus == CacheStatus_Failed, TC("cacheStatus: %u, runStatus: %u"), u32(processEntry.cacheStatus), u32(processEntry.runStatus));
			const Category runningCategory = GetRunningCategory(isLocal, !CanRunHostBinaries(os, arch) && arch != HostProcessorArchitecture, os != HostOperatingSystem);

			if (!wasSkipped && !m_cancelled)
			{
				TransitionStats(processEntry, StatsState_Active, info->weight);
				StatsRunning(m_stats, runningCategory, 1, info->weight);
			}
			else
			{
				TransitionStats(processEntry, StatsState_None, info->weight);
			}
			lock.Leave();

			// If we popped a skip-entry, walk its dependents OUTSIDE the lock now.
			if (skipFirstDependent)
			{
				UpdateDependents(RunStatus_Skipped, skipFirstDependent, false);
				ProcessLink::DeleteAll(skipFirstDependent);
			}

			if (wasSkipped || m_cancelled)
			{
				SkipProcess(indexToRun, *info);
				continue;
			}

			// Keyed work goes to an idle process holding its key instead of a new process. The entry is already booked
			// in like any start; the idle process does the rest of its start when it takes the entry. A reused process is
			// detoured, so work that must run natively or skip as success is started the normal way.
			if (isLocal && info->processReuseKey && canDetour && !info->skipAsSuccessWhenScheduled && m_idleReuseCount
				&& AssignToIdleProcess(indexToRun, info->processReuseKey, preferredIdle))
				return true;

			if (isLocal)
			{
				UpdatePredictedMemoryUsage(*info); // Outside m_processEntriesLock — the callback can be expensive
				m_memoryWatchdog.ProcessStart(GetMemoryAction(info));
			}

			auto exitInfo = new ExitProcessInfo();
			exitInfo->scheduler = this;
			exitInfo->startInfo = info;
			exitInfo->runningCategory = runningCategory;
			exitInfo->processIndex = indexToRun;
			exitInfo->weight = info->weight;

			ProcessStartInfo si = *info;
			si.userData = exitInfo;
			//si.trackInputs = m_writeToCache && info->cacheBucketId && !m_cacheClients.empty() && info->rules->IsCacheable();
			si.exitedFunc = ProcessExitedCallback;
			UBA_ASSERT(si.rules);

			if (info->skipAsSuccessWhenScheduled)
			{
				m_session.GetWorkManager().AddWork([si](const WorkContext& context)
				{
					ProcessHandle ph(new SkippedProcess(si, 0));
					ProcessExitedResponse exitedResponse = ProcessExitedResponse_None;
					if (auto func = si.exitedFunc)
						func(si.userData, ph, exitedResponse);
				}, 1, TC("Skip"), ColorWork);
				return true;
			}

			if (isLocal)
				m_session.RunProcess(si, true, canDetour);
			else
			{
				bool canCrossArch = entryCategory == Category_RemoteCrossArch || entryCategory == Category_RemoteCrossArchAndPlatform;
				bool canCrossPlatform = entryCategory == Category_RemoteCrossPlatform || entryCategory == Category_RemoteCrossArchAndPlatform;
				m_session.RunProcessRemote(si, info->weight, info->knownInputs, info->knownInputsCount, canCrossArch, canCrossPlatform, entryCaps);
			}
			return true;
		}
	}

	bool Scheduler::RaceRemoteProcess()
	{
		if (m_maxRacingWeight == 0)
			return false;
		// Stats are atomic — no lock needed.
		if (!AtomicStatsLoad(m_stats.runningRemoteCount) && !AtomicStatsLoad(m_stats.runningRemoteCrossArchCount) && !AtomicStatsLoad(m_stats.runningRemoteCrossPlatformCount) && !AtomicStatsLoad(m_stats.runningRemoteCrossArchAndPlatformCount))
			return false;
		u32 runningLocalCount = AtomicStatsLoad(m_stats.runningLocalCount);

		float totalWeight = m_activeLocalProcessWeight + m_activeRacingProcessWeight;
		if (totalWeight >= m_maxRacingWeight)
			return false;

		if (!LocalProcessOkToSpawn(runningLocalCount))
			return false;

		SCOPED_FUTEX(m_racingProcessesLock, lock);
		lock.Leave(); // Have to leave to prevent entrance inversion with m_remoteProcessAndSessionLock

		ProcessHandle handle = m_session.RunProcessRacing([&](ProcessHandle& remoteProcess, ProcessStartInfo& psi)
			{
				auto ei = (ExitProcessInfo*)remoteProcess.GetStartInfo().userData;
				float weight = ei->weight;
				if (totalWeight + weight > m_maxRacingWeight)
					return false;
				m_activeRacingProcessWeight += weight;
				psi.userData = ei;
				psi.exitedFunc = [](void* userData, const ProcessHandle& handle, ProcessExitedResponse& response)
					{
						auto ei = (ExitProcessInfo*)userData;
						ei->scheduler->ProcessExited(ei, handle);
					};

				m_memoryWatchdog.ProcessStart(GetMemoryAction(ei->startInfo));

				lock.Enter(); // Enter here instead

				++ei->refCount;
				++ei->processCount;
				return true;
			});

		lock.Enter(); // In case we didn't create a process

		for (auto i=m_racingProcesses.begin();i!=m_racingProcesses.end();)
		{
			if (i->HasExited())
				i = m_racingProcesses.erase(i);
			else
				++i;
		}

		if (!handle.IsValid())
			return false;

		m_racingProcesses.emplace_back(handle);
		return true;
	}

	void Scheduler::RegisterIdleReuseProcess(ExitProcessInfo& info, u64 reuseKey)
	{
		UBA_ASSERT(reuseKey);
		SCOPED_FUTEX(m_idleReuseLock, lock);
		if (info.idleReuseKey || info.assignedIndex != ~0u) // Already idle, or given work it has not taken yet
			return;

		info.idleReuseKey = reuseKey;
		m_idleReuseProcesses[reuseKey].push_back(&info);
		// The count is read without the lock as a fast path, so it must never read zero while a process is registered
		++m_idleReuseCount;
	}

	u32 Scheduler::UnregisterIdleReuseProcess(ExitProcessInfo& info)
	{
		SCOPED_FUTEX(m_idleReuseLock, lock);
		info.assignedEvent = nullptr;
		u32 assigned = info.assignedIndex;
		info.assignedIndex = ~0u;
		if (!info.idleReuseKey) // Not registered, or already given work
			return assigned;

		auto it = m_idleReuseProcesses.find(info.idleReuseKey);
		UBA_ASSERT(it != m_idleReuseProcesses.end());
		auto& processes = it->second;
		for (auto pit = processes.begin(); pit != processes.end(); ++pit)
		{
			if (*pit != &info)
				continue;
			processes.erase(pit);
			break;
		}
		if (processes.empty())
			m_idleReuseProcesses.erase(it);
		info.idleReuseKey = 0;
		--m_idleReuseCount;
		return assigned;
	}

	bool Scheduler::AssignToIdleProcess(u32 entryIndex, u64 reuseKey, ExitProcessInfo* preferred)
	{
		SCOPED_FUTEX(m_idleReuseLock, lock);
		auto it = m_idleReuseProcesses.find(reuseKey);
		if (it == m_idleReuseProcesses.end())
			return false;

		// The preferred process is the one placing work during its own hand-off; otherwise the most recently idle one
		auto& processes = it->second;
		auto pit = processes.end() - 1;
		if (preferred && preferred->idleReuseKey == reuseKey)
			for (auto i = processes.begin(); i != processes.end(); ++i)
				if (*i == preferred)
					pit = i;

		ExitProcessInfo& info = **pit;
		processes.erase(pit);
		if (processes.empty())
			m_idleReuseProcesses.erase(it);
		--m_idleReuseCount;
		info.idleReuseKey = 0;
		info.assignedIndex = entryIndex;
		if (info.assignedEvent)
			info.assignedEvent->Set();
		return true;
	}

	u32 Scheduler::TakeAssignedEntry(ExitProcessInfo& info, Event* waitEvent)
	{
		SCOPED_FUTEX(m_idleReuseLock, lock);
		u32 assigned = info.assignedIndex;
		info.assignedIndex = ~0u;
		info.assignedEvent = assigned == ~0u ? waitEvent : nullptr;
		return assigned;
	}

	void Scheduler::RequeueAssignedEntry(u32 entryIndex)
	{
		// Reverses the booking done when the entry was placed, as for a returned process
		SCOPED_FUTEX(m_processEntriesLock, lock);
		ProcessEntry& entry = m_processEntries[entryIndex];
		UBA_ASSERT(entry.runStatus == RunStatus_Running);
		ProcessStartInfo2* info = entry.info;
		m_activeLocalProcessWeight -= info->weight;
		StatsRunning(m_stats, Category_Local, -1, info->weight);
		if (!m_cancelled)
		{
			entry.runStatus = RunStatus_QueuedForRun;
			TransitionStats(entry, StatsState_Ready, info->weight);
			AddToQueue(GetReadyToRunQueue(entry), entryIndex);
			lock.Leave();
			m_updateThreadWakeup.Set();
			return;
		}
		// Cancelled work is skipped like any other cancelled entry
		entry.runStatus = RunStatus_Skipped;
		TransitionStats(entry, StatsState_None, info->weight);
		entry.info = nullptr;
		ProcessLink* firstDependent = entry.firstDependent;
		entry.firstDependent = nullptr;
		lock.Leave();
		UpdateDependents(RunStatus_Skipped, firstDependent, false); // walk outside lock; per-dep re-acquire
		ProcessLink::DeleteAll(firstDependent);
		SkipProcess(entryIndex, *info);
		delete info;
	}

	void Scheduler::WakeIdleReuseProcesses()
	{
		SCOPED_FUTEX(m_idleReuseLock, lock);
		for (auto& kv : m_idleReuseProcesses)
			for (ExitProcessInfo* info : kv.second)
				if (info->assignedEvent)
					info->assignedEvent->Set();
	}

	bool Scheduler::HandleGetNextProcess(Process& process, NextProcessInfo& outNextProcess, u32 prevExitCode, BinaryReader& prevStats, u32 timeoutMs)
	{
		if (!m_enableProcessReuse)
			return false;

		auto& currentStartInfo = process.GetStartInfo();
		const u64 processReuseKey = currentStartInfo.processReuseKey;
		if (processReuseKey == 0)
			return false;
		auto ei = (ExitProcessInfo*)currentStartInfo.userData;
		if (!ei) // If null, process has already exited from some other thread
			return false;

		bool isLocal = !process.IsRemote();

		// A racing local process is booked as remote work, so it exits instead of taking the local hand-off
		if (isLocal && ei->runningCategory != Category_Local)
			return false;

		// Failing to identify the helper means its session is gone, so let it exit rather than guessing the host's own kind
		OperatingSystem os = HostOperatingSystem;
		ProcessorArchitecture arch = HostProcessorArchitecture;
		if (!isLocal && !m_session.GetProcessMachineKind(process, os, arch))
			return false;

		// Registered before ExitProcess readies the dependents and wakes the update thread, so work placed from then on
		// is assigned to this process instead of starting a new one
		if (isLocal)
			RegisterIdleReuseProcess(*ei, processReuseKey);

		// A reused process never exits, so each reuse would otherwise leak another count into the estimate. Both have to precede ExitProcess, which deletes the start info they read
		if (isLocal && ei->startInfo)
		{
			LocalProcessGroupExit(*ei->startInfo, ((ProcessImpl&)process).m_processStats.peakMemory);
			SetProcessAction((ProcessImpl&)process, nullptr);
		}

		// A ProcessReturned that cancels this process before the wasReturned check below waits for this thread to
		// finish before it touches the entry
		ExitProcess(*ei, process, prevExitCode, false);

		ei->startInfo = nullptr;
		ei->processIndex = ~0u;

		{
			SCOPED_CRITICAL_SECTION(m_wasReturnedLock, lock);
			if (ei->wasReturned)
			{
				// Cancelled, so this process takes no more work; anything assigned to it meanwhile goes back to the queue
				lock.Leave();
				if (u32 assigned = UnregisterIdleReuseProcess(*ei); assigned != ~0u)
					RequeueAssignedEntry(assigned);
				return false;
			}
			ei->hasCheckedWasReturned = true;
		}

		u64 startTime = GetTime();
		bool firstWait = true;

		// Local work is assigned to this process by the placement that also starts new processes, which signals here
		Event assignedEvent;
		if (isLocal)
			assignedEvent.Create(EventResetType_Auto);
		auto clearAssignedEvent = MakeGuard([&]() { if (isLocal) { SCOPED_FUTEX(m_idleReuseLock, lock); ei->assignedEvent = nullptr; } });

		while (true)
		{
			u32 indexToRun = ~0u;
			ProcessStartInfo2* newInfo = nullptr;
			if (isLocal)
			{
				indexToRun = TakeAssignedEntry(*ei, &assignedEvent);
				// Placing queued work from this thread too means work for this process is assigned without waiting for the
				// update thread. It is the same placement, preferring this process for work with its key.
				while (indexToRun == ~0u && !m_cancelled && RunQueuedProcess(true, HostOperatingSystem, HostProcessorArchitecture, ei, false))
					indexToRun = TakeAssignedEntry(*ei, &assignedEvent);

				if (indexToRun == ~0u)
				{
					u64 usedTimeMs = TimeToMs(GetTime() - startTime);
					if (usedTimeMs < timeoutMs && !m_cancelled)
					{
						if (firstWait)
						{
							m_session.SetProcessAsIdle((ProcessImpl&)process, prevStats, prevExitCode);
							firstWait = false;
						}
						assignedEvent.IsSet(u32(timeoutMs - usedTimeMs));
						continue;
					}

					// A process is only offered work while its request is open, so nothing waits on one that may not ask
					// again. Assignment and unregistering share a lock, so work assigned up to this point is still taken.
					indexToRun = UnregisterIdleReuseProcess(*ei);
					if (indexToRun == ~0u)
						return false;
				}

				// Assigned before a cancel; skipped rather than started
				if (m_cancelled)
				{
					RequeueAssignedEntry(indexToRun);
					return false;
				}

				// Booked in when it was placed
				SCOPED_FUTEX(m_processEntriesLock, lock);
				newInfo = m_processEntries[indexToRun].info;
			}
			else
			{
				bool memoryBlocked;
				RunStatus prevStatus;
				ProcessLink* skipFirstDependent = nullptr;
				SCOPED_FUTEX(m_processEntriesLock, lock);
				indexToRun = PopProcessNoLock(false, os, arch, prevStatus, processReuseKey, memoryBlocked, skipFirstDependent);
				if (indexToRun == ~0u)
					return false;

				auto& processEntry = m_processEntries[indexToRun];
				newInfo = processEntry.info;
				bool wasSkipped = processEntry.runStatus == RunStatus_Skipped;
				if (!wasSkipped)
				{
					TransitionStats(processEntry, StatsState_Active, newInfo->weight);
					StatsRunning(m_stats, ei->runningCategory, 1, newInfo->weight);
				}
				lock.Leave();

				// If we popped a skip-entry, walk its dependents OUTSIDE the lock now.
				if (skipFirstDependent)
				{
					UpdateDependents(RunStatus_Skipped, skipFirstDependent, false);
					ProcessLink::DeleteAll(skipFirstDependent);
				}

				if (wasSkipped)
				{
					SkipProcess(indexToRun, *newInfo);
					continue;
				}
			}

			auto& si = *newInfo;

			UBA_ASSERT(!isLocal || ei->weight == 0);
			UBA_ASSERT(isLocal || ei->weight == si.weight); // TOOD: Support different weights?

			ei->startInfo = newInfo;
			ei->processIndex = indexToRun;
			ei->weight = si.weight;

			if (isLocal)
			{
				UpdatePredictedMemoryUsage(si);
				m_memoryWatchdog.ProcessStart(GetMemoryAction(&si));
				// A stale action would spend the next tick charging the new work to the group it left
				SetProcessAction((ProcessImpl&)process, &si);
			}

			StringBuffer<> temp;
			const tchar* logFile = m_session.FixLogFile(si.logFile, temp, si.arguments, process.GetId());

			outNextProcess.arguments = si.arguments;
			outNextProcess.workingDir = si.workingDir;
			outNextProcess.description = si.description;
			outNextProcess.logFile = logFile;
			outNextProcess.breadcrumbs = si.breadcrumbs;

			if (*si.overlayFiles || *si.overlayDirs)
			{
				outNextProcess.overlayFiles.resize(16*1024);
				DirectoryTableOverlay overlay;
				overlay.committed = u32(outNextProcess.overlayFiles.size());
				overlay.memory = outNextProcess.overlayFiles.data();
				if (!m_session.PopulateOverlayFiles(overlay, si.overlayFilesStr) || !m_session.PopulateOverlayDirs(overlay, si.overlayDirsStr))
				{
					ProcessHandle failed(new SkippedProcess(si, 44325)); // Same failure code as initial overlay population

					// Booked in above and out without ever running, ahead of the ExitProcess that deletes si
					if (isLocal)
					{
						LocalProcessGroupExit(si, 0);
						SetProcessAction((ProcessImpl&)process, nullptr);
					}

					// Back to idle before the failed entry's dependents are readied
					if (isLocal)
						RegisterIdleReuseProcess(*ei, processReuseKey);
					ExitProcess(*ei, *failed.m_process, 44325, false);
					ei->startInfo = nullptr;
					ei->processIndex = ~0u;
					outNextProcess.overlayFiles.clear();
					continue;
				}
				outNextProcess.overlayFiles.resize(overlay.size);
			}

			#if UBA_DEBUG
			auto PrepPath = [this](StringBufferBase& out, const ProcessStartInfo& psi)
				{
					if (IsAbsolutePath(psi.application))
						FixPath(psi.application, nullptr, 0, out);
					else
						m_session.GetSearchPathCache().SearchPathForFile(m_session.GetLogger(), out, ToView(psi.application), ToView(psi.workingDir), {});
				};
			StringBuffer<> temp1;
			StringBuffer<> temp2;
			PrepPath(temp1, currentStartInfo);
			PrepPath(temp2, si);
			UBA_ASSERTF(temp1.Equals(temp2.data), TC("%s vs %s"), temp1.data, temp2.data);
			#endif
			return true;
		}
	}

	void Scheduler::ExitProcess(ExitProcessInfo& info, Process& process, u32 exitCode, bool fromCache)
	{
		auto si = info.startInfo;
		if (!si)
			return;

		ProcessHandle ph;
		ph.m_process = &process;

		ProcessExitedResponse exitedResponse = ProcessExitedResponse_None;
		if (auto func = si->exitedFunc)
			func(si->userData, ph, exitedResponse);

		bool isDone = exitedResponse == ProcessExitedResponse_None;

		// Capture under lock; call UpdateDependents on these AFTER lock.Leave so the long
		// per-dependent walk doesn't hold this lock — the bulk of scheduler contention.
		ProcessLink* firstDependent = nullptr;
		RunStatus depRunStatus = RunStatus_QueuedForRun;
		bool depHadCacheHit = false;

		{
			SCOPED_FUTEX(m_processEntriesLock, lock);
			u32 entryIndex = info.processIndex;
			auto& entry = m_processEntries[entryIndex];
			if (isDone)
			{
				// hadCacheHit: if cacheStatus is Downloading or beyond, the hit was already confirmed and
				// UpdateSpeculativeDependentsOnCacheHit already fired — don't double-decrement.
				depHadCacheHit = (entry.cacheStatus >= CacheStatus_QueuedForDownload);
				entry.runStatus = exitCode == 0 ? RunStatus_Success : RunStatus_Failed;
				firstDependent = entry.firstDependent;
				entry.firstDependent = nullptr;
				depRunStatus = entry.runStatus;
				if (!fromCache)
					StatsRunning(m_stats, info.runningCategory, -1, si->weight);
				TransitionStats(entry, StatsState_None, si->weight);
				entry.info = nullptr;
			}
			else
			{
				entry.canDetour = exitedResponse != ProcessExitedResponse_RerunNative;
				if (fromCache)
				{
					UBA_ASSERT(entry.cacheStatus == CacheStatus_Downloading);
					entry.cacheStatus = CacheStatus_Failed; // A rejected hit reruns as a cache miss
				}
				else
				{
					UBA_ASSERT(entry.cacheStatus == CacheStatus_Failed);
					entry.runStatus = RunStatus_QueuedForRun;
					StatsRunning(m_stats, info.runningCategory, -1, si->weight);
				}
				QueueRerunNoLock(entry, entryIndex, si->weight, !fromCache && info.runningCategory != Category_Local);
			}

			if (fromCache)
			{
				if (isDone)
					entry.cacheStatus = CacheStatus_Success;
				AtomicStatsAdd(m_stats.activeCacheQueries, -1);
			}
			else if (info.runningCategory == Category_Local)
			{
				m_activeLocalProcessWeight -= info.weight;
				info.weight = 0;
			}
		} // lock released — entry reference is invalid after this since vector can realloc

		// Walk dependents OUTSIDE the lock. Per-dep re-acquire keeps each transition atomic
		// while letting other threads make progress between dependents.
		if (firstDependent)
			UpdateDependents(depRunStatus, firstDependent, depHadCacheHit);

		m_updateThreadWakeup.Set();

		if (isDone)
		{
			ProcessLink::DeleteAll(firstDependent);

			if (exitCode != 0)
			{
				++m_errorCount;
				UpdateQueueCounter();
			}

			bool writeTracked = m_writeTrackedInputs;
			bool writeToCache = m_writeToCache && exitCode == 0 && process.GetExecutionType() != ProcessExecutionType_FromCache;

			if (writeTracked || writeToCache)
			{
				Vector<u8> inputs;
				Vector<u8> outputs;
				CreateCacheInputsAndOutputs(inputs, outputs, *si, process);

				if (writeTracked)
					WriteTrackedInputs(inputs,outputs, process);

				// This does only work if build step actually always write. Many tools read and check if file looks ok and in that case don't write
				// So this is not a reliable approach..
				if (writeToCache)
				{
					CacheClient& cacheClient = *m_cacheClients[0];
					if (!cacheClient.WriteToCache(si->cacheBucketId, *si, inputs.data(), inputs.size(), outputs.data(), outputs.size(), nullptr, 0, process.GetId()))
						m_session.GetLogger().Info(TC("Failed to write %s to cache"), si->GetDescription());
				}
			}
			// Need to be called after cache write in order to prevent IsEmpty from returning true
			FinishProcess(info.processIndex, ph);

			delete si;
		}

		ph.m_process = nullptr;
	}

	void Scheduler::QueueRerunNoLock(ProcessEntry& entry, u32 entryIndex, float weight, bool ranRemote)
	{
		TransitionStats(entry, StatsState_None, weight); // Leave the old category's bucket before the category can change

		// SkipAllQueued misses an entry whose exit callback is running, and a cancelled scheduler never pops the run queues
		if (m_cancelled || entry.shouldSkip)
		{
			AddToQueue(m_readyToSkip, entryIndex);
			return;
		}

		// A remote failure retries on the host to rule out the remote environment, and a native rerun can only run on the host.
		// Anything else keeps its category so a helper can take it when the host is busy or short on memory
		if (ranRemote || !entry.canDetour)
			entry.category = Category_Local;

		TransitionStats(entry, StatsState_Ready, weight);
		AddToQueue(GetReadyToRunQueue(entry), entryIndex); // After the category change, or a helper could take a host-only rerun
	}

	void Scheduler::SkipProcess(u32 processIndex, ProcessStartInfo2& info)
	{
		ProcessHandle ph(new SkippedProcess(info, ProcessCancelExitCode));
		ProcessExitedResponse exitedResponse = ProcessExitedResponse_None;
		if (auto func = info.exitedFunc)
			func(info.userData, ph, exitedResponse);
		UBA_ASSERT(exitedResponse == ProcessExitedResponse_None);
		FinishProcess(processIndex, ph);
		m_updateThreadWakeup.Set();
	}

	void Scheduler::UpdateStatusHitMissCount()
	{
		StringBuffer<> str;
		str.Appendf(TC("Hits %u Misses %u"), m_cacheHitCount.load(), m_cacheMissCount.load());
		m_session.GetTrace().StatusUpdate(1, 6, str, LogEntryType_Info);
	}

	void Scheduler::UpdateQueueCounter()
	{
		m_session.UpdateProgress(m_totalProcesses, m_finishedProcesses, m_errorCount);
	}

	// w is per process, so it takes the count's sign
	#define UBA_STATS_SWITCH(field) \
		w *= float(d); \
		switch (cat) { \
		case Category_Local:                      AtomicStatsAdd(s.field##LocalCount, d);                       AtomicStatsAdd(s.field##LocalWeight, w);                       return; \
		case Category_Remote:                     AtomicStatsAdd(s.field##RemoteCount, d);                      AtomicStatsAdd(s.field##RemoteWeight, w);                      return; \
		case Category_RemoteCrossArch:            AtomicStatsAdd(s.field##RemoteCrossArchCount, d);             AtomicStatsAdd(s.field##RemoteCrossArchWeight, w);             return; \
		case Category_RemoteCrossPlatform:        AtomicStatsAdd(s.field##RemoteCrossPlatformCount, d);         AtomicStatsAdd(s.field##RemoteCrossPlatformWeight, w);         return; \
		case Category_RemoteCrossArchAndPlatform: AtomicStatsAdd(s.field##RemoteCrossArchAndPlatformCount, d);  AtomicStatsAdd(s.field##RemoteCrossArchAndPlatformWeight, w);  return; \
		default: return; }

	void Scheduler::StatsActive(SchedulerStats& s, Category cat, int d, float w) { UBA_STATS_SWITCH(active)   }
	void Scheduler::StatsReady(SchedulerStats& s, Category cat, int d, float w) { UBA_STATS_SWITCH(ready)    }
	void Scheduler::StatsPending(SchedulerStats& s, Category cat, int d, float w) { UBA_STATS_SWITCH(pending) }
	void Scheduler::StatsRunning(SchedulerStats& s, Category cat, int d, float w) { UBA_STATS_SWITCH(running)  }
	#undef UBA_STATS_SWITCH


	void Scheduler::TransitionStats(ProcessEntry& entry, StatsState newState, float weight)
	{
		switch (entry.statsState)
		{
		case StatsState_Pending: StatsPending(m_stats, entry.category, -1, weight); break;
		case StatsState_Ready:   StatsReady  (m_stats, entry.category, -1, weight); break;
		case StatsState_Active:  StatsActive (m_stats, entry.category, -1, weight); break;
		default: break;
		}
		entry.statsState = newState;
		switch (newState)
		{
		case StatsState_Pending: StatsPending(m_stats, entry.category, 1, weight); break;
		case StatsState_Ready:   StatsReady  (m_stats, entry.category, 1, weight); break;
		case StatsState_Active:  StatsActive (m_stats, entry.category, 1, weight); break;
		default: break;
		}
	}

	void Scheduler::FinishProcess(u32 processIndex, const ProcessHandle& handle)
	{
		++m_finishedProcesses;
		UpdateQueueCounter();
		if (m_processFinished)
			m_processFinished(processIndex, handle);
	}

	void Scheduler::CreateCacheInputsAndOutputs(Vector<u8>& outInputs, Vector<u8>& outOutputs, ProcessStartInfo2& info, Process& process)
	{
		auto writeString = [](Vector<u8>& v, u64& p, StringView str)
			{
				if (p + 1024 > v.size())
					v.resize(p + 1024);
				BinaryWriter w(v.data(), p, v.size());
				w.WriteString(str);
				p = w.GetPosition();
			};

		u64 writePosOutputs = 0;
		Set<TString> handledFiles;
		auto writeOutput = [&](TString&& str)
			{
				auto res = handledFiles.emplace(std::move(str));
				if (!res.second)
					return;
				writeString(outOutputs, writePosOutputs, *res.first);
			};

		auto& outputs = process.GetTrackedOutputs();
		BinaryReader outputsReader(outputs.data(), 0, outputs.size());
		while (outputsReader.GetLeft())
			writeOutput(outputsReader.ReadString());

		if (auto ko = (const tchar*)info.knownOutputs)
			while (*ko)
			{
				StringView kov = ToView(ko);
				writeOutput(kov.ToString());
				ko += kov.count + 1;
			}

		outOutputs.resize(writePosOutputs);

		// Adding inputs. Note, inputs can't also be outputs.
		u64 writePosInputs = 0;
		auto writeInput = [&](TString&& str)
			{
				auto res = handledFiles.emplace(std::move(str));
				if (!res.second)
					return;
				#if PLATFORM_WINDOWS
				if (StringView(*res.first).Contains(TCV("api-ms-win-")) || StringView(*res.first).Contains(TCV("tzres.dll")))
					return;
				#endif
				writeString(outInputs, writePosInputs, *res.first);
			};

		auto& inputs = process.GetTrackedInputs();
		outInputs.reserve(inputs.size());
		BinaryReader inputsReader(inputs.data(), 0, inputs.size());
		while (inputsReader.GetLeft())
			writeInput(inputsReader.ReadString());

		if (auto ki = (const tchar*)info.knownInputs)
			while (*ki)
			{
				StringView kiv = ToView(ki);
				writeInput(kiv.ToString());
				ki += kiv.count + 1;
			}

		outInputs.resize(writePosInputs);
	}

	void Scheduler::WriteTrackedInputs(const Vector<u8>& inputs, const Vector<u8>& outputs, Process& process)
	{
		static int counter = 0;
		StringBuffer<> inputsFile;
		inputsFile.Append(m_session.GetSessionDir()).Append(TCV("inputs")).EnsureEndsWithSlash();
		static u32 processId = 1; // TODO: This should be done in a better way.. or not at all?
		GenerateNameForProcess(inputsFile, process.GetStartInfo().arguments, ++processId);
		inputsFile.Append(TCV(".log"));
		FileAccessor f(m_session.GetLogger(), inputsFile.data);
		auto writeLine = [&](StringView str)
			{
				u8 buffer[1024];
				BinaryWriter writer(buffer, 0, sizeof(buffer));
				writer.WriteUtf8String(str.data, str.count);
				writer.WriteByte('\n');
				f.Write(buffer, writer.GetPosition());
			};
		auto writeLines = [&](const Vector<u8>& files)
			{
				BinaryReader intputReader(files.data(), 0, files.size());
				while (intputReader.GetLeft())
				{
					StringBuffer<> file;
					intputReader.ReadString(file);
					writeLine(file);
				}
			};
		if (f.CreateWrite())
		{
			writeLine(TCV("Inputs:"));
			writeLines(inputs);
			writeLine(TCV(""));
			writeLine(TCV("Outputs:"));
			writeLines(outputs);
			writeLine(TCV(""));

			f.Close();
		}
	}

	void Scheduler::KillNewestLocalProcess(StringView reason)
	{
		ProcessHandle ph;

		// Kill racing processes first and then newest
		
		SCOPED_FUTEX(m_racingProcessesLock, lock);
		for (auto i=m_racingProcesses.rbegin();i!=m_racingProcesses.rend(); ++i)
		{
			if (i->HasExited())
				continue;
			ph = *i;
			break;
		}
		
		if (!ph.IsValid())
		{
			ph = m_session.GetNewestLocalProcess();
			if (!ph.IsValid())
				return;
		}

		m_session.GetTrace().SchedulerKillProcess(ph.GetId(), reason);

		u64 startTime = GetTime();
		if (ProcessReturned(*ph.m_process, true))
			m_session.GetLogger().Info(TC("Killed process %s (%s) - %s"), ph.GetStartInfo().GetDescription(), TimeToText(GetTime() - startTime).str, reason.data);
	}

	void Scheduler::ThreadRacingCheckLoop()
	{
		u32 timeoutMs = 0;
		while (!m_racingThreadEvent.IsSet(timeoutMs))
		{
			timeoutMs = 1000;

			if (m_activeLocalProcessWeight + m_activeRacingProcessWeight <= m_maxRacingWeight)
				continue;

			SCOPED_FUTEX(m_racingProcessesLock, lock);
			for (auto i=m_racingProcesses.rbegin();i!=m_racingProcesses.rend(); ++i)
			{
				if (i->HasExited())
					continue;
				ProcessHandle ph = *i;
				m_session.GetTrace().SchedulerKillProcess(ph.GetId(), TCV("race"));
				u64 startTime = GetTime();
				if (!ProcessReturned(*ph.m_process, true))
					continue;
				m_session.GetLogger().Debug(TC("Killed process %s (%s) - Too many racing processes"), ph.GetStartInfo().GetDescription(), TimeToText(GetTime() - startTime).str);
				timeoutMs = 5;
				break;
			}
		}
	}

	MemoryProcessId Scheduler::GetMemoryProcessId(ProcessImpl& process)
	{
		return { process.m_nativeProcessId, process.m_nativeProcessCreationTime };
	}

	MemoryAction Scheduler::GetMemoryAction(ProcessStartInfo2* info)
	{
		if (!info)
			return {};
		return { info->memoryGroupId, info->predictedMemoryUsage, &info->pendingReserve };
	}

	void Scheduler::NativeProcessCreated(ProcessImpl& process)
	{
		auto ei = (ExitProcessInfo*)process.m_startInfo.userData;

		// A detoured child has no exit info of its own
		if (!ei)
		{
			process.m_startInfo.userData = &m_memoryWatchdog;
			process.m_startInfo.exitedFunc = [](void* userData, const ProcessHandle& handle, ProcessExitedResponse& response)
				{
					auto& watchdog = *(MemoryWatchdog*)userData;
					watchdog.UntrackProcess(GetMemoryProcessId(*(ProcessImpl*)handle.m_process));
				};
		}

		m_memoryWatchdog.TrackProcess(GetMemoryProcessId(process), &process.m_processStats.peakMemory, GetMemoryAction(ei ? ei->startInfo : nullptr), ei != nullptr, ei);
	}

	void Scheduler::UpdatePredictedMemoryUsage(ProcessStartInfo2& info)
	{
		if (info.hasUpdatedPredictedMemoryUsage)
			return;

		// Prefer the callback so callers that don't know the estimate at enqueue time can supply it lazily.
		if (m_predictedMemoryFunc)
			if (u64 predicted = m_predictedMemoryFunc(info.userData))
				info.predictedMemoryUsage = predicted;

		info.hasUpdatedPredictedMemoryUsage = true;
	}

	bool Scheduler::LocalProcessOkToSpawn(u32 runningLocalCount, u64 predictedMemoryUsage)
	{
		bool okToSpawn = m_memoryWatchdog.OkToSpawn(runningLocalCount, 0, predictedMemoryUsage);
		m_memoryWatchdog.SetSpawningDelayed(!okToSpawn);
		return okToSpawn;
	}

	// A null info means the reuse path already booked the last action out, which leaves only the tracking to end
	void Scheduler::LocalProcessExit(ProcessStartInfo2* info, const ProcessHandle& handle)
	{
		// The cache and skip paths hand over a Process that is not a ProcessImpl, so nothing may be read off the handle. The action was still booked in before either of them decided not to run it
		ProcessExecutionType executionType = handle.m_process->GetExecutionType();
		if (executionType == ProcessExecutionType_FromCache || executionType == ProcessExecutionType_Skipped)
		{
			if (info)
				LocalProcessGroupExit(*info, 0);
			return;
		}

		auto& impl = *(ProcessImpl*)handle.m_process;
		if (info)
			LocalProcessGroupExit(*info, impl.m_processStats.peakMemory);
		m_memoryWatchdog.UntrackProcess(GetMemoryProcessId(impl));
	}

	void Scheduler::LocalProcessGroupExit(ProcessStartInfo2& info, u64 processPeakMemory)
	{
		m_memoryWatchdog.ProcessGroupExit(GetMemoryAction(&info), processPeakMemory);
	}

	void Scheduler::SetProcessAction(ProcessImpl& process, ProcessStartInfo2* info)
	{
		m_memoryWatchdog.SetProcessAction(GetMemoryProcessId(process), GetMemoryAction(info));
	}

	bool Scheduler::EnqueueFromFile(const tchar* yamlFilename, const Function<void(EnqueueProcessInfo&)>& enqueued)
	{
		auto& logger = m_session.GetLogger();

		TString app;
		TString arg;
		TString dir;
		TString desc;
		TString knownInputsFile;
		TString commonKnownInputsFile;
		bool allowDetour = true;
		bool allowRemote = true;
		float weight = 1.0f;
		u32 cacheBucket = 0;
		u64 memoryGroup = 0; // Parse's u32 overload saturates at 0xFFFFFFFF instead of failing, which collapsed every group above that into one
		Vector<u32> deps;
		RootsHandle rootsHandle = 0;
		TString cachedKnownInputsFile;
		Vector<tchar> cachedKnownInputs;
		Vector<TString> tempKnownInputs;
		u32 cachedKnownInputsCount = 0;

		ProcessStartInfo si;

		auto enqueueProcess = [&]()
			{
				if (!knownInputsFile.empty() && knownInputsFile != cachedKnownInputsFile)
				{
					cachedKnownInputs.clear();
					cachedKnownInputsCount = 0;
					tempKnownInputs.clear();
					u64 totalSize = 0;
					if (!ReadLines(logger, knownInputsFile.c_str(), [&](const TString& knownInput)
						{
							u64 newTotalSize = totalSize + knownInput.size() + 1;
							if ((newTotalSize + 1) * sizeof(tchar) > 64*1024)
								return true;
							tempKnownInputs.push_back(knownInput);
							totalSize = newTotalSize;
							return true;
						}))
						return false;

					if (totalSize)
					{
						cachedKnownInputs.resize(totalSize + 1);
						cachedKnownInputs[totalSize] = 0;
						cachedKnownInputsCount = u32(tempKnownInputs.size());

						u64 writePos = 0;
						for (auto& file : tempKnownInputs)
						{
							memcpy(cachedKnownInputs.data() + writePos, file.c_str(), (file.size() + 1) * sizeof(tchar));
							writePos += file.size() + 1;
						}
					}
					cachedKnownInputsFile = knownInputsFile;
				}

				si.application = app.c_str();
				si.arguments = arg.c_str();
				si.workingDir = dir.c_str();
				si.description = desc.c_str();
				si.rootsHandle = rootsHandle;

				#if UBA_DEBUG
				StringBuffer<> logFile;
				if (true)
				{
					static u32 processId = 1; // TODO: This should be done in a better way.. or not at all?
					GenerateNameForProcess(logFile, si.arguments, ++processId);
					logFile.Append(TCV(".log"));
					si.logFile = logFile.data;
				};
				#endif

				EnqueueProcessInfo info { si };
				info.dependencies = deps.data();
				info.dependencyCount = u32(deps.size());
				info.canDetour = allowDetour;
				info.canExecuteRemotely = allowRemote;
				info.weight = weight;
				info.cacheBucketId = cacheBucket;
				info.memoryGroupId = memoryGroup;
				if (!knownInputsFile.empty() && cachedKnownInputsCount)
				{
					info.knownInputs = cachedKnownInputs.data();
					info.knownInputsBytes = u32(cachedKnownInputs.size() * sizeof(tchar));
					info.knownInputsCount = cachedKnownInputsCount;
				}
				if (enqueued)
					enqueued(info);
				EnqueueProcess(info);
				app.clear();
				arg.clear();
				dir.clear();
				desc.clear();
				knownInputsFile.clear();
				deps.clear();
				allowDetour = true;
				allowRemote = true;
				weight = 1.0f;
				cacheBucket = 0;
				memoryGroup = 0;
				rootsHandle = 0;
				return true;
			};

		enum InsideArray
		{
			InsideArray_None,
			InsideArray_CacheRoots,
			InsideArray_Processes,
		};

		InsideArray insideArray = InsideArray_None;

		auto readLine = [&](const TString& line)
			{
				const tchar* keyStart = line.c_str();
				while (*keyStart && *keyStart == ' ')
					++keyStart;
				if (!*keyStart)
					return true;
				u32 indentation = u32(keyStart - line.c_str());

				if (insideArray != InsideArray_None && !indentation)
					insideArray = InsideArray_None;

				StringBuffer<32> key;
				const tchar* valueStart = nullptr;

				if (*keyStart == '-')
				{
					UBA_ASSERT(insideArray != InsideArray_None);
					valueStart = keyStart + 2;
				}
				else
				{
					const tchar* colon = TStrchr(keyStart, ':');
					if (!colon)
						return false;
					key.Append(keyStart, colon - keyStart);
					valueStart = colon + 1;
					while (*valueStart && *valueStart == ' ')
						++valueStart;
				}

				switch (insideArray)
				{
				case InsideArray_None:
				{
					if (key.Equals(TCV("environment")))
					{
						#if PLATFORM_WINDOWS
						SetEnvironmentVariable(TC("PATH"), valueStart);
						#endif
						return true;
					}
					if (key.Equals(TCV("knowninputsfile")))
					{
						commonKnownInputsFile = valueStart;
						return true;
					}
					if (key.Equals(TCV("title")))
					{
						StringView title = ToView(valueStart);
						if (title.count >= 2 && (title.data[0] == '"' || title.data[0] == '\'') && title.data[title.count - 1] == title.data[0])
							title = StringView(title.data + 1, title.count - 2);
						m_session.GetTrace().TitleUpdate(title);
						return true;
					}
					if (key.Equals(TCV("cacheroots")))
					{
						insideArray = InsideArray_CacheRoots;
						return true;
					}
					if (key.Equals(TCV("processes")))
					{
						insideArray = InsideArray_Processes;
						return true;
					}
					return true;
				}
				case InsideArray_CacheRoots:
				{
					auto& rootPaths = *m_rootPaths.emplace_back(new RootPaths());
					if (Equals(valueStart, TC("SystemRoots")))
						rootPaths.RegisterSystemRoots(logger);
					else
						rootPaths.RegisterRoot(logger, valueStart);
					return true;
				}
				case InsideArray_Processes:
				{
					if (*keyStart == '-')
					{
						keyStart += 2;
						if (!app.empty())
							if (!enqueueProcess())
								return false;
					}

					if (key.Equals(TCV("app")))
						app = valueStart;
					else if (key.Equals(TCV("arg")))
						arg = valueStart;
					else if (key.Equals(TCV("dir")))
						dir = valueStart;
					else if (key.Equals(TCV("desc")))
						desc = valueStart;
					else if (key.Equals(TCV("knowninputsfile")))
						knownInputsFile = valueStart;
					else if (key.Equals(TCV("detour")))
						allowDetour = !Equals(valueStart, TC("false"));
					else if (key.Equals(TCV("remote")))
						allowRemote = !Equals(valueStart, TC("false"));
					else if (key.Equals(TCV("weight")))
						StringBuffer<32>(valueStart).Parse(weight);
					else if (key.Equals(TCV("cache")))
						StringBuffer<32>(valueStart).Parse(cacheBucket);
					else if (key.Equals(TCV("memgroup")))
						StringBuffer<32>(valueStart).Parse(memoryGroup);
					else if (key.Equals(TCV("dep")))
					{
						const tchar* depStart = TStrchr(valueStart, '[');
						if (!depStart)
							return false;
						++depStart;
						StringBuffer<32> depStr;
						for (const tchar* it = depStart; *it; ++it)
						{
							if (*it != ']' && *it != ',')
							{
								if (*it != ' ')
									depStr.Append(*it);
								continue;
							}
							u32 depIndex;
							if (!depStr.Parse(depIndex))
								return false;
							depStr.Clear();
							deps.push_back(depIndex);

							if (!*it)
								break;
							depStart = it + 1;
						}
					}
					else if (key.Equals(TCV("vfs")))
					{
						const tchar* depStart = TStrchr(valueStart, '[');
						if (!depStart)
							return false;
						const tchar* it = depStart + 1;
						StackBinaryWriter<8*1024> buffer;
						while (true)
						{
							const tchar* vfsStart = it;
							while (*it != ';')
								++it;
							buffer.WriteByte(0);
							buffer.WriteString(vfsStart, it - vfsStart);
							++it;
							const tchar* localStart = it;
							while (*it != ',' && *it != ']')
								++it;
							buffer.WriteString(localStart, it - localStart);
							if (*it == ']')
								break;
							++it;
							if (*it == ' ')
								++it;
						}
						rootsHandle = m_session.RegisterRoots(buffer.GetData(), buffer.GetPosition());
					}
					return true;
				}
				}
				return true;
			};

		if (!ReadLines(logger, yamlFilename, readLine))
			return false;

		if (!commonKnownInputsFile.empty())
		{
			Vector<TString> commonKnownInputs;
			if (!ReadLines(logger, commonKnownInputsFile.c_str(), [&](const TString& knownInput)
				{
					commonKnownInputs.push_back(knownInput);
					return true;
				}))
				return false;
			m_session.SetCommonKnownInputs(std::move(commonKnownInputs));
		}

		if (!app.empty())
			if (!enqueueProcess())
				return false;

		return true;
	}

	bool Scheduler::RunWithReleasedProcessWeight(Process& process, const Function<bool()>& run)
	{
		const auto& info = process.GetStartInfo();
		// Sessions may also run processes directly, whose userData belongs to the caller.
		if (info.exitedFunc != ProcessExitedCallback) 
			return run();
		auto& exitInfo = *(ExitProcessInfo*)info.userData;
		if (exitInfo.scheduler != this)
			return run();
		const float weight = exitInfo.weight;

		SCOPED_FUTEX(m_processEntriesLock, lock);
		m_activeLocalProcessWeight -= weight;
		lock.Leave();

		m_updateThreadWakeup.Set();
		bool res = run();

		SCOPED_FUTEX(m_processEntriesLock, lock2);
		m_activeLocalProcessWeight += weight;

		return res;
	}

	void Scheduler::ProcessExitedCallback(void* userData, const ProcessHandle& handle, ProcessExitedResponse& response)
	{
		auto& info = *(ExitProcessInfo*)userData;
		info.scheduler->ProcessExited(&info, handle);
	}

}
