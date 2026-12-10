// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Stats/Stats.h"
#include "Tasks/Task.h"

#include <atomic>

// Fix for older Windows Kits:
// error C2040 : 'HLOG' : '_HLOG' differs in levels of indirection from 'PDH_HLOG'
#ifndef _LMHLOGDEFINED_
#define _LMHLOGDEFINED_
typedef struct _HLOG {
	DWORD time;
	DWORD last_flags;
	DWORD offset;
	DWORD rec_offset;
} HLOG, *PHLOG, *LPHLOG;
#endif

#ifndef PROCESSOR_POWER_INFORMATION
typedef struct _PROCESSOR_POWER_INFORMATION {
	ULONG Number;
	ULONG MaxMhz;
	ULONG CurrentMhz;
	ULONG MhzLimit;
	ULONG MaxIdleState;
	ULONG CurrentIdleState;
} PROCESSOR_POWER_INFORMATION, * PPROCESSOR_POWER_INFORMATION;
#endif

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <pdh.h>
#include <pdhmsg.h>
#include <powrprof.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

#pragma comment(lib, "pdh")
#pragma comment(lib, "PowrProf.lib")

DEFINE_LOG_CATEGORY_STATIC(LogWindowsStats, Log, Log);

DECLARE_STATS_GROUP(TEXT("Windows CPU stats"), STATGROUP_WindowsCPU, STATCAT_Advanced);
CSV_DEFINE_CATEGORY(WindowsCPU, true);

DECLARE_DWORD_COUNTER_STAT(TEXT("Num Frequency Groups"), STAT_WinNumFreqGroups, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Num CPU Cores"), STAT_WinNumCPUCores, STATGROUP_WindowsCPU);

DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 0: Max frequency (MHz)"), STAT_WinFreqGroup0MaxFrequency, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 0: Current frequency (MHz)"), STAT_WinFreqGroup0CurrentFrequency, STATGROUP_WindowsCPU);
DECLARE_FLOAT_COUNTER_STAT(TEXT("Freq Group 0: Current frequency (% from Max)"), STAT_WinFreqGroup0CurrentFrequencyPercentage, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 0: Num Cores"), STAT_WinFreqGroup0NumCores, STATGROUP_WindowsCPU);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqMHzGroup0);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqPercentageGroup0);

DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 1: Max frequency (MHz)"), STAT_WinFreqGroup1MaxFrequency, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 1: Current frequency (MHz)"), STAT_WinFreqGroup1CurrentFrequency, STATGROUP_WindowsCPU);
DECLARE_FLOAT_COUNTER_STAT(TEXT("Freq Group 1: Current frequency (% from Max)"), STAT_WinFreqGroup1CurrentFrequencyPercentage, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 1: Num Cores"), STAT_WinFreqGroup1NumCores, STATGROUP_WindowsCPU);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqMHzGroup1);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqPercentageGroup1);

DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 2: Max frequency (MHz)"), STAT_WinFreqGroup2MaxFrequency, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 2: Current frequency (MHz)"), STAT_WinFreqGroup2CurrentFrequency, STATGROUP_WindowsCPU);
DECLARE_FLOAT_COUNTER_STAT(TEXT("Freq Group 2: Current frequency (% from Max)"), STAT_WinFreqGroup2CurrentFrequencyPercentage, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 2: Num Cores"), STAT_WinFreqGroup2NumCores, STATGROUP_WindowsCPU);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqMHzGroup2);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqPercentageGroup2);

DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 3: Max frequency (MHz)"), STAT_WinFreqGroup3MaxFrequency, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 3: Current frequency (MHz)"), STAT_WinFreqGroup3CurrentFrequency, STATGROUP_WindowsCPU);
DECLARE_FLOAT_COUNTER_STAT(TEXT("Freq Group 3: Current frequency (% from Max)"), STAT_WinFreqGroup3CurrentFrequencyPercentage, STATGROUP_WindowsCPU);
DECLARE_DWORD_COUNTER_STAT(TEXT("Freq Group 3: Num Cores"), STAT_WinFreqGroup3NumCores, STATGROUP_WindowsCPU);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqMHzGroup3);
CSV_DEFINE_STAT(WindowsCPU, CPUFreqPercentageGroup3);

