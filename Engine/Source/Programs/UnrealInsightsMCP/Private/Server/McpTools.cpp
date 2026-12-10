// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "McpTools.h"
#include "TraceSession.h"
#include "Aggregation.h"
#include "McpProtocol.h"
#include "UnrealInsightsMCP.h"

#include "Algo/BinarySearch.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "JsonDomBuilder.h"
#include "Logging/LogVerbosity.h"
#include "Math/NumericLimits.h"
#include "Misc/Parse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Tasks/Task.h"

#include <limits>

namespace McpTools
{

static FJsonDomBuilder::FArray MakeTimerArray(const TArray<FTimerAggregation>& Timers)
{
	FJsonDomBuilder::FArray Arr;
	for (const FTimerAggregation& Timer : Timers)
	{
		Arr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Timer.Name)
			.Set(TEXT("count"), static_cast<double>(Timer.Count))
			.Set(TEXT("total_inclusive_ms"),   FMath::RoundToDouble(Timer.TotalInclusiveTime   * 100.0)  / 100.0)
			.Set(TEXT("avg_inclusive_ms"),     FMath::RoundToDouble(Timer.AvgInclusiveTime     * 1000.0) / 1000.0)
			.Set(TEXT("max_inclusive_ms"),     FMath::RoundToDouble(Timer.MaxInclusiveTime     * 1000.0) / 1000.0)
			.Set(TEXT("median_inclusive_ms"),  FMath::RoundToDouble(Timer.MedianInclusiveTime  * 1000.0) / 1000.0)
			.Set(TEXT("total_exclusive_ms"),   FMath::RoundToDouble(Timer.TotalExclusiveTime   * 100.0)  / 100.0)
			.Set(TEXT("self_time_pct"),        FMath::RoundToDouble(TraceAnalysisCore::ComputeSelfTimePercent(Timer.TotalInclusiveTime, Timer.TotalExclusiveTime) * 100.0) / 100.0));
	}
	return Arr;
}

static FJsonDomBuilder::FArray MakeTagGrowthArray(const TArray<FTagGrowth>& Tags)
{
	FJsonDomBuilder::FArray Arr;
	for (const FTagGrowth& Tag : Tags)
	{
		FJsonDomBuilder::FArray AllocsArr;
		for (const FAllocationDetail& A : Tag.TopAllocations)
		{
			FJsonDomBuilder::FArray StackArr;
			for (const FString& F : A.Callstack)
			{
				StackArr.Add(F);
			}

			AllocsArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("size"), static_cast<double>(A.Size))
				.Set(TEXT("address"), FString::Printf(TEXT("0x%016llx"), static_cast<uint64>(A.Address)))
				.Set(TEXT("time"), FMath::RoundToDouble(A.StartTime * 1000.0) / 1000.0)
				.Set(TEXT("callstack_id"), static_cast<double>(A.CallstackId))
				.Set(TEXT("callstack"), StackArr));
		}

		Arr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("tag_path"), Tag.TagPath)
			.Set(TEXT("bytes"), static_cast<double>(Tag.Bytes))
			.Set(TEXT("alloc_count"), static_cast<double>(Tag.AllocCount))
			.Set(TEXT("top_allocations"), AllocsArr));
	}
	return Arr;
}

// Maps the include_allocs / include_heaps / include_swaps tool options to the allocation kinds
// an allocation query counts.
static EMemoryAllocKinds MakeAllocKinds(bool bIncludeAllocs, bool bIncludeHeaps, bool bIncludeSwaps)
{
	EMemoryAllocKinds Kinds = EMemoryAllocKinds::None;
	if (bIncludeAllocs)
	{
		Kinds |= EMemoryAllocKinds::Allocs;
	}
	if (bIncludeHeaps)
	{
		Kinds |= EMemoryAllocKinds::Heaps;
	}
	if (bIncludeSwaps)
	{
		Kinds |= EMemoryAllocKinds::Swaps;
	}
	return Kinds;
}

/** The error of every net tool for a trace analyzed for net data (include_net) that carried none. */
static const TCHAR* const NoNetDataError = TEXT("This trace contains no net data. Recapture with net tracing enabled (e.g. -trace=net; NetTrace verbosity via -NetTrace=<level>).");

static const TCHAR* const NoAllocKindsError = TEXT("include_allocs, include_heaps and include_swaps are all false; set at least one to true");

// first_frame_s / last_frame_s / covered_s: the time the trace holds frames for, null without frames.
// duration_seconds alone misleads for a tail or late-connect capture: trace times count from process
// launch, so it reports process uptime at the last event.
static void SetCoverageFields(FJsonDomBuilder::FObject& Json, const FSessionMetadata& Meta)
{
	if (Meta.bHasFrames)
	{
		Json.Set(TEXT("first_frame_s"), FMath::RoundToDouble(Meta.FirstFrameSeconds * 100.0) / 100.0)
			.Set(TEXT("last_frame_s"), FMath::RoundToDouble(Meta.LastFrameSeconds * 100.0) / 100.0)
			.Set(TEXT("covered_s"), FMath::RoundToDouble((Meta.LastFrameSeconds - Meta.FirstFrameSeconds) * 100.0) / 100.0);
	}
	else
	{
		Json.Set(TEXT("first_frame_s"), nullptr)
			.Set(TEXT("last_frame_s"), nullptr)
			.Set(TEXT("covered_s"), nullptr);
	}
}

static const TCHAR* GetConfigurationName(const FSessionMetadata& Meta)
{
	static const TCHAR* ConfigNames[] = { TEXT("Unknown"), TEXT("Debug"), TEXT("DebugGame"), TEXT("Development"), TEXT("Shipping"), TEXT("Test") };
	return (Meta.ConfigurationType < UE_ARRAY_COUNT(ConfigNames)) ? ConfigNames[Meta.ConfigurationType] : TEXT("Unknown");
}

// Points out Verse samples that this session did not analyze. Set only when the trace has them, so a
// result for a trace without Verse data keeps its existing key set.
static void SetUnanalyzedVerseHint(FJsonDomBuilder::FObject& Json, const FInsightsTraceSession& Session)
{
	const uint64 Samples = Session.GetVerseSamplesInTrace();
	if (Samples > 0 && !Session.IsVerseModeEnabled())
	{
		Json.Set(TEXT("verse_samples_present"), static_cast<double>(Samples))
			.Set(TEXT("verse_hint"), TEXT("This trace contains Verse sampling. Call trace_open again with include_verse=true to analyze it with the trace-verse tools."));
	}
}

// For GPU queues without GPU scopes (FGpuData::HasNoGpuScopes): the queues, that there is no GPU time, and, for a process
// that ran with -nullrhi, why. Empty for any other GPU data.
static FString MakeNoGpuScopesText(const FInsightsTraceSession& Session)
{
	const FGpuData& GpuData = Session.GetGpuData();
	if (!GpuData.HasNoGpuScopes())
	{
		return FString();
	}

	TArray<FString> QueueNames;
	for (const FGpuQueueInfo& Queue : GpuData.Queues)
	{
		QueueNames.Add(Queue.GetDisplayName());
	}
	FString Text = FString::Printf(TEXT("GPU: the trace declares GPU queues (%s) but has no GPU work, wait or breadcrumb scope on them, so it has no GPU times."),
		*FString::Join(QueueNames, TEXT(", ")));
	if (FParse::Param(*Session.GetSessionMetadata().CommandLine, TEXT("nullrhi")))
	{
		Text += TEXT(" The process ran with -nullrhi: the null RHI declares one graphics queue and sends only frame boundaries. Capture without -nullrhi to measure the GPU.");
	}
	return Text;
}

// For GPU data with no GPU time: queues without GPU scopes (MakeNoGpuScopesText), or no interval kept
// (FGpuData::MakeNoKeptIntervalsWarning). With GPU events dropped while loading, that warning refers to the load
// warnings before it, so they all come, it last. Empty for any other GPU data.
static TArray<FString> MakeNoGpuTimesWarnings(const FInsightsTraceSession& Session)
{
	FString NoGpuScopes = MakeNoGpuScopesText(Session);
	if (!NoGpuScopes.IsEmpty())
	{
		return { MoveTemp(NoGpuScopes) };
	}
	const FGpuData& GpuData = Session.GetGpuData();
	FString NoKeptIntervals = GpuData.MakeNoKeptIntervalsWarning();
	if (NoKeptIntervals.IsEmpty())
	{
		return {};
	}
	return GpuData.HasDroppedGpuEvents() ? GpuData.MakeLoadWarnings() : TArray<FString>{ MoveTemp(NoKeptIntervals) };
}

// The warnings of trace_open about its GPU data, which trace_gpu_overview repeats: the problems found while loading it
// (no interval kept too), then GPU queues without GPU scopes. Empty for good GPU data, and without GPU analysis.
static TArray<FString> MakeGpuLoadWarnings(const FInsightsTraceSession& Session)
{
	TArray<FString> Warnings = Session.GetGpuData().MakeLoadWarnings();
	FString NoGpuScopes = MakeNoGpuScopesText(Session);
	if (!NoGpuScopes.IsEmpty())
	{
		Warnings.Add(MoveTemp(NoGpuScopes));
	}
	return Warnings;
}

static int32 CountCountersWithSamples(const FInsightsTraceSession& Session)
{
	int32 Count = 0;
	for (const TPair<uint16, TArray<FCounterSample>>& Pair : Session.GetCounterSamples())
	{
		if (Pair.Value.Num() > 0)
		{
			++Count;
		}
	}
	return Count;
}

// The process's memory before and after a load or a free, for the log, from FPlatformMemory::GetStats(): resident (the
// working set on Windows, the resident set on Linux, the physical footprint on Mac) and virtual (committed memory on
// Windows, address space on Linux and Mac), with their peaks. A memory regression shows as a growing "after".
static FString DescribeMemoryChange(const FPlatformMemoryStats& Before, const FPlatformMemoryStats& After)
{
	constexpr uint64 MB = 1024 * 1024;
	return FString::Printf(TEXT("resident %llu -> %llu MB (peak %llu MB), virtual %llu -> %llu MB (peak %llu MB)"),
		static_cast<unsigned long long>(Before.UsedPhysical / MB), static_cast<unsigned long long>(After.UsedPhysical / MB),
		static_cast<unsigned long long>(After.PeakUsedPhysical / MB),
		static_cast<unsigned long long>(Before.UsedVirtual / MB), static_cast<unsigned long long>(After.UsedVirtual / MB),
		static_cast<unsigned long long>(After.PeakUsedVirtual / MB));
}