#if CSV_PROFILER_STATS
#define CSV_STAT_PTR(StatName) &_GCsvStat_##StatName
#define CSV_CUSTOM_STAT_DEFINED_BY_PTR(StatPtr,Value,Op) FCsvProfiler::RecordCustomStat(StatPtr->Name, StatPtr->CategoryIndex, Value, Op);
static FCsvDeclaredStat* GCPUFreqStats[] = {
	CSV_STAT_PTR(CPUFreqMHzGroup0),
	CSV_STAT_PTR(CPUFreqMHzGroup1),
	CSV_STAT_PTR(CPUFreqMHzGroup2),
	CSV_STAT_PTR(CPUFreqMHzGroup3)
};
static FCsvDeclaredStat* GCPUFreqPercentageStats[] = {
	CSV_STAT_PTR(CPUFreqPercentageGroup0),
	CSV_STAT_PTR(CPUFreqPercentageGroup1),
	CSV_STAT_PTR(CPUFreqPercentageGroup2),
	CSV_STAT_PTR(CPUFreqPercentageGroup3)
};
#undef CSV_STAT_PTR
#else
#define CSV_CUSTOM_STAT_DEFINED_BY_PTR(StatPtr,Value,Op)
#endif

static float GWindowsCPUStatsUpdateRate = 0.100f;
static FAutoConsoleVariableRef CVarWindowsCollectCPUStatsRate(
	TEXT("Windows.CPUStatsUpdateRate"),
	GWindowsCPUStatsUpdateRate,
	TEXT("Update rate in seconds for collecting CPU Stats (Default: 0.1)\n")
	TEXT("0 to disable."),
	ECVF_Default);

#if CSV_PROFILER || STATS
namespace UE::Windows
{
	constexpr uint32 MaxFrequencyGroupStats = 4;

	struct FCPUStatValues
	{
		struct FFrequencyGroupStats
		{
			int CoreCount = 0;
			int MaxFrequency = 0;
			int CurrentFrequency = 0;
		};
		int NumFrequencyGroups = 0;
		int NumCPUCores = 0;
		FFrequencyGroupStats FrequencyGroupStats[MaxFrequencyGroupStats];

#if STATS
		static inline const FName WindowsFrequencyGroupMaxFreqStats[] = {
			GET_STATFNAME(STAT_WinFreqGroup0MaxFrequency),
			GET_STATFNAME(STAT_WinFreqGroup1MaxFrequency),
			GET_STATFNAME(STAT_WinFreqGroup2MaxFrequency),
			GET_STATFNAME(STAT_WinFreqGroup3MaxFrequency),
		};
		static inline const FName WindowsFrequencyGroupCurrentFreqStats[] = {
			GET_STATFNAME(STAT_WinFreqGroup0CurrentFrequency),
			GET_STATFNAME(STAT_WinFreqGroup1CurrentFrequency),
			GET_STATFNAME(STAT_WinFreqGroup2CurrentFrequency),
			GET_STATFNAME(STAT_WinFreqGroup3CurrentFrequency),
		};
		static inline const FName WindowsFrequencyGroupCurrentFreqPercentageStats[] = {
			GET_STATFNAME(STAT_WinFreqGroup0CurrentFrequencyPercentage),
			GET_STATFNAME(STAT_WinFreqGroup1CurrentFrequencyPercentage),
			GET_STATFNAME(STAT_WinFreqGroup2CurrentFrequencyPercentage),
			GET_STATFNAME(STAT_WinFreqGroup3CurrentFrequencyPercentage),
		};
		static inline const FName WindowsFrequencyGroupNumCoresStats[] = {
			GET_STATFNAME(STAT_WinFreqGroup0NumCores),
			GET_STATFNAME(STAT_WinFreqGroup1NumCores),
			GET_STATFNAME(STAT_WinFreqGroup2NumCores),
			GET_STATFNAME(STAT_WinFreqGroup3NumCores),
		};
#endif

		void PushStats()
		{
#if CSV_PROFILER
			for (int32 i = 0; i < NumFrequencyGroups; ++i)
			{
				const FFrequencyGroupStats& Stats = FrequencyGroupStats[i];
				CSV_CUSTOM_STAT_DEFINED_BY_PTR(GCPUFreqStats[i], Stats.CurrentFrequency, ECsvCustomStatOp::Set);
				float CurrentFrequencyPercentage = ((float)Stats.CurrentFrequency / (float)Stats.MaxFrequency) * 100.0f;
				CSV_CUSTOM_STAT_DEFINED_BY_PTR(GCPUFreqPercentageStats[i], CurrentFrequencyPercentage, ECsvCustomStatOp::Set);
			}
#endif
#if STATS
			SET_DWORD_STAT_FName(GET_STATFNAME(STAT_WinNumFreqGroups), NumFrequencyGroups);
			SET_DWORD_STAT_FName(GET_STATFNAME(STAT_WinNumCPUCores), NumCPUCores);
			for (int32 i = 0; i < NumFrequencyGroups; ++i)
			{
				const FFrequencyGroupStats& Stats = FrequencyGroupStats[i];
				float CurrentFrequencyPercentage = ((float)Stats.CurrentFrequency / (float)Stats.MaxFrequency) * 100.0f;
				SET_DWORD_STAT_FName(WindowsFrequencyGroupMaxFreqStats[i], Stats.MaxFrequency);
				SET_DWORD_STAT_FName(WindowsFrequencyGroupNumCoresStats[i], Stats.CoreCount);
				SET_DWORD_STAT_FName(WindowsFrequencyGroupCurrentFreqStats[i], Stats.CurrentFrequency);
				SET_FLOAT_STAT_FName(WindowsFrequencyGroupCurrentFreqPercentageStats[i], CurrentFrequencyPercentage);
			}
#endif
		}

		static FCPUStatValues& Get()
		{
			static FCPUStatValues StatValues;
			return StatValues;
		}
	};
}
#endif // CSV_PROFILER || STATS

namespace
{
	struct FFrequencyGroup
	{
		uint32 MaxFrequency;
		uint32 CoreCount;
	};

	struct FFrequencyQuery
	{
		PDH_HQUERY Query;
		PDH_HCOUNTER Counter;
		int32 NumLogicalCores;
		TArray<int32> CoreFrequencyGroupIndex;
		TArray<FFrequencyGroup> FrequencyGroups;
		bool bInitialized;
		bool bInitFailed;
	};
	static FFrequencyQuery GFrequencyQuery;

	static int32 PdhInstanceNameToFlatLogicalCpu(const TCHAR* InstanceName)
	{
		int32 Result = INDEX_NONE;
		if (InstanceName != nullptr && *InstanceName != TEXT('_'))
		{
			const TCHAR* Comma = FCString::Strchr(InstanceName, TEXT(','));
			if (Comma != nullptr && *(Comma + 1) != TEXT('_'))
			{
				int32 Group = FCString::Atoi(InstanceName);
				int32 CpuInGroup = FCString::Atoi(Comma + 1);

				int32 Flat = 0;
				for (int32 i = 0; i < Group; ++i)
				{
					Flat += (int32)GetActiveProcessorCount((WORD)i);
				}
				Result = Flat + CpuInGroup;
			}
		}

		return Result;
	}

	static bool QueryMaxFrequenciesAndGroup(FFrequencyQuery& Q)
	{
		bool bResult = false;

		TArray<PROCESSOR_POWER_INFORMATION> PowerInfo;
		PowerInfo.SetNumZeroed(Q.NumLogicalCores);

		LONG NTStatus = CallNtPowerInformation(ProcessorInformation, nullptr, 0, PowerInfo.GetData(), (ULONG)PowerInfo.NumBytes());
		if (NTStatus < 0)
		{
			UE_LOGF(LogWindowsStats, Warning, "CallNtPowerInformation(ProcessorInformation) failed: 0x%08x", (uint32)NTStatus);
		}
		else
		{
			Q.CoreFrequencyGroupIndex.Init(INDEX_NONE, Q.NumLogicalCores);
			Q.FrequencyGroups.Reset();
			for (int32 i = 0; i < Q.NumLogicalCores; ++i)
			{
				uint32 MaxFreq = PowerInfo[i].MaxMhz;
				if (MaxFreq != 0)
				{
					int32 FoundIndex = Q.FrequencyGroups.IndexOfByPredicate([MaxFreq](const FFrequencyGroup& s) { return s.MaxFrequency == MaxFreq; });
					if (FoundIndex == INDEX_NONE)
					{
						FoundIndex = Q.FrequencyGroups.Add({ MaxFreq, 1u });
					}
					else
					{
						Q.FrequencyGroups[FoundIndex].CoreCount++;
					}

					Q.CoreFrequencyGroupIndex[i] = FoundIndex;
				}
			}

			bResult = Q.FrequencyGroups.Num() > 0;
		}

		return bResult;
	}