FString TraceOpen(FInsightsTraceSession& Session, const FString& SessionId, TArray<FMcpEvictedSession>& Evicted, const TFunction<void (TArray<FMcpEvictedSession>&)>& ApplySessionCaps, const FString& FilePath, bool bIncludeMemory, bool bIncludeAssetLoading, bool bIncludeNet, bool bIncludeCsvFrames, bool bIncludeObjects, bool bIncludeVerse, bool bIncludeGpu, bool& bOutIsError)
{
	bOutIsError = false;

	auto EvictedArray = [&Evicted]() -> FJsonDomBuilder::FArray
	{
		FJsonDomBuilder::FArray EvictedArr;
		for (const FMcpEvictedSession& Freed : Evicted)
		{
			EvictedArr.Add(FJsonDomBuilder::FObject().Set(TEXT("session_id"), Freed.Id).Set(TEXT("file"), Freed.File));
		}
		return EvictedArr;
	};

	const FPlatformMemoryStats MemoryBefore = FPlatformMemory::GetStats();
	const double StartSeconds = FPlatformTime::Seconds();
	FString Error = Session.LoadTrace(FilePath, bIncludeMemory, bIncludeAssetLoading, bIncludeNet, bIncludeCsvFrames, bIncludeObjects, bIncludeVerse, bIncludeGpu);
	McpLog(FString::Printf(TEXT("trace_open %s: %s %s in %.1f s; memory %s"), *SessionId, *FilePath,
		Error.IsEmpty() ? TEXT("loaded") : TEXT("failed to load"), FPlatformTime::Seconds() - StartSeconds,
		*DescribeMemoryChange(MemoryBefore, FPlatformMemory::GetStats())));
	if (!Error.IsEmpty())
	{
		bOutIsError = true;
		FJsonDomBuilder::FObject ErrorResult;
		ErrorResult.Set(TEXT("error"), Error);
		// The traces freed to make room are gone whether or not the load succeeded: the caller has to know.
		if (Evicted.Num() > 0)
		{
			ErrorResult.Set(TEXT("evicted"), EvictedArray());
		}
		return ErrorResult.ToString<TCondensedJsonPrintPolicy>();
	}

	// The caps once more, now that the loaded trace's memory counts; never this trace, the caller's current one.
	if (ApplySessionCaps)
	{
		ApplySessionCaps(Evicted);
	}

	const FSessionMetadata& Meta = Session.GetSessionMetadata();
	int32 TimerCount = Session.GetTimerInfoMap().Num();
	int32 CounterCount = Session.GetCounterInfoMap().Num();

	// Frames, not frame starts (one more than the frames), and per type: the counts the frame tools report.
	const int32 GameFrameCount = Session.GetFrameCount(0);
	const int32 RenderFrameCount = Session.GetFrameCount(1);

	FJsonDomBuilder::FObject Result;
	Result
		.Set(TEXT("status"), TEXT("ok"))
		.Set(TEXT("session_id"), SessionId)
		.Set(TEXT("file"), FilePath)
		.Set(TEXT("project_name"), Meta.ProjectName)
		.Set(TEXT("platform"), Meta.Platform)
		.Set(TEXT("duration_seconds"), FMath::RoundToDouble(Meta.TraceDurationSeconds * 100.0) / 100.0);
	SetCoverageFields(Result, Meta);
	Result
		.Set(TEXT("timer_count"), TimerCount)
		.Set(TEXT("game_frame_count"), GameFrameCount)
		.Set(TEXT("render_frame_count"), RenderFrameCount)
		.Set(TEXT("counter_count"), CounterCount)
		.Set(TEXT("include_memory"), bIncludeMemory)
		.Set(TEXT("has_memory_data"), Session.HasMemoryData())
		.Set(TEXT("include_asset_loading"), bIncludeAssetLoading)
		.Set(TEXT("has_asset_loading_data"), Session.HasAssetLoadingData())
		.Set(TEXT("include_net"), bIncludeNet)
		.Set(TEXT("has_net_data"), Session.HasNetData())
		.Set(TEXT("include_objects"), bIncludeObjects)
		.Set(TEXT("has_object_data"), Session.HasObjectData());

	// Withheld unless the caller opted in, so the default result keeps its existing key set.
	if (bIncludeCsvFrames)
	{
		Result
			.Set(TEXT("include_csv_frames"), true)
			.Set(TEXT("has_csv_frame_data"), Session.HasCsvFrameData());
	}

	if (bIncludeVerse)
	{
		Result
			.Set(TEXT("include_verse"), true)
			.Set(TEXT("has_verse_data"), Session.HasVerseData())
			.Set(TEXT("verse_sample_count"), static_cast<double>(Session.GetVerseSampleCount()));
	}
	else
	{
		SetUnanalyzedVerseHint(Result, Session);
	}

	if (bIncludeGpu)
	{
		Result
			.Set(TEXT("include_gpu"), true)
			.Set(TEXT("has_gpu_data"), Session.HasGpuData());
	}
	if (Evicted.Num() > 0)
	{
		Result.Set(TEXT("evicted"), EvictedArray());
	}

	// Set only when the analysis reported errors or warnings, or the GPU data has problems, so the result for a good trace
	// keeps its key set.
	TArray<FString> Warnings;
	for (const FInsightsTraceSession::FAnalysisMessage& AnalysisMessage : Session.GetAnalysisMessages())
	{
		Warnings.Add(FString::Printf(TEXT("The trace analysis reported %s, so the trace's data may be incomplete: %s"),
			AnalysisMessage.bIsError ? TEXT("an error") : TEXT("a warning"), *AnalysisMessage.Text));
	}
	Warnings.Append(MakeGpuLoadWarnings(Session));
	if (!Warnings.IsEmpty())
	{
		FJsonDomBuilder::FArray WarningsArr;
		for (const FString& Warning : Warnings)
		{
			WarningsArr.Add(Warning);
		}
		Result.Set(TEXT("warnings"), WarningsArr);
	}

	// In tool-search mode the model can call only the tools it has heard of.
	Result.Set(TEXT("close_with"), TEXT("trace_close (toolset trace-session) frees the trace when you are done with it; trace_sessions lists the loaded traces"));

	return Result.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceSessionInfo(const FInsightsTraceSession& Session, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	const FSessionMetadata& Meta = Session.GetSessionMetadata();

	static const TCHAR* TargetNames[] = { TEXT("Unknown"), TEXT("Game"), TEXT("Server"), TEXT("Client"), TEXT("Editor"), TEXT("Program") };

	const TCHAR* ConfigName = GetConfigurationName(Meta);
	const TCHAR* TargetName = (Meta.TargetType < UE_ARRAY_COUNT(TargetNames)) ? TargetNames[Meta.TargetType] : TEXT("Unknown");

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("platform"), Meta.Platform)
		.Set(TEXT("app_name"), Meta.AppName)
		.Set(TEXT("project_name"), Meta.ProjectName)
		.Set(TEXT("branch"), Meta.Branch)
		.Set(TEXT("build_version"), Meta.BuildVersion)
		.Set(TEXT("command_line"), Meta.CommandLine)
		.Set(TEXT("changelist"), Meta.Changelist)
		.Set(TEXT("configuration"), FString(ConfigName))
		.Set(TEXT("target_type"), FString(TargetName))
		.Set(TEXT("trace_duration_seconds"), FMath::RoundToDouble(Meta.TraceDurationSeconds * 100.0) / 100.0);
	SetCoverageFields(Json, Meta);
	return Json.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceOverview(const FInsightsTraceSession& Session, double HitchThresholdMs, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	const FSessionMetadata& Meta = Session.GetSessionMetadata();
	const TCHAR* ConfigName = GetConfigurationName(Meta);

	FFrameStats GameFrames = Session.GetFrameStats(0, HitchThresholdMs);
	TArray<FTimerAggregation> TopTimers = Session.GetTimerAggregations(5, TEXT("total_inclusive"), FString());

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("duration_seconds"), FMath::RoundToDouble(Meta.TraceDurationSeconds * 100.0) / 100.0);
	SetCoverageFields(Json, Meta);
	Json.Set(TEXT("platform"), Meta.Platform)
		.Set(TEXT("configuration"), FString(ConfigName))
		.Set(TEXT("frame_count"), GameFrames.Count);

	if (GameFrames.Count > 0)
	{
		double MinFps = (GameFrames.MaxMs > 0.0) ? (1000.0 / GameFrames.MaxMs) : 0.0;
		double MaxFps = (GameFrames.MinMs > 0.0) ? (1000.0 / GameFrames.MinMs) : 0.0;
		double HitchPct = 100.0 * GameFrames.HitchCount / GameFrames.Count;

		FJsonDomBuilder::FObject Fps;
		Fps.Set(TEXT("avg"), FMath::RoundToDouble(GameFrames.AvgFps * 100.0) / 100.0)
			.Set(TEXT("min"), FMath::RoundToDouble(MinFps * 100.0) / 100.0)
			.Set(TEXT("max"), FMath::RoundToDouble(MaxFps * 100.0) / 100.0);

		FJsonDomBuilder::FObject FrameTime;
		FrameTime.Set(TEXT("p50"), FMath::RoundToDouble(GameFrames.P50Ms * 100.0) / 100.0)
			.Set(TEXT("p95"), FMath::RoundToDouble(GameFrames.P95Ms * 100.0) / 100.0)
			.Set(TEXT("p99"), FMath::RoundToDouble(GameFrames.P99Ms * 100.0) / 100.0);

		Json.Set(TEXT("fps"), Fps)
			.Set(TEXT("hitch_threshold_ms"), HitchThresholdMs)
			.Set(TEXT("hitch_count"), GameFrames.HitchCount)
			.Set(TEXT("hitch_pct"), FMath::RoundToDouble(HitchPct * 100.0) / 100.0)
			.Set(TEXT("frame_time_ms"), FrameTime);
	}

	SetUnanalyzedVerseHint(Json, Session);

	return Json
		.Set(TEXT("top_timers"), MakeTimerArray(TopTimers))
		.Set(TEXT("counter_count"), Session.GetCounterInfoMap().Num())
		.Set(TEXT("counters_with_samples"), CountCountersWithSamples(Session))
		.Set(TEXT("timer_count"), Session.GetTimerInfoMap().Num())
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceTimingSummary(
	const FInsightsTraceSession& Session,
	int32 TopN,
	const FString& SortBy,
	const FString& Filter,
	bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	TArray<FTimerAggregation> Timers = Session.GetTimerAggregations(TopN, SortBy, Filter);

	return FJsonDomBuilder::FObject()
		.Set(TEXT("total_timers"), Session.GetTimerInfoMap().Num())
		.Set(TEXT("returned"), Timers.Num())
		.Set(TEXT("sort_by"), SortBy)
		.Set(TEXT("filter"), Filter)
		.Set(TEXT("timers"), MakeTimerArray(Timers))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceFrameSummary(
	const FInsightsTraceSession& Session,
	const FString& FrameType,
	double HitchThresholdMs,
	bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint8 FrameTypeId = (FrameType == TEXT("render")) ? 1 : 0;
	FFrameStats Stats = Session.GetFrameStats(FrameTypeId, HitchThresholdMs);
	double HitchPct = (Stats.Count > 0) ? (100.0 * Stats.HitchCount / Stats.Count) : 0.0;

	return FJsonDomBuilder::FObject()
		.Set(TEXT("frame_type"), FrameType.IsEmpty() ? FString(TEXT("game")) : FrameType)
		.Set(TEXT("frame_count"), Stats.Count)
		.Set(TEXT("min_ms"), FMath::RoundToDouble(Stats.MinMs * 100.0) / 100.0)
		.Set(TEXT("max_ms"), FMath::RoundToDouble(Stats.MaxMs * 100.0) / 100.0)
		.Set(TEXT("avg_ms"), FMath::RoundToDouble(Stats.AvgMs * 100.0) / 100.0)
		.Set(TEXT("p50_ms"), FMath::RoundToDouble(Stats.P50Ms * 100.0) / 100.0)
		.Set(TEXT("p95_ms"), FMath::RoundToDouble(Stats.P95Ms * 100.0) / 100.0)
		.Set(TEXT("p99_ms"), FMath::RoundToDouble(Stats.P99Ms * 100.0) / 100.0)
		.Set(TEXT("avg_fps"), FMath::RoundToDouble(Stats.AvgFps * 100.0) / 100.0)
		.Set(TEXT("hitch_threshold_ms"), HitchThresholdMs)
		.Set(TEXT("hitch_count"), Stats.HitchCount)
		.Set(TEXT("hitch_pct"), FMath::RoundToDouble(HitchPct * 100.0) / 100.0)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceTimingCalltree(
	const FInsightsTraceSession& Session,
	const FString& TimerName,
	const FString& Direction,
	int32 TopN,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint32 TargetTimerId = 0;
	bool bResolvedTimer = Session.FindTimerIdByName(TimerName, TargetTimerId);
	if (!bResolvedTimer)
	{
		for (const TPair<uint32, FTimerInfo>& Pair : Session.GetTimerInfoMap())
		{
			if (Pair.Value.Name.Contains(TimerName))
			{
				TargetTimerId = Pair.Key;
				bResolvedTimer = true;
				break;
			}
		}
	}
	if (!bResolvedTimer)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), FString::Printf(TEXT("Timer not found: %s"), *TimerName)).ToString<TCondensedJsonPrintPolicy>();
	}

	const FTimerInfo* TargetInfo = Session.GetTimerInfoMap().Find(TargetTimerId);
	FString ResolvedName = TargetInfo ? TargetInfo->Name : TimerName;

	bool bShowCallers = (Direction == TEXT("callers") || Direction == TEXT("both"));
	bool bShowCallees = (Direction == TEXT("callees") || Direction == TEXT("both"));

	const TMap<uint32, TArray<FScopeEvent>>& AllScopeEvents = Session.GetScopeEvents();
	const TMap<uint32, FTimerInfo>& TimerInfoMap = Session.GetTimerInfoMap();

	FJsonDomBuilder::FArray CallerArr;
	if (bShowCallers)
	{
		struct FCallerStats
		{
			uint32 ParentId = 0;
			uint64 Count = 0;
			double TotalInclusiveMs = 0.0;
		};
		TMap<uint32, FCallerStats> CallerMap;

		const TArray<FScopeEvent>* TargetEvents = AllScopeEvents.Find(TargetTimerId);
		if (TargetEvents)
		{
			for (const FScopeEvent& Ev : *TargetEvents)
			{
				FCallerStats& Stats = CallerMap.FindOrAdd(Ev.ParentTimerId);
				Stats.ParentId = Ev.ParentTimerId;
				Stats.Count++;
				double Ms = Ev.Duration * 1000.0;
				if (FMath::IsFinite(Ms) && Ms >= 0.0)
				{
					Stats.TotalInclusiveMs += Ms;
				}
			}
		}

		TArray<FCallerStats> CallerList;
		CallerMap.GenerateValueArray(CallerList);
		CallerList.Sort([](const FCallerStats& A, const FCallerStats& B)
		{
			return A.TotalInclusiveMs > B.TotalInclusiveMs;
		});
		if (TopN > 0 && CallerList.Num() > TopN)
		{
			CallerList.SetNum(TopN);
		}

		for (const FCallerStats& Caller : CallerList)
		{
			FString ParentName = (Caller.ParentId == 0) ? FString(TEXT("<root>"))
				: (TimerInfoMap.Find(Caller.ParentId)
					? TimerInfoMap.Find(Caller.ParentId)->Name
					: FString::Printf(TEXT("Timer_%u"), Caller.ParentId));
			double Avg = (Caller.Count > 0) ? (Caller.TotalInclusiveMs / Caller.Count) : 0.0;

			CallerArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), ParentName)
				.Set(TEXT("count"), static_cast<double>(Caller.Count))
				.Set(TEXT("total_inclusive_ms"), FMath::RoundToDouble(Caller.TotalInclusiveMs * 100.0) / 100.0)
				.Set(TEXT("avg_inclusive_ms"),   FMath::RoundToDouble(Avg                    * 1000.0) / 1000.0));
		}
	}

	FJsonDomBuilder::FArray CalleeArr;
	if (bShowCallees)
	{
		struct FCalleeStats
		{
			uint32 ChildId = 0;
			uint64 Count = 0;
			double TotalInclusiveMs = 0.0;
		};
		TMap<uint32, FCalleeStats> CalleeMap;

		for (const TPair<uint32, TArray<FScopeEvent>>& Pair : AllScopeEvents)
		{
			uint32 ChildTimerId = Pair.Key;
			for (const FScopeEvent& Ev : Pair.Value)
			{
				if (Ev.ParentTimerId == TargetTimerId)
				{
					FCalleeStats& Stats = CalleeMap.FindOrAdd(ChildTimerId);
					Stats.ChildId = ChildTimerId;
					Stats.Count++;
					double Ms = Ev.Duration * 1000.0;
					if (FMath::IsFinite(Ms) && Ms >= 0.0)
					{
						Stats.TotalInclusiveMs += Ms;
					}
				}
			}
		}

		TArray<FCalleeStats> CalleeList;
		CalleeMap.GenerateValueArray(CalleeList);
		CalleeList.Sort([](const FCalleeStats& A, const FCalleeStats& B)
		{
			return A.TotalInclusiveMs > B.TotalInclusiveMs;
		});
		if (TopN > 0 && CalleeList.Num() > TopN)
		{
			CalleeList.SetNum(TopN);
		}

		for (const FCalleeStats& Callee : CalleeList)
		{
			const FTimerInfo* Info = TimerInfoMap.Find(Callee.ChildId);
			FString ChildName = Info ? Info->Name : FString::Printf(TEXT("Timer_%u"), Callee.ChildId);
			double Avg = (Callee.Count > 0) ? (Callee.TotalInclusiveMs / Callee.Count) : 0.0;

			CalleeArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), ChildName)
				.Set(TEXT("count"), static_cast<double>(Callee.Count))
				.Set(TEXT("total_inclusive_ms"), FMath::RoundToDouble(Callee.TotalInclusiveMs * 100.0) / 100.0)
				.Set(TEXT("avg_inclusive_ms"),   FMath::RoundToDouble(Avg                    * 1000.0) / 1000.0));
		}
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("timer"), ResolvedName)
		.Set(TEXT("direction"), Direction)
		.Set(TEXT("top_n"), TopN)
		.Set(TEXT("callers"), CallerArr)
		.Set(TEXT("callees"), CalleeArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

/**
 * The error for a frame range the trace does not have, or empty when [StartFrame, EndFrame] lies within the frames
 * of the type, or when the type has no frames at all (the caller's no-frame-data error then applies).
 */
static FString FrameRangeError(const FInsightsTraceSession& Session, uint8 FrameTypeId, int32 StartFrame, int32 EndFrame)
{
	const int32 FrameCount = Session.GetFrameCount(FrameTypeId);
	if (FrameCount <= 0)
	{
		return FString();
	}
	if (StartFrame < 0 || EndFrame < StartFrame)
	{
		return FString::Printf(TEXT("Invalid frame range %d to %d: the start must be 0 or greater and not exceed the end."), StartFrame, EndFrame);
	}
	if (EndFrame >= FrameCount)
	{
		// The label follows the id, which selected the frames that were counted, not the argument's spelling.
		return FString::Printf(TEXT("Frame %d is out of range: this trace has %d %s frames, 0 to %d."),
			EndFrame, FrameCount, FrameTypeId == 1 ? TEXT("render") : TEXT("game"), FrameCount - 1);
	}
	return FString();
}

FString TraceFrameDetails(
	const FInsightsTraceSession& Session,
	int32 FrameIndex, int32 StartFrame, int32 EndFrame,
	const FString& FrameType, int32 TopN,
	bool bHasFrameIndex, bool bHasRange,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint8 FrameTypeId = (FrameType == TEXT("render")) ? 1 : 0;

	int32 EffectiveStartFrame, EffectiveEndFrame;
	if (bHasFrameIndex)
	{
		EffectiveStartFrame = FrameIndex;
		EffectiveEndFrame = FrameIndex;
	}
	else if (bHasRange)
	{
		EffectiveStartFrame = StartFrame;
		EffectiveEndFrame = EndFrame;
	}
	else
	{
		EffectiveStartFrame = 0;
		EffectiveEndFrame = 0;
	}

	// Never clamped: a frame the trace does not have is an error that names the valid range, since the response
	// echoes the frames and a silently moved window would describe other frames than the ones asked for.
	const FString RangeError = FrameRangeError(Session, FrameTypeId, EffectiveStartFrame, EffectiveEndFrame);
	if (!RangeError.IsEmpty())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), RangeError).ToString<TCondensedJsonPrintPolicy>();
	}

	double WindowStartTime = 0.0, WindowEndTime = 0.0;
	if (!Session.GetFrameTimeWindow(FrameTypeId, EffectiveStartFrame, EffectiveEndFrame, WindowStartTime, WindowEndTime))
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No frame data available for the specified frame type.")).ToString<TCondensedJsonPrintPolicy>();
	}

	double WindowDurationMs = (WindowEndTime - WindowStartTime) * 1000.0;
	TArray<FTimerAggregation> Timers = Session.GetTimerAggregationsInWindow(WindowStartTime, WindowEndTime, TopN);

	return FJsonDomBuilder::FObject()
		.Set(TEXT("frame_type"), FrameType.IsEmpty() ? FString(TEXT("game")) : FrameType)
		.Set(TEXT("start_frame"), EffectiveStartFrame)
		.Set(TEXT("end_frame"), EffectiveEndFrame)
		.Set(TEXT("window_duration_ms"), FMath::RoundToDouble(WindowDurationMs * 100.0) / 100.0)
		.Set(TEXT("timers"), MakeTimerArray(Timers))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceHitchAnalysis(
	const FInsightsTraceSession& Session,
	double HitchThresholdMs,
	const FString& FrameType,
	int32 TopN,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint8 FrameTypeId = (FrameType == TEXT("render")) ? 1 : 0;
	const TArray<double>* StartTimes = Session.GetFrameData().FrameStartTimes.Find(FrameTypeId);
	if (!StartTimes || StartTimes->Num() < 2)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No frame data available for the specified frame type.")).ToString<TCondensedJsonPrintPolicy>();
	}

	struct FHitchFrame
	{
		int32 Index = 0;
		double DurationMs = 0.0;
		double Start = 0.0;
		double End = 0.0;
	};
	TArray<FHitchFrame> Hitches;
	int32 WorstFrameIndex = INDEX_NONE;
	double WorstMs = 0.0;

	for (int32 i = 1; i < StartTimes->Num(); ++i)
	{
		double DeltaMs = ((*StartTimes)[i] - (*StartTimes)[i - 1]) * 1000.0;
		if (DeltaMs > HitchThresholdMs)
		{
			FHitchFrame Hitch;
			Hitch.Index = i - 1;
			Hitch.DurationMs = DeltaMs;
			Hitch.Start = (*StartTimes)[i - 1];
			Hitch.End = (*StartTimes)[i];
			Hitches.Add(Hitch);
			if (DeltaMs > WorstMs)
			{
				WorstMs = DeltaMs;
				WorstFrameIndex = i - 1;
			}
		}
	}

	int32 TotalFrames = StartTimes->Num() - 1;
	double HitchPct = (TotalFrames > 0) ? (100.0 * Hitches.Num() / TotalFrames) : 0.0;

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("hitch_threshold_ms"), HitchThresholdMs)
		.Set(TEXT("frame_type"), FrameType.IsEmpty() ? FString(TEXT("game")) : FrameType)
		.Set(TEXT("total_frames"), TotalFrames)
		.Set(TEXT("hitch_count"), Hitches.Num())
		.Set(TEXT("hitch_pct"), FMath::RoundToDouble(HitchPct * 100.0) / 100.0);

	if (Hitches.Num() == 0)
	{
		Json.Set(TEXT("worst_frame"), nullptr)
			.Set(TEXT("top_timers"), FJsonDomBuilder::FArray())
			.Set(TEXT("worst_frame_top_timers"), FJsonDomBuilder::FArray());
		return Json.ToString<TCondensedJsonPrintPolicy>();
	}

	// Hitches were built from chronologically-ordered frame start times, so
	// `Hitches` is already sorted by `Start` and the windows are non-overlapping
	// (each Hitch.End is the next frame's start time, which is <= the next hitch's
	// Start). That lets us binary-search per event instead of linear-scanning
	// every hitch -- collapses the inner factor from O(|hitches|) to O(log|hitches|).
	const TMap<uint32, TArray<FScopeEvent>>& AllScopeEvents = Session.GetScopeEvents();
	const TMap<uint32, FTimerInfo>& TimerInfoMap = Session.GetTimerInfoMap();
	TMap<uint32, TArray<FScopeEvent>> HitchEvents;

	for (const TPair<uint32, TArray<FScopeEvent>>& TimerPair : AllScopeEvents)
	{
		uint32 TimerId = TimerPair.Key;
		for (const FScopeEvent& Ev : TimerPair.Value)
		{
			const int32 Upper = Algo::UpperBound(Hitches, Ev.StartTime,
				[](double EventStart, const FHitchFrame& Hitch) { return EventStart < Hitch.Start; });
			if (Upper == 0)
			{
				continue;
			}
			const FHitchFrame& Candidate = Hitches[Upper - 1];
			if (Ev.StartTime >= Candidate.Start && Ev.StartTime < Candidate.End)
			{
				HitchEvents.FindOrAdd(TimerId).Add(Ev);
			}
		}
	}

	TArray<FTimerAggregation> HitchTimers;
	for (const TPair<uint32, TArray<FScopeEvent>>& Pair : HitchEvents)
	{
		const FTimerInfo* Info = TimerInfoMap.Find(Pair.Key);
		FString Name = Info ? Info->Name : FString::Printf(TEXT("Timer_%u"), Pair.Key);
		HitchTimers.Add(TraceAnalysisCore::AggregateTimer(Pair.Key, Name, Pair.Value));
	}

	HitchTimers.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
	{
		return A.TotalInclusiveTime > B.TotalInclusiveTime;
	});
	if (TopN > 0 && HitchTimers.Num() > TopN)
	{
		HitchTimers.SetNum(TopN);
	}

	double WorstStart = (*StartTimes)[WorstFrameIndex];
	double WorstEnd = (*StartTimes)[WorstFrameIndex + 1];
	TArray<FTimerAggregation> WorstTimers = Session.GetTimerAggregationsInWindow(WorstStart, WorstEnd, 10);

	return Json
		.Set(TEXT("worst_frame"), FJsonDomBuilder::FObject()
			.Set(TEXT("index"), WorstFrameIndex)
			.Set(TEXT("duration_ms"), FMath::RoundToDouble(WorstMs * 100.0) / 100.0))
		.Set(TEXT("top_timers"), MakeTimerArray(HitchTimers))
		.Set(TEXT("worst_frame_top_timers"), MakeTimerArray(WorstTimers))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceCompareFrames(
	const FInsightsTraceSession& SessionA, const FString& SessionIdA,
	const FInsightsTraceSession& SessionB, const FString& SessionIdB,
	int32 RangeAStart, int32 RangeAEnd,
	int32 RangeBStart, int32 RangeBEnd,
	const FString& FrameType, int32 TopN,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!SessionA.IsLoaded() || !SessionB.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	const bool bCrossSession = &SessionA != &SessionB;

	uint8 FrameTypeId = (FrameType == TEXT("render")) ? 1 : 0;
	// As TraceFrameDetails: a range past a trace's frames is an error, never a clamped window, since the response
	// echoes the ranges and counts their frames.
	const FString RangeAError = FrameRangeError(SessionA, FrameTypeId, RangeAStart, RangeAEnd);
	if (!RangeAError.IsEmpty())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Range A: ") + RangeAError).ToString<TCondensedJsonPrintPolicy>();
	}
	const FString RangeBError = FrameRangeError(SessionB, FrameTypeId, RangeBStart, RangeBEnd);
	if (!RangeBError.IsEmpty())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Range B: ") + RangeBError).ToString<TCondensedJsonPrintPolicy>();
	}
	double WindowAStart = 0.0;
	double WindowAEnd = 0.0;
	double WindowBStart = 0.0;
	double WindowBEnd = 0.0;
	if (!SessionA.GetFrameTimeWindow(FrameTypeId, RangeAStart, RangeAEnd, WindowAStart, WindowAEnd))
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Range A: no frame data available.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!SessionB.GetFrameTimeWindow(FrameTypeId, RangeBStart, RangeBEnd, WindowBStart, WindowBEnd))
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Range B: no frame data available.")).ToString<TCondensedJsonPrintPolicy>();
	}

	TArray<FTimerAggregation> AggsA = SessionA.GetTimerAggregationsInWindow(WindowAStart, WindowAEnd, 0);
	TArray<FTimerAggregation> AggsB = SessionB.GetTimerAggregationsInWindow(WindowBStart, WindowBEnd, 0);

	// Within one trace timers match by id; across traces by name, since ids are per trace. A timer without
	// metadata has no name to match by: across traces its key names its trace too, so it never meets the
	// other trace's unnamed timers. The timers of one name (possible across traces) add up.
	const TMap<uint32, FTimerInfo>& TimerInfoMapA = SessionA.GetTimerInfoMap();
	const TMap<uint32, FTimerInfo>& TimerInfoMapB = SessionB.GetTimerInfoMap();
	auto NameOf = [](const TMap<uint32, FTimerInfo>& Infos, uint32 Id) -> FString
	{
		const FTimerInfo* Info = Infos.Find(Id);
		return Info ? Info->Name : FString::Printf(TEXT("Timer_%u"), Id);
	};
	auto KeyOf = [bCrossSession](const TMap<uint32, FTimerInfo>& Infos, uint32 Id, const FString& SessionId) -> FString
	{
		if (!bCrossSession)
		{
			return FString::Printf(TEXT("%u"), Id);
		}
		const FTimerInfo* Info = Infos.Find(Id);
		return Info ? Info->Name : FString::Printf(TEXT("Timer_%u (%s)"), Id, *SessionId);
	};

	// One side of a comparison: the inclusive time and the event count of the timers behind one key.
	struct FSide
	{
		double Total = 0.0;
		uint64 Count = 0;
	};
	TMap<FString, FSide> MapA;
	TMap<FString, FSide> MapB;
	for (const FTimerAggregation& A : AggsA)
	{
		FSide& Side = MapA.FindOrAdd(KeyOf(TimerInfoMapA, A.TimerId, SessionIdA));
		Side.Total += A.TotalInclusiveTime;
		Side.Count += A.Count;
	}
	for (const FTimerAggregation& B : AggsB)
	{
		FSide& Side = MapB.FindOrAdd(KeyOf(TimerInfoMapB, B.TimerId, SessionIdB));
		Side.Total += B.TotalInclusiveTime;
		Side.Count += B.Count;
	}

	TSet<FString> AllKeys;
	for (const TPair<FString, FSide>& A : MapA)
	{
		AllKeys.Add(A.Key);
	}
	for (const TPair<FString, FSide>& B : MapB)
	{
		AllKeys.Add(B.Key);
	}

	struct FEntry
	{
		FString Name;
		double TotalA = 0.0;
		double TotalB = 0.0;
		double Delta = 0.0;
		double AvgA = 0.0;
		double AvgB = 0.0;
	};

	TArray<FEntry> Entries;

	for (const FString& Key : AllKeys)
	{
		FEntry Entry;
		Entry.Name = bCrossSession
			? Key
			: NameOf(TimerInfoMapA, static_cast<uint32>(FCString::Strtoui64(*Key, nullptr, 10)));

		if (const FSide* FoundA = MapA.Find(Key))
		{
			Entry.TotalA = FoundA->Total;
			Entry.AvgA = FoundA->Count > 0 ? FoundA->Total / static_cast<double>(FoundA->Count) : 0.0;
		}
		if (const FSide* FoundB = MapB.Find(Key))
		{
			Entry.TotalB = FoundB->Total;
			Entry.AvgB = FoundB->Count > 0 ? FoundB->Total / static_cast<double>(FoundB->Count) : 0.0;
		}
		Entry.Delta = Entry.TotalB - Entry.TotalA;
		Entries.Add(MoveTemp(Entry));
	}

	Entries.Sort([](const FEntry& A, const FEntry& B)
	{
		return FMath::Abs(A.Delta) > FMath::Abs(B.Delta);
	});
	if (TopN > 0 && Entries.Num() > TopN)
	{
		Entries.SetNum(TopN);
	}

	FJsonDomBuilder::FArray TimerArr;
	for (const FEntry& Entry : Entries)
	{
		TimerArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Entry.Name)
			.Set(TEXT("total_a_ms"), FMath::RoundToDouble(Entry.TotalA * 100.0) / 100.0)
			.Set(TEXT("total_b_ms"), FMath::RoundToDouble(Entry.TotalB * 100.0) / 100.0)
			.Set(TEXT("delta_ms"),   FMath::RoundToDouble(Entry.Delta  * 100.0) / 100.0)
			.Set(TEXT("avg_a_ms"),   FMath::RoundToDouble(Entry.AvgA   * 1000.0) / 1000.0)
			.Set(TEXT("avg_b_ms"),   FMath::RoundToDouble(Entry.AvgB   * 1000.0) / 1000.0));
	}

	double WindowADurationMs = (WindowAEnd - WindowAStart) * 1000.0;
	double WindowBDurationMs = (WindowBEnd - WindowBStart) * 1000.0;

	FJsonDomBuilder::FObject Result;
	if (bCrossSession)
	{
		Result.Set(TEXT("session_id_a"), SessionIdA).Set(TEXT("session_id_b"), SessionIdB);
	}
	return Result
		.Set(TEXT("frame_type"), FrameType.IsEmpty() ? FString(TEXT("game")) : FrameType)
		.Set(TEXT("range_a"), FJsonDomBuilder::FObject()
			.Set(TEXT("start"), RangeAStart)
			.Set(TEXT("end"), RangeAEnd)
			.Set(TEXT("frame_count"), RangeAEnd - RangeAStart + 1)
			.Set(TEXT("duration_ms"), FMath::RoundToDouble(WindowADurationMs * 100.0) / 100.0))
		.Set(TEXT("range_b"), FJsonDomBuilder::FObject()
			.Set(TEXT("start"), RangeBStart)
			.Set(TEXT("end"), RangeBEnd)
			.Set(TEXT("frame_count"), RangeBEnd - RangeBStart + 1)
			.Set(TEXT("duration_ms"), FMath::RoundToDouble(WindowBDurationMs * 100.0) / 100.0))
		.Set(TEXT("timers"), TimerArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceCounterValues(
	const FInsightsTraceSession& Session,
	const FString& CounterName,
	int32 MaxSamples,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	const TMap<uint16, FCounterInfo>& CounterInfoMap = Session.GetCounterInfoMap();
	const TMap<uint16, TArray<FCounterSample>>& CounterSamplesMap = Session.GetCounterSamples();

	const int32 CountersWithSamples = CountCountersWithSamples(Session);

	if (CountersWithSamples == 0)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(
				TEXT("This trace recorded no counter data: %d counters are declared but none carry samples. ")
				TEXT("Counter values need the stats or counters trace channel, which a UEFN timing capture does not enable. ")
				TEXT("Retrying with other counter names will fail the same way."),
				CounterInfoMap.Num()))
			.Set(TEXT("declared_counters"), CounterInfoMap.Num())
			.Set(TEXT("counters_with_samples"), 0)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	uint16 FoundId = 0;
	FString FoundName;
	bool bFound = false;
	uint16 FallbackId = 0;
	FString FallbackName;

	for (const TPair<uint16, FCounterInfo>& Pair : CounterInfoMap)
	{
		if (Pair.Value.Name.Contains(CounterName))
		{
			const TArray<FCounterSample>* Samples = CounterSamplesMap.Find(Pair.Key);
			if (Samples && Samples->Num() > 0)
			{
				FoundId = Pair.Key;
				FoundName = Pair.Value.Name;
				bFound = true;
				break;
			}
			else if (FallbackId == 0)
			{
				FallbackId = Pair.Key;
				FallbackName = Pair.Value.Name;
			}
		}
	}

	if (!bFound && FallbackId != 0)
	{
		FoundId = FallbackId;
		FoundName = FallbackName;
		bFound = true;
	}

	if (!bFound)
	{
		// Error JSON carries a sample of available counter names so the caller
		// can correct its query without a separate listing call.
		FJsonDomBuilder::FArray Names;
		int32 Count = 0;
		for (const TPair<uint16, FCounterInfo>& Pair : CounterInfoMap)
		{
			if (Count++ >= 30)
			{
				break;
			}
			Names.Add(Pair.Value.Name);
		}

		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(TEXT("Counter not found: \"%s\""), *CounterName))
			.Set(TEXT("available_count"), CounterInfoMap.Num())
			.Set(TEXT("sample_names"), Names)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const TArray<FCounterSample>* Samples = CounterSamplesMap.Find(FoundId);
	if (!Samples || Samples->Num() == 0)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(
				TEXT("Counter \"%s\", matched by substring on \"%s\", has no samples. %d of %d counters in this trace do carry samples, so refine the query rather than assuming the metric was not recorded."),
				*FoundName, *CounterName, CountersWithSamples, CounterInfoMap.Num()))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const FCounterInfo& Info = CounterInfoMap.FindChecked(FoundId);

	TArray<double> Times;
	TArray<double> Values;
	TraceAnalysisCore::LTTBDownsample(*Samples, MaxSamples, Times, Values);

	FJsonDomBuilder::FArray TimeArr;
	FJsonDomBuilder::FArray ValueArr;
	for (int32 i = 0; i < Times.Num(); ++i)
	{
		TimeArr.Add(Times[i]);
		ValueArr.Add(Values[i]);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("name"), FoundName)
		.Set(TEXT("group"), Info.Group)
		.Set(TEXT("is_float"), Info.bIsFloat)
		.Set(TEXT("total_samples"), Samples->Num())
		.Set(TEXT("returned_samples"), Times.Num())
		.Set(TEXT("times"), TimeArr)
		.Set(TEXT("values"), ValueArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceRegions(
	const FInsightsTraceSession& Session,
	double StartTime,
	double EndTime,
	const FString& NameFilter,
	int32 TopN,
	const FString& SortBy,
	bool bGroupByName,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	const TArray<FRegionRecord>& AllRegions = Session.GetRegions();
	const bool bByDuration = SortBy == TEXT("duration");

	TArray<const FRegionRecord*> Matched;
	for (const FRegionRecord& Region : AllRegions)
	{
		if (!NameFilter.IsEmpty() && !Region.Name.Contains(NameFilter))
		{
			continue;
		}

		// An unterminated region (EndTime -1.0) runs to the end of the trace, so it must never
		// fail the ends-before-window-start test. Do not substitute duration_seconds here: it is
		// frame-derived, undershoots the true end, and drops open regions from tail windows.
		const bool bOpen = Region.EndTime < 0.0;
		if (!bOpen && StartTime >= 0.0 && Region.EndTime < StartTime)
		{
			continue;
		}
		if (EndTime >= 0.0 && Region.BeginTime > EndTime)
		{
			continue;
		}
		Matched.Add(&Region);
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("start_time"), StartTime)
		.Set(TEXT("end_time"), EndTime)
		.Set(TEXT("name_filter"), NameFilter)
		.Set(TEXT("sort_by"), bByDuration ? TEXT("duration") : TEXT("begin_time"))
		.Set(TEXT("group_by_name"), bGroupByName)
		.Set(TEXT("total_regions"), AllRegions.Num())
		.Set(TEXT("matched"), Matched.Num());

	if (bGroupByName)
	{
		// One row per name: a trace with thousands of <SlowTask> regions becomes one line.
		struct FGroup
		{
			FString Name;
			int32 Count = 0;
			int32 Unterminated = 0;
			double TotalSeconds = 0.0;
			double MaxSeconds = 0.0;
			double FirstBegin = std::numeric_limits<double>::max();
		};
		TArray<FGroup> Groups;
		TMap<FString, int32> GroupIndex;
		for (const FRegionRecord* Region : Matched)
		{
			int32* Index = GroupIndex.Find(Region->Name);
			if (Index == nullptr)
			{
				Index = &GroupIndex.Add(Region->Name, Groups.Num());
				Groups.AddDefaulted_GetRef().Name = Region->Name;
			}
			FGroup& Group = Groups[*Index];
			++Group.Count;
			if (Region->EndTime < 0.0)
			{
				++Group.Unterminated;
			}
			else
			{
				const double Seconds = Region->EndTime - Region->BeginTime;
				Group.TotalSeconds += Seconds;
				Group.MaxSeconds = FMath::Max(Group.MaxSeconds, Seconds);
			}
			Group.FirstBegin = FMath::Min(Group.FirstBegin, Region->BeginTime);
		}
		Groups.StableSort([bByDuration](const FGroup& A, const FGroup& B)
		{
			return bByDuration ? A.TotalSeconds > B.TotalSeconds : A.FirstBegin < B.FirstBegin;
		});
		if (TopN > 0 && Groups.Num() > TopN)
		{
			Groups.SetNum(TopN);
		}
		FJsonDomBuilder::FArray GroupArr;
		for (const FGroup& Group : Groups)
		{
			GroupArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), Group.Name)
				.Set(TEXT("count"), Group.Count)
				.Set(TEXT("unterminated"), Group.Unterminated)
				.Set(TEXT("total_s"), Group.TotalSeconds)
				.Set(TEXT("max_s"), Group.MaxSeconds)
				.Set(TEXT("first_begin_s"), Group.FirstBegin));
		}
		return Result
			.Set(TEXT("returned"), Groups.Num())
			.Set(TEXT("groups"), GroupArr)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	// By begin time, or by duration with the unterminated regions (of unknown duration) last. The predicate takes the
	// records: TArray::StableSort dereferences pointer elements for it (TDereferenceWrapper).
	Matched.StableSort([bByDuration](const FRegionRecord& A, const FRegionRecord& B)
	{
		if (!bByDuration)
		{
			return A.BeginTime < B.BeginTime;
		}
		const bool bOpenA = A.EndTime < 0.0;
		const bool bOpenB = B.EndTime < 0.0;
		if (bOpenA != bOpenB)
		{
			return !bOpenA;
		}
		return (A.EndTime - A.BeginTime) > (B.EndTime - B.BeginTime);
	});
	if (TopN > 0 && Matched.Num() > TopN)
	{
		Matched.SetNum(TopN);
	}

	FJsonDomBuilder::FArray RegionArr;
	for (const FRegionRecord* Region : Matched)
	{
		// duration_s carries the -1.0 sentinel for an open region -- never a computed value,
		// since the end is genuinely unknown.
		const bool bOpen = Region->EndTime < 0.0;
		RegionArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Region->Name)
			.Set(TEXT("begin_s"), Region->BeginTime)
			.Set(TEXT("end_s"), Region->EndTime)
			.Set(TEXT("duration_s"), bOpen ? -1.0 : (Region->EndTime - Region->BeginTime)));
	}

	return Result
		.Set(TEXT("returned"), Matched.Num())
		.Set(TEXT("regions"), RegionArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceCsvFrames(
	const FInsightsTraceSession& Session,
	double StartTime,
	double EndTime,
	int32 MaxSamples,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsCsvFramesModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without CSV frame analysis. Call trace_open again with include_csv_frames=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasCsvFrameData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no CSV frame-number data. The 'Frame' timer carries no CSV frame breadcrumb (requires a capture taken with the cpu channel while the CSV profiler is running).")).ToString<TCondensedJsonPrintPolicy>();
	}

	// Window filter: pairs whose time falls INSIDE [StartTime, EndTime]; a negative bound is
	// unbounded. A point sequence has no extent, so there are no overlap semantics here
	// (contrast trace_regions). Reuses FCounterSample so the LTTB cap below is literally the
	// trace_counter_values convention; csv_frame promotes int64 -> double exactly like counter
	// values do (SessionRecords.h).
	const TArray<TPair<double, int64>>& Pairs = Session.GetCsvFrameNumbers();
	TArray<FCounterSample> Windowed;
	Windowed.Reserve(Pairs.Num());
	for (const TPair<double, int64>& Pair : Pairs)
	{
		if (StartTime >= 0.0 && Pair.Key < StartTime)
		{
			continue;
		}
		if (EndTime >= 0.0 && Pair.Key > EndTime)
		{
			continue;
		}
		Windowed.Add({ Pair.Key, static_cast<double>(Pair.Value) });
	}

	TArray<double> Times;
	TArray<double> Values;
	TraceAnalysisCore::LTTBDownsample(Windowed, MaxSamples, Times, Values);

	FJsonDomBuilder::FArray TimeArr;
	FJsonDomBuilder::FArray FrameArr;
	for (int32 i = 0; i < Times.Num(); ++i)
	{
		TimeArr.Add(Times[i]);
		FrameArr.Add(Values[i]);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("start_time"), StartTime)
		.Set(TEXT("end_time"), EndTime)
		.Set(TEXT("total_samples"), Windowed.Num())
		.Set(TEXT("returned_samples"), Times.Num())
		.Set(TEXT("times"), TimeArr)
		.Set(TEXT("csv_frames"), FrameArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

namespace
{
	const TCHAR* const NoGpuDataError = TEXT("This trace contains no GPU data. Recapture with the gpu trace channel (-trace=gpu, or -trace=default which includes it). If the trace is from an older engine version, its GPU data may be in the old GPU profiler format.");
	const TCHAR* const NoGpuWorkError = TEXT("This trace has GPU queues but no GpuWork events, so GPU frame time is not available. The platform RHI may not send GPU work events.");
	const TCHAR* const DefaultBudgetWarning = TEXT("budget_ms not given: the default 33.3 ms is used.");
	const TCHAR* const DrawEventsWarning = TEXT("Draw events are on: GPU times can be inflated.");

	// The not-loaded / not-enabled preconditions shared by the GPU tools. With bNeedsGpuData, a trace with no GPU
	// queue is an error too. With bNeedsGpuWork, a trace with no GPU queue and a trace with queues but no GpuWork
	// events are errors; for queues without any GPU scope or with no interval kept, the error says so, with the load
	// warnings for dropped events (MakeNoGpuTimesWarnings, joined), and names -nullrhi when it applies.
	bool CheckGpuSession(const FInsightsTraceSession& Session, bool bNeedsGpuData, bool bNeedsGpuWork, FString& OutErrorJson)
	{
		const TCHAR* Error = nullptr;
		FString NoGpuTimes; // owns the text Error points to
		if (!Session.IsLoaded())
		{
			Error = TEXT("No trace loaded. Use trace_open first.");
		}
		else if (!Session.IsGpuModeEnabled())
		{
			Error = TEXT("Trace was opened without GPU analysis. Call trace_open again with include_gpu=true.");
		}
		else if ((bNeedsGpuData || bNeedsGpuWork) && Session.GetGpuData().Queues.IsEmpty())
		{
			Error = NoGpuDataError;
		}
		else if (bNeedsGpuWork && !Session.GetGpuData().HasGpuWork())
		{
			NoGpuTimes = FString::Join(MakeNoGpuTimesWarnings(Session), TEXT(" "));
			Error = NoGpuTimes.IsEmpty() ? NoGpuWorkError : *NoGpuTimes;
		}
		if (Error != nullptr)
		{
			OutErrorJson = FJsonDomBuilder::FObject().Set(TEXT("error"), Error).ToString<TCondensedJsonPrintPolicy>();
			return false;
		}
		return true;
	}

	// Rounds to 2 decimals.
	double Round2(double Value)
	{
		return FMath::RoundToDouble(Value * 100.0) / 100.0;
	}

	// Rounds to 3 decimals.
	double Round3(double Value)
	{
		return FMath::RoundToDouble(Value * 1000.0) / 1000.0;
	}

	// One queue's values over a time window, not rounded: idle and the percentages come from the unrounded values.
	struct FGpuQueueValues
	{
		FGpuQueueWindowStats Stats;
		double BusyMs = 0.0;
		double WaitMs = 0.0;
		double IdleMs = 0.0;
		double BusyPct = 0.0;
		double WaitPct = 0.0;
		double IdlePct = 0.0;
		double AvgBusyMsPerFrame = 0.0;
	};

	struct FGpuQueueWindowValues
	{
		double RangeStart = 0.0;
		double RangeEnd = 0.0;
		double RangeMs = 0.0;
		TArray<FGpuQueueValues> Queues; // one entry per FGpuData::Queues entry, in the same order
	};

	// The window decides which intervals count: the ones that start in [StartTime, EndTime). An omitted (negative)
	// start is the start of the GPU data. An omitted end sets no limit, so an interval that starts at the end of the GPU
	// data still counts. The range is the window clamped to the GPU data (0 to 0 with no interval), so time before the
	// first or after the last interval is not idle. A range that would end before it starts is empty.
	FGpuQueueWindowValues ComputeGpuQueueValues(const FGpuData& GpuData, double StartTime, double EndTime)
	{
		double DataStart = 0.0;
		double DataEnd = 0.0;
		GpuData.GetTimeSpan(DataStart, DataEnd);
		const double WindowStart = StartTime >= 0.0 ? StartTime : DataStart;
		const double WindowEnd = EndTime >= 0.0 ? EndTime : std::numeric_limits<double>::max();

		FGpuQueueWindowValues Result;
		Result.RangeStart = FMath::Clamp(WindowStart, DataStart, DataEnd);
		Result.RangeEnd = FMath::Max(FMath::Clamp(WindowEnd, DataStart, DataEnd), Result.RangeStart);
		Result.RangeMs = (Result.RangeEnd - Result.RangeStart) * 1000.0;
		const double PctPerMs = Result.RangeMs > 0.0 ? 100.0 / Result.RangeMs : 0.0;

		for (const FGpuQueueWindowStats& Stats : GpuData.ComputeQueueWindowStats(WindowStart, WindowEnd))
		{
			FGpuQueueValues& Values = Result.Queues.AddDefaulted_GetRef();
			Values.Stats = Stats;
			Values.BusyMs = Stats.BusySeconds * 1000.0;
			Values.WaitMs = Stats.WaitSeconds * 1000.0;
			// An interval that starts in the window counts whole, so busy + wait can pass the range: idle is then 0.
			Values.IdleMs = FMath::Max(0.0, Result.RangeMs - Values.BusyMs - Values.WaitMs);
			Values.BusyPct = Values.BusyMs * PctPerMs;
			Values.WaitPct = Values.WaitMs * PctPerMs;
			Values.IdlePct = Values.IdleMs * PctPerMs;
			Values.AvgBusyMsPerFrame = Stats.NumFramesWithWork > 0 ? Values.BusyMs / Stats.NumFramesWithWork : 0.0;
		}
		return Result;
	}

	// min, avg and p50 of sorted values that are not empty; with bFull also p95, p99 and max.
	FJsonDomBuilder::FObject MakeDistribution(const TArray<double>& SortedValues, bool bFull)
	{
		double Sum = 0.0;
		for (double Value : SortedValues)
		{
			Sum += Value;
		}
		FJsonDomBuilder::FObject Distribution;
		Distribution.Set(TEXT("min"), Round2(SortedValues[0]))
			.Set(TEXT("avg"), Round2(Sum / SortedValues.Num()))
			.Set(TEXT("p50"), Round2(TraceAnalysisCore::ComputePercentile(SortedValues, 50.0)));
		if (bFull)
		{
			Distribution.Set(TEXT("p95"), Round2(TraceAnalysisCore::ComputePercentile(SortedValues, 95.0)))
				.Set(TEXT("p99"), Round2(TraceAnalysisCore::ComputePercentile(SortedValues, 99.0)))
				.Set(TEXT("max"), Round2(SortedValues.Last()));
		}
		return Distribution;
	}

	// The budget keys of the GPU frame tools, in their order.
	void SetBudgetValues(FJsonDomBuilder::FObject& Json, const FGpuFrameSummary& Summary, double BudgetMs, bool bBudgetGiven)
	{
		const double PctPerFrame = Summary.NumFrames > 0 ? 100.0 / Summary.NumFrames : 0.0;
		Json.Set(TEXT("budget_ms"), BudgetMs)
			.Set(TEXT("budget_source"), bBudgetGiven ? TEXT("argument") : TEXT("default"))
			.Set(TEXT("over_budget_count"), Summary.OverBudgetCount)
			.Set(TEXT("over_budget_pct"), Round2(Summary.OverBudgetCount * PctPerFrame))
			.Set(TEXT("max_queue_over_budget_count"), Summary.MaxQueueOverBudgetCount)
			.Set(TEXT("max_queue_over_budget_pct"), Round2(Summary.MaxQueueOverBudgetCount * PctPerFrame));
	}
}

FString TraceGpuQueues(const FInsightsTraceSession& Session, double StartTime, double EndTime, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckGpuSession(Session, /*bNeedsGpuData*/ true, /*bNeedsGpuWork*/ false, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FGpuData& GpuData = Session.GetGpuData();
	const FGpuQueueWindowValues Window = ComputeGpuQueueValues(GpuData, StartTime, EndTime);
	FJsonDomBuilder::FArray QueueArr;
	for (int32 Index = 0; Index < GpuData.Queues.Num(); ++Index)
	{
		const FGpuQueueInfo& Queue = GpuData.Queues[Index];
		const FGpuQueueValues& Values = Window.Queues[Index];
		QueueArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Queue.GetDisplayName())
			.Set(TEXT("gpu"), static_cast<int32>(Queue.Gpu))
			.Set(TEXT("type"), Queue.Name)
			.Set(TEXT("index"), static_cast<int32>(Queue.Index))
			.Set(TEXT("work_count"), Values.Stats.WorkCount)
			.Set(TEXT("zero_length_work_count"), Values.Stats.ZeroLengthWorkCount)
			.Set(TEXT("busy_ms"), Round2(Values.BusyMs))
			.Set(TEXT("wait_ms"), Round2(Values.WaitMs))
			.Set(TEXT("idle_ms"), Round2(Values.IdleMs))
			.Set(TEXT("busy_pct"), Round2(Values.BusyPct))
			.Set(TEXT("wait_pct"), Round2(Values.WaitPct))
			.Set(TEXT("idle_pct"), Round2(Values.IdlePct))
			.Set(TEXT("avg_busy_ms_per_frame"), Round2(Values.AvgBusyMsPerFrame)));
	}

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("range"), FJsonDomBuilder::FObject()
			.Set(TEXT("start_s"), Round3(Window.RangeStart))
			.Set(TEXT("end_s"), Round3(Window.RangeEnd))
			.Set(TEXT("range_ms"), Round2(Window.RangeMs)))
		.Set(TEXT("queue_count"), GpuData.Queues.Num())
		.Set(TEXT("queues"), QueueArr);

	// Set only for GPU data with no GPU time (queues without GPU scopes, no interval kept), whose values are all 0, so
	// the result for a trace with GPU times keeps its key set.
	const TArray<FString> NoGpuTimes = MakeNoGpuTimesWarnings(Session);
	if (!NoGpuTimes.IsEmpty())
	{
		FJsonDomBuilder::FArray NoGpuTimesArr;
		for (const FString& Warning : NoGpuTimes)
		{
			NoGpuTimesArr.Add(Warning);
		}
		Json.Set(TEXT("warnings"), NoGpuTimesArr);
	}

	return Json.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceGpuFrameSummary(const FInsightsTraceSession& Session, double BudgetMs, bool bBudgetGiven, double StartTime, double EndTime, int32 TopN, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckGpuSession(Session, /*bNeedsGpuData*/ true, /*bNeedsGpuWork*/ true, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FGpuData& GpuData = Session.GetGpuData();
	const FGpuFrameSummary Summary = GpuData.ComputeFrameSummary(StartTime, EndTime, BudgetMs, TopN);
	const bool bHasFrames = Summary.NumFrames > 0;

	// With no frame in the range there is nothing to distribute: no frame times and no distributions.
	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("metric"), TEXT("gpuwork_union"))
		.Set(TEXT("gpu_frame_count"), Summary.NumFrames);
	if (bHasFrames)
	{
		Json.Set(TEXT("first_frame_s"), Round3(GpuData.Frames[Summary.FirstFrame].StartTime))
			.Set(TEXT("last_frame_s"), Round3(GpuData.Frames[Summary.FirstFrame + Summary.NumFrames - 1].StartTime))
			.Set(TEXT("gpu_time_ms"), MakeDistribution(Summary.GpuTimeMs, true))
			.Set(TEXT("max_queue_busy_ms"), MakeDistribution(Summary.MaxQueueBusyMs, true))
			.Set(TEXT("idle_ms"), MakeDistribution(Summary.IdleMs, false));
	}
	SetBudgetValues(Json, Summary, BudgetMs, bBudgetGiven);

	FJsonDomBuilder::FArray QueueArr;
	for (int32 QueueIndex = 0; QueueIndex < GpuData.Queues.Num(); ++QueueIndex)
	{
		const FGpuFrameSummary::FQueue& Queue = Summary.Queues[QueueIndex];
		FJsonDomBuilder::FObject QueueJson;
		QueueJson.Set(TEXT("name"), GpuData.Queues[QueueIndex].GetDisplayName())
			.Set(TEXT("frames_with_work"), Queue.NumFramesWithWork);
		if (bHasFrames)
		{
			QueueJson.Set(TEXT("busy_ms"), MakeDistribution(Queue.BusyMs, true))
				.Set(TEXT("wait_ms"), MakeDistribution(Queue.WaitMs, true));
		}
		QueueArr.Add(QueueJson);
	}
	Json.Set(TEXT("queues"), QueueArr)
		.Set(TEXT("top_n"), TopN);

	FJsonDomBuilder::FArray WorstArr;
	for (int32 FrameIndex : Summary.WorstFrames)
	{
		const FGpuFrame& Frame = GpuData.Frames[FrameIndex];
		FJsonDomBuilder::FObject BusyJson;
		FJsonDomBuilder::FObject WaitJson;
		for (int32 QueueIndex = 0; QueueIndex < GpuData.Queues.Num(); ++QueueIndex)
		{
			const FString QueueName = GpuData.Queues[QueueIndex].GetDisplayName();
			const FGpuFrameQueueValues& Values = GpuData.GetFrameQueue(FrameIndex, QueueIndex);
			BusyJson.Set(QueueName, Round2(Values.BusySeconds * 1000.0));
			WaitJson.Set(QueueName, Round2(Values.WaitSeconds * 1000.0));
		}
		WorstArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("gpu_frame"), Frame.Frame)
			.Set(TEXT("start_s"), Round3(Frame.StartTime))
			.Set(TEXT("gpu_time_ms"), Round2(Frame.UnionSeconds * 1000.0))
			.Set(TEXT("max_queue_busy_ms"), Round2(GpuData.GetFrameMaxQueueBusySeconds(FrameIndex) * 1000.0))
			.Set(TEXT("span_ms"), Round2(GpuData.GetFrameSpanSeconds(FrameIndex) * 1000.0))
			.Set(TEXT("busy_ms"), BusyJson)
			.Set(TEXT("wait_ms"), WaitJson));
	}
	Json.Set(TEXT("worst_frames"), WorstArr);

	FJsonDomBuilder::FArray WarningsArr;
	if (!bBudgetGiven)
	{
		WarningsArr.Add(DefaultBudgetWarning);
	}
	if (GpuData.NumDrawEventScopes > 0)
	{
		WarningsArr.Add(DrawEventsWarning);
	}
	if (!bHasFrames)
	{
		WarningsArr.Add(TEXT("No GPU frame starts in [start_time, end_time)."));
	}
	// Set only when there is a warning, like trace_open.
	if (WarningsArr.Num() > 0)
	{
		Json.Set(TEXT("warnings"), WarningsArr);
	}

	return Json.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceGpuOverview(const FInsightsTraceSession& Session, double BudgetMs, bool bBudgetGiven, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckGpuSession(Session, /*bNeedsGpuData*/ false, /*bNeedsGpuWork*/ false, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	// This tool says which GPU data the trace has, so missing data is an answer, not an error. The trace_open warnings
	// come too: GPU events on queues the trace never declares were dropped, and leave no queue.
	const FGpuData& GpuData = Session.GetGpuData();
	if (GpuData.Queues.IsEmpty())
	{
		FJsonDomBuilder::FArray NoQueueWarnings;
		NoQueueWarnings.Add(NoGpuDataError);
		for (const FString& Warning : MakeGpuLoadWarnings(Session))
		{
			NoQueueWarnings.Add(Warning);
		}
		return FJsonDomBuilder::FObject()
			.Set(TEXT("gpu_data"), TEXT("none"))
			.Set(TEXT("warnings"), NoQueueWarnings)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const FSessionMetadata& Meta = Session.GetSessionMetadata();
	const TCHAR* ConfigName = GetConfigurationName(Meta);

	// The same values as trace_gpu_queues with no window.
	const FGpuQueueWindowValues Window = ComputeGpuQueueValues(GpuData, -1.0, -1.0);
	FJsonDomBuilder::FArray QueueArr;
	for (int32 Index = 0; Index < GpuData.Queues.Num(); ++Index)
	{
		const FGpuQueueValues& Values = Window.Queues[Index];
		QueueArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), GpuData.Queues[Index].GetDisplayName())
			.Set(TEXT("avg_busy_ms_per_frame"), Round2(Values.AvgBusyMsPerFrame))
			.Set(TEXT("busy_pct"), Round2(Values.BusyPct)));
	}

	// "empty": the trace declares GPU queues, but there is no GPU scope on them (a -nullrhi run).
	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("gpu_data"), GpuData.HasNoGpuScopes() ? TEXT("empty") : TEXT("available"))
		.Set(TEXT("configuration"), FString(ConfigName))
		.Set(TEXT("capabilities"), FJsonDomBuilder::FObject()
			.Set(TEXT("gpu_work"), GpuData.HasGpuWork())
			.Set(TEXT("gpu_wait"), GpuData.HasGpuWait())
			.Set(TEXT("breadcrumbs"), GpuData.NumBreadcrumbs > 0)
			.Set(TEXT("rdg_pass_name_scopes"), static_cast<double>(GpuData.NumRdgPassNameScopes))
			.Set(TEXT("draw_scopes"), static_cast<double>(GpuData.NumDrawEventScopes)))
		.Set(TEXT("queues"), QueueArr);

	// GPU frame time needs GpuWork. The budget and draw-event warnings qualify the frame values, so they come with them.
	FJsonDomBuilder::FArray WarningsArr;
	if (GpuData.HasGpuWork())
	{
		// The same values as trace_gpu_frame_summary with no range.
		const FGpuFrameSummary Summary = GpuData.ComputeFrameSummary(-1.0, -1.0, BudgetMs, 0);
		const bool bHasFrames = Summary.NumFrames > 0;
		Json.Set(TEXT("gpu_frame_count"), Summary.NumFrames);
		if (bHasFrames)
		{
			Json.Set(TEXT("first_frame_s"), Round3(GpuData.Frames[Summary.FirstFrame].StartTime))
				.Set(TEXT("last_frame_s"), Round3(GpuData.Frames[Summary.FirstFrame + Summary.NumFrames - 1].StartTime));
		}
		Json.Set(TEXT("metric"), TEXT("gpuwork_union"));
		if (bHasFrames)
		{
			Json.Set(TEXT("gpu_time_ms"), MakeDistribution(Summary.GpuTimeMs, true))
				.Set(TEXT("max_queue_busy_ms"), MakeDistribution(Summary.MaxQueueBusyMs, true));
		}
		SetBudgetValues(Json, Summary, BudgetMs, bBudgetGiven);

		if (!bBudgetGiven)
		{
			WarningsArr.Add(DefaultBudgetWarning);
		}
		if (GpuData.NumDrawEventScopes > 0)
		{
			WarningsArr.Add(DrawEventsWarning);
		}
	}

	// A TMap has no order: sort by counter id, the order in which the analyzer creates the counters.
	TArray<const FCounterInfo*> GpuCounters;
	for (const TPair<uint16, FCounterInfo>& Pair : Session.GetCounterInfoMap())
	{
		const FString& Name = Pair.Value.Name;
		if (Name.StartsWith(TEXT("NumDraws_GPU"), ESearchCase::CaseSensitive) || Name.StartsWith(TEXT("NumPrimitives_GPU"), ESearchCase::CaseSensitive))
		{
			GpuCounters.Add(&Pair.Value);
		}
	}
	// TArray::Sort dereferences pointer elements for the predicate.
	GpuCounters.Sort([](const FCounterInfo& A, const FCounterInfo& B)
	{
		return A.CounterId < B.CounterId;
	});
	FJsonDomBuilder::FArray CounterArr;
	for (const FCounterInfo* Counter : GpuCounters)
	{
		CounterArr.Add(Counter->Name);
	}
	Json.Set(TEXT("gpu_counters"), CounterArr);

	for (const FString& Warning : MakeGpuLoadWarnings(Session))
	{
		WarningsArr.Add(Warning);
	}
	// Set only when there is a warning, like trace_open.
	if (WarningsArr.Num() > 0)
	{
		Json.Set(TEXT("warnings"), WarningsArr);
	}

	return Json.ToString<TCondensedJsonPrintPolicy>();
}