	static bool EnsureInitialized()
	{
		if (!GFrequencyQuery.bInitialized && !GFrequencyQuery.bInitFailed)
		{
			bool bOk = true;

			GFrequencyQuery.NumLogicalCores = FPlatformMisc::NumberOfCoresIncludingHyperthreads();
			if (GFrequencyQuery.NumLogicalCores <= 0 || !QueryMaxFrequenciesAndGroup(GFrequencyQuery))
			{
				bOk = false;
			}

#if CSV_PROFILER || STATS
			if (bOk && GFrequencyQuery.FrequencyGroups.Num() > (int32)UE::Windows::MaxFrequencyGroupStats)
			{
				UE_LOGF(LogWindowsStats, Warning, "CPU has %d frequency groups, more than supported: %d",
					GFrequencyQuery.FrequencyGroups.Num(), (int32)UE::Windows::MaxFrequencyGroupStats);
			}
#endif

			if (bOk)
			{
				PDH_STATUS PdhStatus = PdhOpenQuery(nullptr, 0, &GFrequencyQuery.Query);
				if (PdhStatus != ERROR_SUCCESS)
				{
					UE_LOGF(LogWindowsStats, Warning, "PdhOpenQuery failed: 0x%08x", (uint32)PdhStatus);
					bOk = false;
				}
			}

			if (bOk)
			{
				// Use % Processor Performance (APERF/MPERF) instead of Processor Frequency
				PDH_STATUS PdhStatus = PdhAddEnglishCounter(
					GFrequencyQuery.Query,
					TEXT("\\Processor Information(*)\\% Processor Performance"),
					0,
					&GFrequencyQuery.Counter
				);

				if (PdhStatus != ERROR_SUCCESS)
				{
					UE_LOGF(LogWindowsStats, Warning, "PdhAddEnglishCounter(%% Processor Performance) failed: 0x%08x", (uint32)PdhStatus);
					PdhCloseQuery(GFrequencyQuery.Query);
					GFrequencyQuery.Query = nullptr;
					bOk = false;
				}
			}

			if (bOk)
			{
				PdhCollectQueryData(GFrequencyQuery.Query);
				GFrequencyQuery.bInitialized = true;
			}
			else
			{
				GFrequencyQuery.bInitFailed = true;
				UE_LOGF(LogWindowsStats, Warning, "Windows CPU stats init failed");
			}
		}

		return GFrequencyQuery.bInitialized;
	}

	static void CollectCurrentPerformancePercent(TArray<uint32>& OutPerCorePerfPercent)
	{
		OutPerCorePerfPercent.Init(0, GFrequencyQuery.NumLogicalCores);

		if (PdhCollectQueryData(GFrequencyQuery.Query) == ERROR_SUCCESS)
		{
			DWORD RequiredBufferSize = 0;
			DWORD ItemCount = 0;
			PDH_STATUS Status = PdhGetFormattedCounterArray(GFrequencyQuery.Counter, PDH_FMT_LONG, &RequiredBufferSize, &ItemCount, nullptr);

			if (Status == PDH_MORE_DATA && RequiredBufferSize > 0)
			{
				TArray<uint8> Buffer;
				Buffer.SetNumUninitialized((int32)RequiredBufferSize);
				PDH_FMT_COUNTERVALUE_ITEM* Items = (PDH_FMT_COUNTERVALUE_ITEM*)Buffer.GetData();

				Status = PdhGetFormattedCounterArray(GFrequencyQuery.Counter, PDH_FMT_LONG, &RequiredBufferSize, &ItemCount, Items);
				if (Status == ERROR_SUCCESS)
				{
					for (DWORD i = 0; i < ItemCount; ++i)
					{
						int32 LogicalCpu = PdhInstanceNameToFlatLogicalCpu(Items[i].szName);
						if (LogicalCpu >= 0 && LogicalCpu < GFrequencyQuery.NumLogicalCores)
						{
							OutPerCorePerfPercent[LogicalCpu] = (uint32)Items[i].FmtValue.longValue;
						}
					}
				}
			}
		}
	}
}

#if CSV_PROFILER || STATS
static std::atomic<bool> GIsStatTaskActive = false;

static void UpdateWindowsStats(void)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UpdateWindowsStats);

	if (GWindowsCPUStatsUpdateRate > 0.0f && !GFrequencyQuery.bInitFailed)
	{
		static UE::FMutex CSVStatsLock;
		{
			UE::TUniqueLock Lock(CSVStatsLock);
			UE::Windows::FCPUStatValues::Get().PushStats();
		}

		static uint64 LastCollectionTime = FPlatformTime::Cycles64();
		uint64 CurrentTime = FPlatformTime::Cycles64();
		bool bUpdateStats = (FPlatformTime::ToSeconds64(CurrentTime - LastCollectionTime) >= GWindowsCPUStatsUpdateRate);

		bool bExpected = false;
		if (bUpdateStats && GIsStatTaskActive.compare_exchange_weak(bExpected, true))
		{
			LastCollectionTime = CurrentTime;

			UE::Tasks::Launch(UE_SOURCE_LOCATION, []()
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(UpdateWindowsStatsTask);

				if (EnsureInitialized())
				{
					TArray<uint32> CurrentPerfPercent;
					CollectCurrentPerformancePercent(CurrentPerfPercent);

					uint32 GroupMaxPerfPercent[UE::Windows::MaxFrequencyGroupStats] = { 0, 0, 0, 0 };
					int32 NumCores = GFrequencyQuery.NumLogicalCores;
					for (int32 i = 0; i < NumCores; ++i)
					{
						int32 GroupIndex = GFrequencyQuery.CoreFrequencyGroupIndex[i];
						if (GroupIndex >= 0 && GroupIndex < (int32)UE::Windows::MaxFrequencyGroupStats)
						{
							GroupMaxPerfPercent[GroupIndex] = FMath::Max(GroupMaxPerfPercent[GroupIndex], CurrentPerfPercent[i]);
						}
					}

					{
						UE::TUniqueLock Lock(CSVStatsLock);
						int32 NumGroups = FMath::Min(GFrequencyQuery.FrequencyGroups.Num(), (int32)UE::Windows::MaxFrequencyGroupStats);
						UE::Windows::FCPUStatValues& StatValues = UE::Windows::FCPUStatValues::Get();
						StatValues.NumFrequencyGroups = NumGroups;
						StatValues.NumCPUCores = GFrequencyQuery.NumLogicalCores;

						for (int32 i = 0; i < NumGroups; ++i)
						{
							UE::Windows::FCPUStatValues::FFrequencyGroupStats& OutStats = StatValues.FrequencyGroupStats[i];
							uint32 BaseMHz = GFrequencyQuery.FrequencyGroups[i].MaxFrequency;
							OutStats.CoreCount = GFrequencyQuery.FrequencyGroups[i].CoreCount;
							OutStats.MaxFrequency = (int32)BaseMHz;
							OutStats.CurrentFrequency = (int32)((BaseMHz * GroupMaxPerfPercent[i]) / 100);
						}
					}
				}

				GIsStatTaskActive = false;
			}, UE::Tasks::ETaskPriority::BackgroundLow);
		}
	}
}

/** Collect stats at end of each frame */
static FDelayedAutoRegisterHelper GWindowsStatsAutoRegister(
	EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		FCoreDelegates::OnEndFrame.AddStatic(&UpdateWindowsStats);
	});

#endif // CSV_PROFILER || STATS