static uint8 ParseVerbosity(const FString& VerbosityStr)
{
	return static_cast<uint8>(ParseLogVerbosityFromString(VerbosityStr));
}

static const TCHAR* VerbosityToString(uint8 V)
{
	return ::ToString(static_cast<ELogVerbosity::Type>(V));
}

/** The label both log tools give a message without a category; a category filter matches it too. */
static FString LogCategoryLabel(const FString& Category)
{
	return Category.IsEmpty() ? FString(TEXT("<uncategorized>")) : Category;
}

FString TraceLogSummary(
	const FInsightsTraceSession& Session,
	const FString& MinVerbosity,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint8 MinVerbosityLevel = ParseVerbosity(MinVerbosity);
	const TArray<FLogEntry>& Logs = Session.GetLogMessages();

	TMap<uint8, int32> VerbosityCounts;
	TMap<FString, int32> CategoryCounts;
	int32 FilteredCount = 0;

	for (const FLogEntry& Entry : Logs)
	{
		VerbosityCounts.FindOrAdd(Entry.Verbosity)++;
		if (Entry.Verbosity <= MinVerbosityLevel)
		{
			FilteredCount++;
			CategoryCounts.FindOrAdd(Entry.Category)++;
		}
	}

	// Always emit all 7 known verbosity levels so callers get a stable shape.
	FJsonDomBuilder::FObject ByVerb;
	for (uint8 V = 1; V <= 7; ++V)
	{
		int32* Count = VerbosityCounts.Find(V);
		ByVerb.Set(FString(VerbosityToString(V)), Count ? *Count : 0);
	}

	TArray<TPair<FString, int32>> SortedCats;
	for (const TPair<FString, int32>& Pair : CategoryCounts)
	{
		SortedCats.Add(TPair<FString, int32>(Pair.Key, Pair.Value));
	}
	SortedCats.Sort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B)
	{
		return A.Value > B.Value;
	});

	FJsonDomBuilder::FArray CatArr;
	int32 Shown = 0;
	for (const TPair<FString, int32>& Cat : SortedCats)
	{
		if (Shown++ >= 20)
		{
			break;
		}
		CatArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("category"), LogCategoryLabel(Cat.Key))
			.Set(TEXT("count"), Cat.Value));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("total_messages"), Logs.Num())
		.Set(TEXT("by_verbosity"), ByVerb)
		.Set(TEXT("min_verbosity"), FString(VerbosityToString(MinVerbosityLevel)))
		.Set(TEXT("filtered_count"), FilteredCount)
		.Set(TEXT("top_categories"), CatArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceLogMessages(
	const FInsightsTraceSession& Session,
	const FString& MinVerbosity,
	const FString& Category,
	double StartTime,
	double EndTime,
	int32 MaxMessages,
	bool& bOutIsError)
{
	bOutIsError = false;
	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	uint8 MinVerbosityLevel = ParseVerbosity(MinVerbosity);
	const TArray<FLogEntry>& Logs = Session.GetLogMessages();

	FJsonDomBuilder::FArray MsgArr;
	int32 Returned = 0;
	int32 TotalMatched = 0;

	for (const FLogEntry& Entry : Logs)
	{
		if (Entry.Verbosity > MinVerbosityLevel)
		{
			continue;
		}
		const FString CategoryLabel = LogCategoryLabel(Entry.Category);
		if (!Category.IsEmpty() && !CategoryLabel.Contains(Category))
		{
			continue;
		}
		if (StartTime >= 0.0 && Entry.Time < StartTime)
		{
			continue;
		}
		if (EndTime >= 0.0 && Entry.Time > EndTime)
		{
			continue;
		}

		TotalMatched++;
		if (Returned < MaxMessages)
		{
			// Microseconds, as the CLI's log records have, so the two outputs can be joined on time.
			MsgArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("time"), FMath::RoundToDouble(Entry.Time * 1000000.0) / 1000000.0)
				.Set(TEXT("verbosity"), FString(VerbosityToString(Entry.Verbosity)))
				.Set(TEXT("category"), CategoryLabel)
				.Set(TEXT("message"), Entry.Message));
			Returned++;
		}
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("min_verbosity"), FString(VerbosityToString(MinVerbosityLevel)))
		.Set(TEXT("category"), Category)
		.Set(TEXT("start_time"), StartTime)
		.Set(TEXT("end_time"), EndTime)
		.Set(TEXT("total_matched"), TotalMatched)
		.Set(TEXT("returned"), Returned)
		.Set(TEXT("messages"), MsgArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceObjectOverview(const FInsightsTraceSession& Session, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	if (!Session.IsObjectsModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Trace was opened without object analysis. Call trace_open again with include_objects=true."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const FObjectSnapshotOverview& Overview = Session.GetObjectSnapshotOverview();
	if (!Overview.bHasObjectData)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("This trace contains no UObject snapshot. A UEFN memory snapshot carries one; a timing capture does not."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FObject Result;
	Result
		.Set(TEXT("snapshot_count"), static_cast<int64>(Overview.SnapshotCount))
		.Set(TEXT("snapshot_time_seconds"), FMath::RoundToDouble(Overview.SnapshotTime * 100.0) / 100.0)
		.Set(TEXT("object_count"), static_cast<int64>(Overview.ObjectCount))
		.Set(TEXT("class_count"), Overview.ClassCount)
		.Set(TEXT("reference_count"), static_cast<int64>(Overview.ReferenceCount))
		.Set(TEXT("traced_object_array_num"), static_cast<int64>(Overview.TracedObjectArrayNum))
		.Set(TEXT("has_total_memory_sizes"), Overview.bHasTotalMemorySizes)
		.Set(TEXT("total_system_memory_bytes"), static_cast<int64>(Overview.TotalSystemMemoryBytes))
		.Set(TEXT("total_video_memory_bytes"), static_cast<int64>(Overview.TotalVideoMemoryBytes));

	return Result.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceObjectClasses(const FInsightsTraceSession& Session, int32 TopN, const FString& SortBy, const FString& NameFilter, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	if (!Session.IsObjectsModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Trace was opened without object analysis. Call trace_open again with include_objects=true."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const FObjectSnapshotOverview& Overview = Session.GetObjectSnapshotOverview();
	if (!Overview.bHasObjectData)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("This trace contains no UObject snapshot. A UEFN memory snapshot carries one; a timing capture does not."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	if (!SortBy.IsEmpty() && SortBy != TEXT("instance_count") && SortBy != TEXT("system_bytes") && SortBy != TEXT("video_bytes"))
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(TEXT("unknown sort_by '%s'; valid: instance_count, system_bytes, video_bytes"), *SortBy))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const TArray<FObjectClassAggregate> Aggregates = Session.GetObjectClassAggregates(TopN, SortBy, NameFilter);

	FJsonDomBuilder::FArray Classes;
	for (const FObjectClassAggregate& Aggregate : Aggregates)
	{
		Classes.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("class_name"), Aggregate.ClassName)
			.Set(TEXT("instance_count"), static_cast<int64>(Aggregate.InstanceCount))
			.Set(TEXT("system_bytes"), static_cast<int64>(Aggregate.SystemMemoryBytes))
			.Set(TEXT("video_bytes"), static_cast<int64>(Aggregate.VideoMemoryBytes)));
	}

	FJsonDomBuilder::FObject Result;
	Result
		.Set(TEXT("total_classes"), Overview.ClassCount)
		.Set(TEXT("returned"), Aggregates.Num())
		.Set(TEXT("sort_by"), SortBy.IsEmpty() ? TEXT("instance_count") : SortBy)
		.Set(TEXT("filter"), NameFilter)
		.Set(TEXT("classes"), Classes);

	return Result.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceObjectInstances(const FInsightsTraceSession& Session, int32 TopN, const FString& SortBy, const FString& ClassFilter, const FString& NameFilter, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	if (!Session.IsObjectsModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Trace was opened without object analysis. Call trace_open again with include_objects=true."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	if (!Session.GetObjectSnapshotOverview().bHasObjectData)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("This trace contains no UObject snapshot. A UEFN memory snapshot carries one; a timing capture does not."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	if (!SortBy.IsEmpty() && SortBy != TEXT("system_bytes") && SortBy != TEXT("video_bytes"))
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(TEXT("unknown sort_by '%s'; valid: system_bytes, video_bytes"), *SortBy))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const TArray<FObjectInstance> Instances = Session.GetObjectInstances(TopN, SortBy, ClassFilter, NameFilter);

	FJsonDomBuilder::FArray Objects;
	for (const FObjectInstance& Instance : Instances)
	{
		Objects.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Instance.Name)
			.Set(TEXT("class_name"), Instance.ClassName)
			.Set(TEXT("package_path"), Instance.PackagePath)
			.Set(TEXT("system_bytes"), static_cast<int64>(Instance.SystemMemoryBytes))
			.Set(TEXT("video_bytes"), static_cast<int64>(Instance.VideoMemoryBytes)));
	}

	FJsonDomBuilder::FObject Result;
	Result
		.Set(TEXT("returned"), Instances.Num())
		.Set(TEXT("sort_by"), SortBy.IsEmpty() ? TEXT("system_bytes") : SortBy)
		.Set(TEXT("class_filter"), ClassFilter)
		.Set(TEXT("name_filter"), NameFilter)
		.Set(TEXT("objects"), Objects);

	return Result.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceMemoryOverview(const FInsightsTraceSession& Session, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsMemoryModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without memory analysis. Call trace_open again with include_memory=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasMemoryData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no memory data. Recapture with memory tracing enabled (e.g. -trace=memalloc,memtag, or the -trace=memory preset; can be combined with other channels like cpu).")).ToString<TCondensedJsonPrintPolicy>();
	}

	FMemoryOverview Mem = Session.GetMemoryOverview();

	FJsonDomBuilder::FArray RootHeaps;
	for (const FString& Heap : Mem.RootHeaps)
	{
		RootHeaps.Add(Heap);
	}

	FJsonDomBuilder::FArray TagPaths;
	for (const FString& TagPath : Mem.TagPaths)
	{
		TagPaths.Add(TagPath);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("has_memory_data"), Mem.bHasMemoryData)
		.Set(TEXT("alloc_event_count"), static_cast<double>(Mem.AllocEventCount))
		.Set(TEXT("free_event_count"), static_cast<double>(Mem.FreeEventCount))
		.Set(TEXT("peak_total_bytes"), static_cast<double>(Mem.PeakTotalBytes))
		.Set(TEXT("peak_total_bytes_time"), FMath::RoundToDouble(Mem.PeakTotalBytesTime * 100.0) / 100.0)
		.Set(TEXT("peak_live_allocations"), static_cast<double>(Mem.PeakLiveAllocations))
		.Set(TEXT("tag_count"), Mem.TagCount)
		.Set(TEXT("root_heaps"), RootHeaps)
		.Set(TEXT("tag_paths"), TagPaths)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceMemoryTimeline(const FInsightsTraceSession& Session, const FString& MetricArg, int32 MaxSamples, const FString& TagFilter,
	bool bIncludeAllocs, bool bIncludeHeaps, bool bIncludeSwaps, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsMemoryModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without memory analysis. Call trace_open again with include_memory=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasMemoryData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no memory data. Recapture with memory tracing enabled (e.g. -trace=memalloc,memtag, or the -trace=memory preset; can be combined with other channels like cpu).")).ToString<TCondensedJsonPrintPolicy>();
	}

	// Empty defaults to max_total_bytes; an unrecognized non-empty value is an error so
	// typos surface instead of silently returning a different metric labeled as the typo.
	const FString Metric = MetricArg.IsEmpty() ? FString(TEXT("max_total_bytes")) : MetricArg;
	EMemoryTimelineMetric MetricEnum;
	if (Metric == TEXT("max_total_bytes"))
	{
		MetricEnum = EMemoryTimelineMetric::MaxTotalBytes;
	}
	else if (Metric == TEXT("max_live_allocs"))
	{
		MetricEnum = EMemoryTimelineMetric::MaxLiveAllocs;
	}
	else
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"),
			FString::Printf(TEXT("unknown metric '%s'; valid: max_total_bytes, max_live_allocs"), *Metric))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const EMemoryAllocKinds Kinds = MakeAllocKinds(bIncludeAllocs, bIncludeHeaps, bIncludeSwaps);
	if (Kinds == EMemoryAllocKinds::None)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoAllocKindsError).ToString<TCondensedJsonPrintPolicy>();
	}

	TArray<double> Times;
	TArray<double> Values;
	// The provider's precomputed timeline counts regular allocations only; other kinds need the
	// allocation query, which an empty TagFilter runs over every tag.
	if (TagFilter.IsEmpty() && Kinds == EMemoryAllocKinds::Allocs)
	{
		Session.GetMemoryTimeline(MetricEnum, Times, Values);
	}
	else
	{
		FString TagQueryError;
		if (!Session.GetMemoryTimelineForTag(MetricEnum, TagFilter, Kinds, Times, Values, TagQueryError)
			&& !TagQueryError.IsEmpty())
		{
			bOutIsError = true;
			return FJsonDomBuilder::FObject().Set(TEXT("error"), TagQueryError).ToString<TCondensedJsonPrintPolicy>();
		}
	}

	const int32 Total = Times.Num();
	const int32 Target = (MaxSamples > 0) ? MaxSamples : 500;

	TArray<FCounterSample> Samples;
	Samples.Reserve(Total);
	for (int32 i = 0; i < Total; ++i)
	{
		Samples.Add({ Times[i], Values[i] });
	}

	TArray<double> OutTimes;
	TArray<double> OutValues;
	TraceAnalysisCore::LTTBDownsample(Samples, Target, OutTimes, OutValues);

	FJsonDomBuilder::FArray TimesArr;
	FJsonDomBuilder::FArray ValuesArr;
	for (double Time : OutTimes)
	{
		TimesArr.Add(FMath::RoundToDouble(Time * 1000.0) / 1000.0);
	}
	for (double Value : OutValues)
	{
		ValuesArr.Add(Value);
	}

	FJsonDomBuilder::FObject Out;
	Out.Set(TEXT("metric"), Metric);
	// Echoed only when a filter is active; existing consumers depend on the unfiltered key set.
	if (!TagFilter.IsEmpty())
	{
		Out.Set(TEXT("tag_filter"), TagFilter);
	}
	Out.Set(TEXT("total_samples"), Total);
	Out.Set(TEXT("returned_samples"), OutTimes.Num());
	Out.Set(TEXT("times"), TimesArr);
	Out.Set(TEXT("values"), ValuesArr);
	return Out.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceMemoryGrowth(const FInsightsTraceSession& Session,
	const FString& Rule,
	double TimeA, double TimeB, double TimeC, double TimeD,
	const FString& TagFilter,
	bool bIncludeAllocs, bool bIncludeHeaps, bool bIncludeSwaps,
	int32 TopTagsN, int32 TopCallstacksPerTagN, int32 TimeoutMs,
	bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsMemoryModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without memory analysis. Call trace_open again with include_memory=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasMemoryData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no memory data. Recapture with memory tracing enabled (e.g. -trace=memalloc,memtag, or the -trace=memory preset; can be combined with other channels like cpu).")).ToString<TCondensedJsonPrintPolicy>();
	}

	const EMemoryAllocKinds Kinds = MakeAllocKinds(bIncludeAllocs, bIncludeHeaps, bIncludeSwaps);
	if (Kinds == EMemoryAllocKinds::None)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoAllocKindsError).ToString<TCondensedJsonPrintPolicy>();
	}

	FMemoryGrowthResult Growth = Session.RunMemoryGrowthQuery(Rule, TimeA, TimeB, TimeC, TimeD, TagFilter, Kinds, TopTagsN, TopCallstacksPerTagN, TimeoutMs);

	if (!Growth.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Growth.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray WarningsArr;
	for (const FString& Warning : Growth.Warnings)
	{
		WarningsArr.Add(Warning);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("rule"), Growth.Rule)
		.Set(TEXT("time_a"), FMath::RoundToDouble(Growth.TimeA * 1000.0) / 1000.0)
		.Set(TEXT("time_b"), FMath::RoundToDouble(Growth.TimeB * 1000.0) / 1000.0)
		.Set(TEXT("time_c"), FMath::RoundToDouble(Growth.TimeC * 1000.0) / 1000.0)
		.Set(TEXT("time_d"), FMath::RoundToDouble(Growth.TimeD * 1000.0) / 1000.0)
		.Set(TEXT("total_growth_bytes"), static_cast<double>(Growth.TotalGrowthBytes))
		.Set(TEXT("alloc_count_grown"), static_cast<double>(Growth.AllocCountGrown))
		.Set(TEXT("warnings"), WarningsArr)
		.Set(TEXT("tags"), MakeTagGrowthArray(Growth.Tags))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceMemoryByPackage(const FInsightsTraceSession& Session, double Time, const FString& PackageFilter, int32 TopN, int32 TimeoutMs, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsMemoryModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without memory analysis. Call trace_open again with include_memory=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasMemoryData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no memory data. Recapture with memory tracing enabled (e.g. -trace=memalloc,memtag, or the -trace=memory preset; can be combined with other channels like cpu).")).ToString<TCondensedJsonPrintPolicy>();
	}

	const FPackageMemoryResult Result = Session.RunPackageMemoryQuery(Time, PackageFilter, TopN, TimeoutMs);

	if (!Result.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Result.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray PackagesArr;
	for (const FPackageMemory& Package : Result.Packages)
	{
		PackagesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("package"), Package.Package)
			.Set(TEXT("bytes"), static_cast<double>(Package.Bytes))
			.Set(TEXT("alloc_count"), static_cast<double>(Package.AllocCount)));
	}

	FJsonDomBuilder::FArray WarningsArr;
	for (const FString& Warning : Result.Warnings)
	{
		WarningsArr.Add(Warning);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("time"), FMath::RoundToDouble(Result.TimeA * 1000.0) / 1000.0)
		.Set(TEXT("package_filter"), Result.PackageFilter)
		.Set(TEXT("total_bytes"), static_cast<double>(Result.TotalBytes))
		.Set(TEXT("total_mb"), FMath::RoundToDouble(static_cast<double>(Result.TotalBytes) / 1048576.0 * 1000.0) / 1000.0)
		.Set(TEXT("match_alloc_count"), static_cast<double>(Result.MatchAllocCount))
		.Set(TEXT("package_count"), static_cast<double>(Result.Packages.Num()))
		.Set(TEXT("warnings"), WarningsArr)
		.Set(TEXT("packages"), PackagesArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceMemoryByPackageSeries(const FInsightsTraceSession& Session, const FPackageSeriesRequest& Request, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsMemoryModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without memory analysis. Call trace_open again with include_memory=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasMemoryData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("This trace contains no memory data. Recapture with memory tracing enabled (e.g. -trace=memalloc,memtag, or the -trace=memory preset; can be combined with other channels like cpu).")).ToString<TCondensedJsonPrintPolicy>();
	}

	auto Fail = [&bOutIsError](const FString& Message)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Message).ToString<TCondensedJsonPrintPolicy>();
	};

	FPackageMemorySeriesParams Params;
	Params.PackageFilter = Request.PackageFilter;
	Params.TopN = Request.TopN;
	Params.SeriesTopN = Request.SeriesTopN;
	Params.TimeoutMs = Request.TimeoutMs;

	if (Request.GroupBy.Equals(TEXT("mount"), ESearchCase::IgnoreCase))
	{
		Params.Grouping = EPackageGrouping::Mount;
	}
	else if (!Request.GroupBy.IsEmpty() && !Request.GroupBy.Equals(TEXT("package"), ESearchCase::IgnoreCase))
	{
		return Fail(FString::Printf(TEXT("unknown group_by '%s'; expected 'package' or 'mount'"), *Request.GroupBy));
	}

	if (Request.Mode.Equals(TEXT("sampled"), ESearchCase::IgnoreCase))
	{
		Params.Mode = EPackageSeriesMode::Sampled;
	}
	else if (Request.Mode.Equals(TEXT("lifetime"), ESearchCase::IgnoreCase))
	{
		Params.Mode = EPackageSeriesMode::Lifetime;
	}
	else if (!Request.Mode.IsEmpty() && !Request.Mode.Equals(TEXT("auto"), ESearchCase::IgnoreCase))
	{
		return Fail(FString::Printf(TEXT("unknown mode '%s'; expected 'auto', 'lifetime' or 'sampled'"), *Request.Mode));
	}

	if (Request.ExplicitTimes.Num() > 0)
	{
		// RunPackageMemorySeriesQuery's interval mapping needs strictly ascending times.
		Params.Times = Request.ExplicitTimes;
		Params.Times.Sort();
		for (int32 Index = Params.Times.Num() - 1; Index > 0; --Index)
		{
			if (Params.Times[Index] == Params.Times[Index - 1])
			{
				Params.Times.RemoveAt(Index, EAllowShrinking::No);
			}
		}

		// The same ceiling the grid path enforces below. Explicit times skip the grid
		// arithmetic but size the output identically -- Times, TotalBytes, TotalAllocCounts
		// and every emitted curve are all per-sample -- so the bound has to apply here too.
		// Counted after the dedup, since duplicates cost the caller nothing.
		if (Params.Times.Num() > UE::InsightsMCP::MemoryDefaults::MaxSeriesSampleCount)
		{
			return Fail(FString::Printf(
				TEXT("%d sample times exceeds the %d-sample ceiling; pass fewer times"),
				Params.Times.Num(), UE::InsightsMCP::MemoryDefaults::MaxSeriesSampleCount));
		}
	}
	else
	{
		double TraceStart = 0.0;
		double TraceEnd = 0.0;
		if (!Session.GetMemoryTimeRange(TraceStart, TraceEnd))
		{
			return Fail(TEXT("could not determine the trace's memory time range"));
		}

		const double RangeStart = Request.TimeStart >= 0.0 ? Request.TimeStart : TraceStart;
		const double RangeEnd = Request.TimeEnd >= 0.0 ? Request.TimeEnd : TraceEnd;
		if (RangeEnd < RangeStart)
		{
			return Fail(FString::Printf(TEXT("time_end (%.3f) is before time_start (%.3f)"), RangeEnd, RangeStart));
		}

		const double GridStep = (Request.SampleStep <= 0.0 && Request.SampleCount <= 0)
			? UE::InsightsMCP::MemoryDefaults::SeriesSampleStep
			: Request.SampleStep;

		// Counted in double and bounds-checked before narrowing. FMath::FloorToInt32 is a raw
		// (int32) cast, so a fine enough sample_step over a long range (1e-6 over an hour is
		// already 3.6e9) would wrap to INT_MIN, and the FMath::Max(1, ...) below would turn
		// the ceiling error into a silent single sample at RangeStart. An infinite quotient
		// from a denormal step fails the same check.
		const double RequestedCount = GridStep > 0.0
			? FMath::FloorToDouble((RangeEnd - RangeStart) / GridStep) + 1.0
			: static_cast<double>(Request.SampleCount);

		if (RequestedCount > static_cast<double>(UE::InsightsMCP::MemoryDefaults::MaxSeriesSampleCount))
		{
			return Fail(FString::Printf(
				TEXT("%.0f samples exceeds the %d-sample ceiling; use a coarser sample_step, a smaller range, or an explicit times list within that ceiling"),
				RequestedCount, UE::InsightsMCP::MemoryDefaults::MaxSeriesSampleCount));
		}

		const int32 Count = FMath::Max(1, static_cast<int32>(RequestedCount));

		Params.Times.Reserve(Count);
		if (Count == 1)
		{
			Params.Times.Add(RangeStart);
		}
		else
		{
			const double Step = GridStep > 0.0 ? GridStep : (RangeEnd - RangeStart) / (Count - 1);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Params.Times.Add(RangeStart + Step * Index);
			}
		}
	}

	const FPackageMemorySeriesResult Result = Session.RunPackageMemorySeriesQuery(Params);
	if (!Result.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Result.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	auto RoundMs = [](double Seconds) { return FMath::RoundToDouble(Seconds * 1000.0) / 1000.0; };
	auto ToMb = [](uint64 Bytes) { return FMath::RoundToDouble(static_cast<double>(Bytes) / 1048576.0 * 1000.0) / 1000.0; };

	FJsonDomBuilder::FArray TimesArr;
	for (double Time : Result.Times)
	{
		TimesArr.Add(RoundMs(Time));
	}

	FJsonDomBuilder::FArray TotalBytesArr;
	for (uint64 Bytes : Result.TotalBytes)
	{
		TotalBytesArr.Add(static_cast<double>(Bytes));
	}

	FJsonDomBuilder::FArray TotalAllocCountsArr;
	for (uint64 Count : Result.TotalAllocCounts)
	{
		TotalAllocCountsArr.Add(static_cast<double>(Count));
	}

	FJsonDomBuilder::FArray GroupsArr;
	for (const FPackageMemoryGroupSeries& Group : Result.Groups)
	{
		FJsonDomBuilder::FObject GroupObj = FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Group.Name)
			.Set(TEXT("peak_bytes"), static_cast<double>(Group.PeakBytes))
			.Set(TEXT("peak_mb"), ToMb(Group.PeakBytes))
			.Set(TEXT("peak_time"), RoundMs(Group.PeakTime))
			.Set(TEXT("peak_alloc_count"), static_cast<double>(Group.PeakAllocCount))
			.Set(TEXT("has_series"), Group.bHasSeries);

		if (Group.bHasSeries)
		{
			FJsonDomBuilder::FArray BytesArr;
			for (uint64 Bytes : Group.Bytes)
			{
				BytesArr.Add(static_cast<double>(Bytes));
			}
			GroupObj.Set(TEXT("bytes"), BytesArr);
		}
		GroupsArr.Add(GroupObj);
	}

	FJsonDomBuilder::FArray WarningsArr;
	for (const FString& Warning : Result.Warnings)
	{
		WarningsArr.Add(Warning);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("package_filter"), Result.PackageFilter)
		.Set(TEXT("group_by"), Result.Grouping == EPackageGrouping::Mount ? TEXT("mount") : TEXT("package"))
		.Set(TEXT("mode"), Result.Mode == EPackageSeriesMode::Sampled ? TEXT("sampled") : TEXT("lifetime"))
		.Set(TEXT("sample_count"), static_cast<double>(Result.Times.Num()))
		.Set(TEXT("time_start"), RoundMs(Result.Times.Num() > 0 ? Result.Times[0] : 0.0))
		.Set(TEXT("time_end"), RoundMs(Result.Times.Num() > 0 ? Result.Times.Last() : 0.0))
		.Set(TEXT("peak_time"), RoundMs(Result.PeakTotalTime))
		.Set(TEXT("peak_bytes"), static_cast<double>(Result.PeakTotalBytes))
		.Set(TEXT("peak_mb"), ToMb(Result.PeakTotalBytes))
		.Set(TEXT("group_count"), static_cast<double>(Result.GroupCount))
		.Set(TEXT("scanned_alloc_count"), static_cast<double>(Result.ScannedAllocCount))
		.Set(TEXT("matched_alloc_count"), static_cast<double>(Result.MatchedAllocCount))
		.Set(TEXT("elapsed_ms"), FMath::RoundToDouble(Result.ElapsedSeconds * 1000.0))
		.Set(TEXT("times"), TimesArr)
		.Set(TEXT("total_bytes"), TotalBytesArr)
		.Set(TEXT("total_alloc_counts"), TotalAllocCountsArr)
		.Set(TEXT("warnings"), WarningsArr)
		.Set(TEXT("groups"), GroupsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceAssetLoadRequests(const FInsightsTraceSession& Session,
	double StartTime, double EndTime, int32 TopN, const FString& SortBy,
	const FString& PackageNameFilter, int32 MaxPackagesPerRequest,
	bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	if (!Session.IsAssetLoadingModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"),
			TEXT("Asset-loading data not enabled. Reopen with trace_open include_asset_loading=true."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	// Mode was requested, but the trace itself carried no asset-load events (e.g. captured
	// without the loadtime channel). Return a distinct error rather than an empty result so
	// the caller can tell "no data in this window" apart from "channel never captured".
	if (!Session.HasAssetLoadingData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"),
			TEXT("This trace contains no asset-loading data (the loadtime channel was not captured). Re-record the trace with -trace=...,loadtime to capture asset-load requests."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	const FAssetLoadRequestResult Result = Session.GetAssetLoadRequests(
		StartTime, EndTime, TopN, SortBy, PackageNameFilter, MaxPackagesPerRequest);

	FJsonDomBuilder::FArray RequestsArr;
	for (const FAssetLoadRequest& Req : Result.Requests)
	{
		// A request that never finished has no duration: -1 and unterminated true, as trace_regions reports an open
		// region (inf is not JSON).
		FJsonDomBuilder::FObject RequestJson;
		RequestJson
			.Set(TEXT("id"), static_cast<double>(Req.Id))
			.Set(TEXT("name"), Req.Name)
			.Set(TEXT("start_time"), FMath::RoundToDouble(Req.StartTime * 1000.0) / 1000.0)
			.Set(TEXT("duration_ms"), Req.bUnterminated ? -1.0 : FMath::RoundToDouble(Req.Duration * 1000.0 * 1000.0) / 1000.0)
			.Set(TEXT("unterminated"), Req.bUnterminated)
			.Set(TEXT("package_count"), static_cast<double>(Req.PackageCount))
			.Set(TEXT("serialized_size"), static_cast<double>(Req.SerializedSize))
			.Set(TEXT("first_package"), Req.FirstPackage);

		// Per-package detail only when asked for: an empty packages array would say nothing.
		if (MaxPackagesPerRequest > 0)
		{
			FJsonDomBuilder::FArray PackagesArr;
			for (const FAssetLoadPackage& Pkg : Req.Packages)
			{
				PackagesArr.Add(FJsonDomBuilder::FObject()
					.Set(TEXT("name"), Pkg.Name)
					.Set(TEXT("serialized_size"), static_cast<double>(Pkg.SerializedSize)));
			}
			RequestJson.Set(TEXT("packages"), PackagesArr);
		}
		RequestsArr.Add(RequestJson);
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("start_time"), FMath::RoundToDouble(StartTime * 1000.0) / 1000.0)
		.Set(TEXT("end_time"), FMath::RoundToDouble(EndTime * 1000.0) / 1000.0)
		.Set(TEXT("sort_by"), SortBy)
		.Set(TEXT("package_name_filter"), PackageNameFilter)
		.Set(TEXT("total_matched"), Result.TotalMatched)
		.Set(TEXT("returned"), Result.Requests.Num())
		.Set(TEXT("requests"), RequestsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetStats(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetStatsResult Stats = Session.GetNetStats(ConnectionIndex, Mode, TopN);
	if (!Stats.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Stats.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray GameInstancesArr;
	for (const FNetGameInstanceInfo& GameInstance : Stats.GameInstances)
	{
		GameInstancesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("index"), static_cast<double>(GameInstance.Index))
			.Set(TEXT("name"), GameInstance.Name)
			.Set(TEXT("is_server"), GameInstance.bIsServer)
			.Set(TEXT("is_iris"), GameInstance.bIsIrisReplication));
	}

	FJsonDomBuilder::FArray ConnectionsArr;
	for (const FNetConnectionInfo& Connection : Stats.Connections)
	{
		ConnectionsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("index"), static_cast<double>(Connection.Index))
			.Set(TEXT("game_instance_index"), static_cast<double>(Connection.GameInstanceIndex))
			.Set(TEXT("name"), Connection.Name)
			.Set(TEXT("address"), Connection.Address)
			.Set(TEXT("has_incoming"), Connection.bHasIncoming)
			.Set(TEXT("has_outgoing"), Connection.bHasOutgoing)
			.Set(TEXT("incoming_packets"), static_cast<double>(Connection.IncomingPacketCount))
			.Set(TEXT("outgoing_packets"), static_cast<double>(Connection.OutgoingPacketCount)));
	}

	FJsonDomBuilder::FArray EventsArr;
	for (const FNetEventTypeStat& EventType : Stats.TopEventTypes)
	{
		EventsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), EventType.Name)
			.Set(TEXT("instance_count"), static_cast<double>(EventType.InstanceCount))
			.Set(TEXT("total_bits"), static_cast<double>(EventType.TotalBits))
			.Set(TEXT("total_bytes"), static_cast<double>(EventType.TotalBits) / 8.0)
			.Set(TEXT("max_bits"), static_cast<double>(EventType.MaxBits)));
	}

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("net_trace_version"), static_cast<double>(Stats.NetTraceVersion))
		.Set(TEXT("game_instances"), GameInstancesArr)
		.Set(TEXT("connections"), ConnectionsArr);

	if (Stats.bHasSelection)
	{
		Json.Set(TEXT("selection"), FJsonDomBuilder::FObject()
			.Set(TEXT("connection_index"), static_cast<double>(Stats.SelectedConnectionIndex))
			.Set(TEXT("mode"), Stats.SelectedMode)
			.Set(TEXT("packet_count"), static_cast<double>(Stats.SelectedPacketCount))
			.Set(TEXT("wire_bytes"), static_cast<double>(Stats.SelectedWireBytes))
			.Set(TEXT("content_bits"), static_cast<double>(Stats.SelectedContentBits))
			.Set(TEXT("content_bytes"), static_cast<double>(Stats.SelectedContentBits) / 8.0));
	}
	else
	{
		Json.Set(TEXT("selection"), nullptr);
	}

	return Json
		.Set(TEXT("top_events"), EventsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetHitches(const FInsightsTraceSession& Session, const FString& Mode, double BinMs, int32 TopPacketsN, int32 TopWriteEventsN, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetHitchesResult Hitches = Session.GetNetHitches(Mode, BinMs, TopPacketsN, TopWriteEventsN);
	if (!Hitches.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Hitches.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray ConnectionsArr;
	for (const FNetConnectionHitches& ConnectionHitches : Hitches.Connections)
	{
		FJsonDomBuilder::FArray SpikesArr;
		for (const FNetPacketSpike& Spike : ConnectionHitches.TopPackets)
		{
			SpikesArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("time"), FMath::RoundToDouble(Spike.Time * 1000.0) / 1000.0)
				.Set(TEXT("sequence"), static_cast<double>(Spike.Sequence))
				.Set(TEXT("wire_bytes"), static_cast<double>(Spike.WireBytes))
				.Set(TEXT("content_bits"), static_cast<double>(Spike.ContentBits))
				.Set(TEXT("delivery"), Spike.Delivery));
		}

		FJsonDomBuilder::FArray WindowsArr;
		for (const FNetBandwidthWindow& PeakWindow : ConnectionHitches.PeakWindows)
		{
			WindowsArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("start"), FMath::RoundToDouble(PeakWindow.StartTime * 1000.0) / 1000.0)
				.Set(TEXT("end"), FMath::RoundToDouble(PeakWindow.EndTime * 1000.0) / 1000.0)
				.Set(TEXT("bytes"), static_cast<double>(PeakWindow.Bytes))
				.Set(TEXT("bytes_per_sec"), FMath::RoundToDouble(PeakWindow.BytesPerSec))
				.Set(TEXT("packets"), static_cast<double>(PeakWindow.PacketCount)));
		}

		FJsonDomBuilder::FArray WriteEventsArr;
		for (const FNetEventTypeStat& WriteEvent : ConnectionHitches.TopWriteEvents)
		{
			WriteEventsArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), WriteEvent.Name)
				.Set(TEXT("instance_count"), static_cast<double>(WriteEvent.InstanceCount))
				.Set(TEXT("max_bits"), static_cast<double>(WriteEvent.MaxBits))
				.Set(TEXT("total_bytes"), static_cast<double>(WriteEvent.TotalBits) / 8.0));
		}

		ConnectionsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("index"), static_cast<double>(ConnectionHitches.ConnectionIndex))
			.Set(TEXT("game_instance_index"), static_cast<double>(ConnectionHitches.GameInstanceIndex))
			.Set(TEXT("name"), ConnectionHitches.Name)
			.Set(TEXT("address"), ConnectionHitches.Address)
			.Set(TEXT("packet_count"), static_cast<double>(ConnectionHitches.PacketCount))
			.Set(TEXT("wire_bytes"), static_cast<double>(ConnectionHitches.WireBytes))
			.Set(TEXT("size_bytes"), FJsonDomBuilder::FObject()
				.Set(TEXT("p50"), static_cast<double>(ConnectionHitches.P50Bytes))
				.Set(TEXT("p95"), static_cast<double>(ConnectionHitches.P95Bytes))
				.Set(TEXT("p99"), static_cast<double>(ConnectionHitches.P99Bytes))
				.Set(TEXT("max"), static_cast<double>(ConnectionHitches.MaxBytes))
				.Set(TEXT("avg"), FMath::RoundToDouble(ConnectionHitches.AvgBytes * 100.0) / 100.0))
			.Set(TEXT("dropped"), static_cast<double>(ConnectionHitches.DroppedCount))
			.Set(TEXT("unknown_delivery"), static_cast<double>(ConnectionHitches.UnknownCount))
			.Set(TEXT("top_packets"), SpikesArr)
			.Set(TEXT("peak_windows"), WindowsArr)
			.Set(TEXT("top_write_events"), WriteEventsArr));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("net_trace_version"), static_cast<double>(Hitches.NetTraceVersion))
		.Set(TEXT("mode"), Hitches.Mode)
		.Set(TEXT("bin_ms"), Hitches.BinMs)
		.Set(TEXT("connections"), ConnectionsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetObjectCosts(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetObjectCostsResult Costs = Session.GetNetObjectCosts(ConnectionIndex, Mode, TopN);
	if (!Costs.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Costs.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray ClassesArr;
	for (const FNetTypeStat& TypeStat : Costs.Types)
	{
		const double AvgWriteBytes = (TypeStat.WriteCount > 0) ? (static_cast<double>(TypeStat.WriteBits) / 8.0 / TypeStat.WriteCount) : 0.0;
		ClassesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), TypeStat.Name)
			.Set(TEXT("write_count"), static_cast<double>(TypeStat.WriteCount))
			.Set(TEXT("write_bytes"), static_cast<double>(TypeStat.WriteBits) / 8.0)
			.Set(TEXT("write_bits"), static_cast<double>(TypeStat.WriteBits))
			.Set(TEXT("waste_bytes"), static_cast<double>(TypeStat.WriteWasteBits) / 8.0)
			.Set(TEXT("poll_count"), static_cast<double>(TypeStat.PollCount))
			.Set(TEXT("avg_write_bytes"), FMath::RoundToDouble(AvgWriteBytes * 100.0) / 100.0));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("net_trace_version"), static_cast<double>(Costs.NetTraceVersion))
		.Set(TEXT("mode"), Costs.Mode)
		.Set(TEXT("connection_index"), static_cast<double>(Costs.ConnectionIndex))
		.Set(TEXT("packet_count"), static_cast<double>(Costs.PacketCount))
		.Set(TEXT("classes"), ClassesArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetHugeObjects(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetHugeObjectsResult HugeObjects = Session.GetNetHugeObjects(ConnectionIndex, Mode, TopN);
	if (!HugeObjects.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), HugeObjects.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray ObjectsArr;
	for (const FNetHugeObjectStat& HugeObject : HugeObjects.Objects)
	{
		FJsonDomBuilder::FArray NetIdsArr;
		for (uint64 NetId : HugeObject.SampleNetIds)
		{
			NetIdsArr.Add(static_cast<double>(NetId));
		}
		ObjectsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), HugeObject.Name)
			.Set(TEXT("huge_event_count"), static_cast<double>(HugeObject.HugeEventCount))
			.Set(TEXT("huge_bytes"), static_cast<double>(HugeObject.HugeBits) / 8.0)
			.Set(TEXT("max_bytes"), static_cast<double>(HugeObject.MaxBits) / 8.0)
			.Set(TEXT("distinct_net_ids"), HugeObject.DistinctNetIds)
			.Set(TEXT("sample_net_ids"), NetIdsArr));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("net_trace_version"), static_cast<double>(HugeObjects.NetTraceVersion))
		.Set(TEXT("mode"), HugeObjects.Mode)
		.Set(TEXT("connection_index"), static_cast<double>(HugeObjects.ConnectionIndex))
		.Set(TEXT("packet_count"), static_cast<double>(HugeObjects.PacketCount))
		.Set(TEXT("total_huge_events"), static_cast<double>(HugeObjects.TotalHugeEvents))
		.Set(TEXT("total_huge_bytes"), static_cast<double>(HugeObjects.TotalHugeBits) / 8.0)
		.Set(TEXT("unattributed_huge_events"), static_cast<double>(HugeObjects.UnattributedHugeEvents))
		.Set(TEXT("objects"), ObjectsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetHugeObjectBreakdown(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopTypesN, int32 TopComponentsN, int32 Depth, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetHugeBreakdownResult Breakdown = Session.GetNetHugeObjectBreakdown(ConnectionIndex, Mode, TopTypesN, TopComponentsN, Depth);
	if (!Breakdown.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Breakdown.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray TypesArr;
	for (const FNetHugeTypeBreakdown& TypeBreakdown : Breakdown.Types)
	{
		const double TypeBytes = static_cast<double>(TypeBreakdown.TotalBits) / 8.0;
		FJsonDomBuilder::FArray CompArr;
		for (const FNetHugeComponentStat& ComponentStat : TypeBreakdown.Components)
		{
			const double CompBytes = static_cast<double>(ComponentStat.Bits) / 8.0;
			const double Pct = (TypeBreakdown.TotalBits > 0) ? (100.0 * ComponentStat.Bits / TypeBreakdown.TotalBits) : 0.0;
			CompArr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), ComponentStat.Name)
				.Set(TEXT("bytes"), CompBytes)
				.Set(TEXT("count"), static_cast<double>(ComponentStat.Count))
				.Set(TEXT("pct"), FMath::RoundToDouble(Pct * 10.0) / 10.0));
		}
		TypesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), TypeBreakdown.ObjectName)
			.Set(TEXT("huge_instance_count"), static_cast<double>(TypeBreakdown.HugeInstanceCount))
			.Set(TEXT("total_bytes"), TypeBytes)
			.Set(TEXT("components"), CompArr));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("net_trace_version"), static_cast<double>(Breakdown.NetTraceVersion))
		.Set(TEXT("mode"), Breakdown.Mode)
		.Set(TEXT("connection_index"), static_cast<double>(Breakdown.ConnectionIndex))
		.Set(TEXT("packet_count"), static_cast<double>(Breakdown.PacketCount))
		.Set(TEXT("depth"), Depth)
		.Set(TEXT("logical_huge_objects"), static_cast<double>(Breakdown.LogicalHugeObjects))
		.Set(TEXT("types"), TypesArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceNetEventTimeline(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, const FString& Filter, double BinSeconds, int32 TopTypesN, bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.IsNetModeEnabled())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("Trace was opened without net analysis. Call trace_open again with include_net=true.")).ToString<TCondensedJsonPrintPolicy>();
	}
	if (!Session.HasNetData())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), NoNetDataError).ToString<TCondensedJsonPrintPolicy>();
	}

	FNetEventTimelineResult Timeline = Session.GetNetEventTimeline(ConnectionIndex, Mode, Filter, BinSeconds, TopTypesN);
	if (!Timeline.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Timeline.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray TypesArr;
	for (const FNetEventTypeStat& TypeStat : Timeline.Types)
	{
		TypesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), TypeStat.Name)
			.Set(TEXT("instance_count"), static_cast<double>(TypeStat.InstanceCount))
			.Set(TEXT("total_bytes"), static_cast<double>(TypeStat.TotalBits) / 8.0)
			.Set(TEXT("max_bytes"), static_cast<double>(TypeStat.MaxBits) / 8.0));
	}

	FJsonDomBuilder::FArray BinsArr;
	const double BinSecondsUsed = (Timeline.BinSeconds > 0.0) ? Timeline.BinSeconds : 1.0;
	for (const FNetEventTimelineBin& B : Timeline.Bins)
	{
		const double Bytes = static_cast<double>(B.Bits) / 8.0;
		BinsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("start"), FMath::RoundToDouble(B.StartTime * 1000.0) / 1000.0)
			.Set(TEXT("count"), static_cast<double>(B.Count))
			.Set(TEXT("bytes"), Bytes)
			.Set(TEXT("bytes_per_sec"), FMath::RoundToDouble(Bytes / BinSecondsUsed)));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("net_trace_version"), static_cast<double>(Timeline.NetTraceVersion))
		.Set(TEXT("mode"), Timeline.Mode)
		.Set(TEXT("connection_index"), static_cast<double>(Timeline.ConnectionIndex))
		.Set(TEXT("packet_count"), static_cast<double>(Timeline.PacketCount))
		.Set(TEXT("filter"), Timeline.Filter)
		.Set(TEXT("bin_seconds"), Timeline.BinSeconds)
		.Set(TEXT("start_time"), FMath::RoundToDouble(Timeline.StartTime * 1000.0) / 1000.0)
		.Set(TEXT("end_time"), FMath::RoundToDouble(Timeline.EndTime * 1000.0) / 1000.0)
		.Set(TEXT("total_count"), static_cast<double>(Timeline.TotalCount))
		.Set(TEXT("total_bytes"), static_cast<double>(Timeline.TotalBits) / 8.0)
		.Set(TEXT("types"), TypesArr)
		.Set(TEXT("bins"), BinsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

namespace
{
	double RoundVerseValue(double Ms)
	{
		return FMath::RoundToDouble(Ms * 1000.0) / 1000.0;
	}

	// The not-loaded / not-enabled / no-data preconditions shared by the Verse tools.
	bool CheckVerseSession(const FInsightsTraceSession& Session, FString& OutErrorJson)
	{
		const TCHAR* Error = nullptr;
		if (!Session.IsLoaded())
		{
			Error = TEXT("No trace loaded. Use trace_open first.");
		}
		else if (!Session.IsVerseModeEnabled())
		{
			Error = UE::InsightsMCP::VerseErrors::NotEnabled;
		}
		else if (!Session.HasVerseData())
		{
			Error = UE::InsightsMCP::VerseErrors::NoSamples;
		}
		if (Error != nullptr)
		{
			OutErrorJson = FJsonDomBuilder::FObject().Set(TEXT("error"), Error).ToString<TCondensedJsonPrintPolicy>();
			return false;
		}
		return true;
	}

	FJsonDomBuilder::FArray VerseCallTreeArray(const TArray<FVerseCallTreeEntry>& Entries)
	{
		FJsonDomBuilder::FArray Arr;
		for (const FVerseCallTreeEntry& Entry : Entries)
		{
			Arr.Add(FJsonDomBuilder::FObject()
				.Set(TEXT("name"), Entry.Name)
				.Set(TEXT("count"), static_cast<double>(Entry.Count))
				.Set(TEXT("inclusive_ms"), RoundVerseValue(Entry.InclusiveMs)));
		}
		return Arr;
	}
}

FString TraceVerseSummary(const FInsightsTraceSession& Session, double StartTime, double EndTime, int32 TopN, const FString& SortBy, const FString& Filter, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckVerseSession(Session, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FVerseSummaryResult Summary = Session.GetVerseSummary(StartTime, EndTime, TopN, SortBy, Filter);
	if (!Summary.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Summary.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray FunctionsArr;
	for (const FVerseFunctionStat& Stat : Summary.Functions)
	{
		FunctionsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("name"), Stat.Name)
			.Set(TEXT("count"), static_cast<double>(Stat.InstanceCount))
			.Set(TEXT("total_inclusive_ms"), RoundVerseValue(Stat.TotalInclusiveMs))
			.Set(TEXT("total_exclusive_ms"), RoundVerseValue(Stat.TotalExclusiveMs))
			.Set(TEXT("max_inclusive_ms"), RoundVerseValue(Stat.MaxInclusiveMs))
			.Set(TEXT("avg_inclusive_ms"), RoundVerseValue(Stat.AvgInclusiveMs))
			.Set(TEXT("bytecode_samples"), static_cast<double>(Stat.BytecodeSampleCount))
			.Set(TEXT("native_samples"), static_cast<double>(Stat.NativeSampleCount)));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("start_time"), RoundVerseValue(Summary.StartTime))
		.Set(TEXT("end_time"), RoundVerseValue(Summary.EndTime))
		.Set(TEXT("sample_count"), static_cast<double>(Summary.SampleCount))
		.Set(TEXT("bytecode_samples"), static_cast<double>(Summary.BytecodeSampleCount))
		.Set(TEXT("native_samples"), static_cast<double>(Summary.NativeSampleCount))
		.Set(TEXT("function_count"), Summary.FunctionCount)
		.Set(TEXT("returned"), Summary.Functions.Num())
		.Set(TEXT("note"), TEXT("Times are sampling estimates. A sample ends at its own time and reaches back to the previous sample while its context keeps running Verse, so a sample taken when a long native call returns covers the call. After the context re-enters Verse, its first sample reaches back to that entry or one sampler sleep (about a millisecond), whichever is earlier, but not past the previous sample; time outside Verse stays empty. In older traces (no RunningSince field), a sample spans 1 ms either side, split at the midpoint with a closer neighbour. exclusive_ms is the time in a function's own bytecode and native samples."))
		.Set(TEXT("functions"), FunctionsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceVerseCallTree(const FInsightsTraceSession& Session, const FString& FunctionName, double StartTime, double EndTime, int32 TopN, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckVerseSession(Session, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FVerseCallTreeResult Tree = Session.GetVerseCallTree(FunctionName, StartTime, EndTime, TopN);
	if (!Tree.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Tree.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("function"), Tree.Function)
		.Set(TEXT("start_time"), RoundVerseValue(Tree.StartTime))
		.Set(TEXT("end_time"), RoundVerseValue(Tree.EndTime))
		.Set(TEXT("count"), static_cast<double>(Tree.Count))
		.Set(TEXT("inclusive_ms"), RoundVerseValue(Tree.InclusiveMs))
		.Set(TEXT("exclusive_ms"), RoundVerseValue(Tree.ExclusiveMs))
		.Set(TEXT("bytecode_samples"), static_cast<double>(Tree.BytecodeSampleCount))
		.Set(TEXT("native_samples"), static_cast<double>(Tree.NativeSampleCount))
		.Set(TEXT("callers"), VerseCallTreeArray(Tree.Callers))
		.Set(TEXT("callees"), VerseCallTreeArray(Tree.Callees))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceVerseTimeline(const FInsightsTraceSession& Session, double StartTime, double EndTime, double BinSeconds, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckVerseSession(Session, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FVerseTimelineResult Timeline = Session.GetVerseTimeline(StartTime, EndTime, BinSeconds);
	if (!Timeline.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Timeline.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray BinsArr;
	for (const FVerseTimelineBin& Bin : Timeline.Bins)
	{
		BinsArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("start"), RoundVerseValue(Bin.StartTime))
			.Set(TEXT("samples"), static_cast<double>(Bin.SampleCount))
			.Set(TEXT("bytecode"), static_cast<double>(Bin.BytecodeSampleCount))
			.Set(TEXT("native"), static_cast<double>(Bin.NativeSampleCount)));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("bin_seconds"), Timeline.BinSeconds)
		.Set(TEXT("start_time"), RoundVerseValue(Timeline.StartTime))
		.Set(TEXT("end_time"), RoundVerseValue(Timeline.EndTime))
		.Set(TEXT("sample_count"), static_cast<double>(Timeline.SampleCount))
		.Set(TEXT("bins"), BinsArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceVerseLines(const FInsightsTraceSession& Session, double StartTime, double EndTime, int32 TopN, const FString& FunctionName, bool& bOutIsError)
{
	bOutIsError = false;
	FString ErrorJson;
	if (!CheckVerseSession(Session, ErrorJson))
	{
		bOutIsError = true;
		return ErrorJson;
	}

	const FVerseLinesResult Lines = Session.GetVerseLines(StartTime, EndTime, TopN, FunctionName);
	if (!Lines.bSuccess)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), Lines.ErrorMessage).ToString<TCondensedJsonPrintPolicy>();
	}

	FJsonDomBuilder::FArray LinesArr;
	for (const FVerseLineStat& Stat : Lines.Lines)
	{
		LinesArr.Add(FJsonDomBuilder::FObject()
			.Set(TEXT("function"), Stat.Function)
			.Set(TEXT("line"), Stat.Line)
			.Set(TEXT("samples"), static_cast<double>(Stat.SampleCount))
			.Set(TEXT("time_ms"), RoundVerseValue(Stat.TimeMs)));
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("start_time"), RoundVerseValue(Lines.StartTime))
		.Set(TEXT("end_time"), RoundVerseValue(Lines.EndTime))
		.Set(TEXT("bytecode_samples"), static_cast<double>(Lines.BytecodeSampleCount))
		.Set(TEXT("native_samples"), static_cast<double>(Lines.NativeSampleCount))
		.Set(TEXT("line_count"), Lines.LineCount)
		.Set(TEXT("returned"), Lines.Lines.Num())
		.Set(TEXT("note"), TEXT("Bytecode samples, plus native samples carrying the line of the Verse call into the native function; each line is attributed to the Verse function executing it (for a native call, the function making the call). native_samples counts only the native samples with a line. A native call's time counts on the calling line here, but as the native function's total_exclusive_ms in trace_verse_summary (exclusive_ms in trace_verse_calltree), so a function's lines can add up to more than its exclusive time."))
		.Set(TEXT("lines"), LinesArr)
		.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceExportStream(const FInsightsTraceSession& Session,
	const TArray<FString>& CliFlags,
	const FString& OutputPath,
	TUniquePtr<IFileHandle> OutputFile,
	bool& bOutIsError)
{
	bOutIsError = false;

	if (!Session.IsLoaded())
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject().Set(TEXT("error"), TEXT("No trace loaded. Use trace_open first.")).ToString<TCondensedJsonPrintPolicy>();
	}

	// Child command line: positional trace path first, then the pre-validated flag tokens.
	// argv presence selects one-shot CLI mode in the child, so it pays no MCP/server init.
	FString Parms = FString::Printf(TEXT("\"%s\""), *Session.GetLoadedFilePath());
	for (const FString& Flag : CliFlags)
	{
		Parms += TEXT(" ");
		if (Flag.Contains(TEXT(" ")))
		{
			Parms += FString::Printf(TEXT("\"%s\""), *Flag);
		}
		else
		{
			Parms += Flag;
		}
	}

	void* StdOutRead = nullptr;
	void* StdOutWrite = nullptr;
	void* StdErrRead = nullptr;
	void* StdErrWrite = nullptr;
	if (!FPlatformProcess::CreatePipe(StdOutRead, StdOutWrite) ||
		!FPlatformProcess::CreatePipe(StdErrRead, StdErrWrite))
	{
		if (StdOutRead != nullptr || StdOutWrite != nullptr)
		{
			FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
		}
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Failed to create stdio pipes for the export child process."))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	FProcHandle Child = FPlatformProcess::CreateProc(
		FPlatformProcess::ExecutablePath(), *Parms,
		/*bLaunchDetached*/ false, /*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true,
		/*OutProcessID*/ nullptr, /*PriorityModifier*/ 0, /*OptionalWorkingDirectory*/ nullptr,
		/*PipeWriteChild (child stdout)*/ StdOutWrite, /*PipeReadChild (child stdin)*/ nullptr,
		/*PipeStdErrChild*/ StdErrWrite);

	if (!Child.IsValid())
	{
		FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
		FPlatformProcess::ClosePipe(StdErrRead, StdErrWrite);
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Failed to spawn the export child process."))
			.Set(TEXT("output_path"), OutputPath)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	// Drain both pipes while the child runs: stdout as raw bytes into the output file
	// (redirection changes the destination, not the bytes -- the CLI byte contract reaches
	// the file unmodified), stderr as text for failure diagnostics. Draining mid-run is
	// required: a large export would otherwise fill the pipe buffer and stall the child.
	uint64 BytesWritten = 0;
	uint64 RecordCount = 0;
	FString StdErrText;
	TArray<uint8> Chunk;
	bool bWriteFailed = false;

	// Returns whether either pipe had output.
	auto DrainPipes = [StdOutRead, StdErrRead, &OutputFile, &Chunk, &BytesWritten, &RecordCount, &bWriteFailed, &StdErrText]()
	{
		bool bReadAny = false;
		Chunk.Reset();
		while (FPlatformProcess::ReadPipeToArray(StdOutRead, Chunk))
		{
			bReadAny = true;
			if (!bWriteFailed)
			{
				if (OutputFile->Write(Chunk.GetData(), Chunk.Num()))
				{
					BytesWritten += Chunk.Num();
					for (const uint8 Byte : Chunk)
					{
						if (Byte == '\n')
						{
							++RecordCount;
						}
					}
				}
				else
				{
					bWriteFailed = true;
				}
			}
			Chunk.Reset();
		}
		const FString StdErrChunk = FPlatformProcess::ReadPipe(StdErrRead);
		StdErrText += StdErrChunk;
		return bReadAny || !StdErrChunk.IsEmpty();
	};

	bool bCancelled = false;
	double LastOutputSeconds = FPlatformTime::Seconds();
	while (FPlatformProcess::IsProcRunning(Child))
	{
		// True once the client cancels the MCP request (FMcpServer).
		if (UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
		{
			FPlatformProcess::TerminateProc(Child, /*KillTree*/ true);
			bCancelled = true;
			break;
		}
		// The child blocks whenever the pipe's small buffer is full, so this loop must not sleep while it writes:
		// a 10 ms sleep after every drain (a 15.6 ms timer tick on Windows) ran an 879 MB export at 1.5 MB/s on
		// Windows and 9 MB/s on Linux, where the CLI writes the same file at 26 and 35 MB/s. Right after a drain
		// the pipe is usually empty while the child formats its next records, so the loop yields until the child
		// has been quiet for 100 ms, and only then sleeps.
		if (DrainPipes())
		{
			LastOutputSeconds = FPlatformTime::Seconds();
		}
		else if (FPlatformTime::Seconds() - LastOutputSeconds < 0.1)
		{
			FPlatformProcess::YieldThread();
		}
		else
		{
			FPlatformProcess::Sleep(0.01f);
		}
	}
	if (!bCancelled)
	{
		DrainPipes();
	}

	int32 ExitCode = -1;
	const bool bGotExitCode = FPlatformProcess::GetProcReturnCode(Child, &ExitCode);
	FPlatformProcess::CloseProc(Child);
	FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
	FPlatformProcess::ClosePipe(StdErrRead, StdErrWrite);

	// Close (flushes) before reporting so a success summary always describes a complete file.
	OutputFile.Reset();

	// A cancel that arrived after the child exited still counts.
	// FMcpServer has logged the request as cancelled and sends no response, so the file goes
	// like that of any cancelled export.
	bCancelled = bCancelled || UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled();
	if (bCancelled)
	{
		// A cancelled request gets no response, so nothing would tell a later reader that the file is incomplete.
		IPlatformFile::GetPlatformPhysical().DeleteFile(*OutputPath);
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), TEXT("Export cancelled; the partial output file was deleted."))
			.Set(TEXT("output_path"), OutputPath)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	if (bWriteFailed)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(TEXT("Failed writing export output file: %s"), *OutputPath))
			.Set(TEXT("output_path"), OutputPath)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	if (!bGotExitCode || ExitCode != 0)
	{
		bOutIsError = true;
		return FJsonDomBuilder::FObject()
			.Set(TEXT("error"), FString::Printf(TEXT("Export child process failed with exit code %d."), ExitCode))
			.Set(TEXT("exit_code"), static_cast<double>(ExitCode))
			.Set(TEXT("stderr"), StdErrText.Left(2000))
			.Set(TEXT("output_path"), OutputPath)
			.ToString<TCondensedJsonPrintPolicy>();
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("status"), TEXT("ok"))
		.Set(TEXT("output_path"), OutputPath)
		.Set(TEXT("record_count"), static_cast<double>(RecordCount))
		.Set(TEXT("bytes_written"), static_cast<double>(BytesWritten))
		.Set(TEXT("exit_code"), 0)
		.ToString<TCondensedJsonPrintPolicy>();
}


FString TraceClose(const FInsightsTraceSession* Session, const FString& SessionId, TFunctionRef<void()> CloseSession)
{
	// Read before CloseSession, which frees the session. A session whose trace_open failed is freed too.
	const bool bWasLoaded = Session != nullptr && Session->IsLoaded();
	const FString ClosedFile = bWasLoaded ? Session->GetLoadedFilePath() : FString();
	const FPlatformMemoryStats StatsBefore = FPlatformMemory::GetStats();
	const uint64 MemoryBefore = StatsBefore.UsedPhysical;
	CloseSession();
	// The allocator (mimalloc in programs) keeps freed pages for reuse, and an idle server never gets them back to the OS.
	FMemory::Trim(/*bTrimThreadCaches*/ true);
	const FPlatformMemoryStats StatsAfter = FPlatformMemory::GetStats();
	const uint64 MemoryAfter = StatsAfter.UsedPhysical;
	if (Session != nullptr)
	{
		McpLog(FString::Printf(TEXT("trace_close %s: %s freed; memory %s"), *SessionId,
			bWasLoaded ? *ClosedFile : TEXT("(no trace loaded)"), *DescribeMemoryChange(StatsBefore, StatsAfter)));
	}

	if (!bWasLoaded)
	{
		return FJsonDomBuilder::FObject()
			.Set(TEXT("status"), TEXT("not_loaded"))
			.Set(TEXT("message"), TEXT("No trace was loaded; nothing to close."))
			.Set(TEXT("memory_bytes"), static_cast<double>(MemoryAfter))
			.ToString<TCondensedJsonPrintPolicy>();
	}

	return FJsonDomBuilder::FObject()
		.Set(TEXT("status"), TEXT("closed"))
		.Set(TEXT("session_id"), SessionId)
		.Set(TEXT("file"), ClosedFile)
		.Set(TEXT("memory_before_bytes"), static_cast<double>(MemoryBefore))
		.Set(TEXT("memory_after_bytes"), static_cast<double>(MemoryAfter))
		.Set(TEXT("released_bytes"), static_cast<double>(MemoryBefore > MemoryAfter ? MemoryBefore - MemoryAfter : 0))
		.ToString<TCondensedJsonPrintPolicy>();
}

FString ServerInfo(const FInsightsTraceSession* Session, const FString& SessionId, const TCHAR* ModeName, int32 NumLoadedTraces)
{
	const FMcpBuildInfo Build = GetMcpBuildInfo();
	const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();

	FJsonDomBuilder::FObject Json;
	Json.Set(TEXT("name"), TEXT("UnrealInsightsMCP"))
		.Set(TEXT("version"), McpServerVersion)
		.Set(TEXT("protocol_version"), McpProtocolVersion)
		.Set(TEXT("changelist"), static_cast<double>(Build.Changelist))
		.Set(TEXT("branch"), Build.Branch)
		.Set(TEXT("configuration"), Build.Configuration)
		.Set(TEXT("executable"), Build.ExecutablePath);
	if (Build.ExecutableTime != FDateTime::MinValue())
	{
		Json.Set(TEXT("executable_time"), Build.ExecutableTime.ToIso8601());
	}
	else
	{
		Json.Set(TEXT("executable_time"), nullptr);
	}
	Json.Set(TEXT("build_id"), Build.BuildId)
		.Set(TEXT("mode"), ModeName)
		.Set(TEXT("process_id"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()))
		.Set(TEXT("memory_used_bytes"), static_cast<double>(Memory.UsedPhysical))
		.Set(TEXT("memory_peak_bytes"), static_cast<double>(Memory.PeakUsedPhysical))
		.Set(TEXT("loaded_traces"), NumLoadedTraces);
	if (Session != nullptr && Session->IsLoaded())
	{
		Json.Set(TEXT("session_id"), SessionId).Set(TEXT("trace_file"), Session->GetLoadedFilePath());
	}
	else
	{
		Json.Set(TEXT("session_id"), nullptr).Set(TEXT("trace_file"), nullptr);
	}
	return Json.ToString<TCondensedJsonPrintPolicy>();
}

FString TraceSessions(const TArray<FMcpSessionListing>& Listings, const FString& WorkspaceKey, bool bAllWorkspaces)
{
	FJsonDomBuilder::FArray Sessions;
	FString CurrentId;
	for (const FMcpSessionListing& Listing : Listings)
	{
		const FInsightsTraceSession& Session = *Listing.Session;
		const FSessionMetadata& Meta = Session.GetSessionMetadata();
		FJsonDomBuilder::FObject Entry;
		Entry
			.Set(TEXT("session_id"), Listing.Id)
			.Set(TEXT("file"), Session.GetLoadedFilePath())
			.Set(TEXT("current"), Listing.bCurrent)
			.Set(TEXT("workspace"), Listing.WorkspaceKey)
			.Set(TEXT("opened_seconds_ago"), FMath::RoundToDouble(Listing.AgeSeconds))
			.Set(TEXT("project_name"), Meta.ProjectName)
			.Set(TEXT("platform"), Meta.Platform)
			.Set(TEXT("duration_seconds"), FMath::RoundToDouble(Meta.TraceDurationSeconds * 100.0) / 100.0);
		SetCoverageFields(Entry, Meta);
		Entry
			.Set(TEXT("include_memory"), Session.IsMemoryModeEnabled())
			.Set(TEXT("include_asset_loading"), Session.IsAssetLoadingModeEnabled())
			.Set(TEXT("include_net"), Session.IsNetModeEnabled())
			.Set(TEXT("include_csv_frames"), Session.IsCsvFramesModeEnabled())
			.Set(TEXT("include_objects"), Session.IsObjectsModeEnabled())
			.Set(TEXT("include_verse"), Session.IsVerseModeEnabled())
			.Set(TEXT("include_gpu"), Session.IsGpuModeEnabled());
		if (Listing.bCurrent)
		{
			CurrentId = Listing.Id;
		}
		Sessions.Add(Entry);
	}

	FJsonDomBuilder::FObject Result;
	Result
		.Set(TEXT("sessions"), Sessions)
		.Set(TEXT("count"), Listings.Num())
		.Set(TEXT("all_workspaces"), bAllWorkspaces)
		.Set(TEXT("workspace"), WorkspaceKey);
	if (CurrentId.IsEmpty())
	{
		Result.Set(TEXT("current_session_id"), nullptr);
	}
	else
	{
		Result.Set(TEXT("current_session_id"), CurrentId);
	}
	return Result.ToString<TCondensedJsonPrintPolicy>();
}

} // namespace McpTools
