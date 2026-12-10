// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonTraceAnalyzer.h"

#include "Containers/ArrayView.h"

// Public TraceServices utilities (LegacyAttachmentArray, LegacyAttachmentString)
#include "TraceServices/Utils.h"

#include <stdio.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
// FJsonTraceAnalyzer
////////////////////////////////////////////////////////////////////////////////////////////////////

FJsonTraceAnalyzer::FJsonTraceAnalyzer(const FTraceQueryOptions& InOptions)
	: FBaseTraceAnalyzer(InOptions)
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	FInterfaceBuilder& Builder = Context.InterfaceBuilder;

	// Capture the Unix epoch timestamp at which recording started
	Builder.RouteEvent(RouteId_NewTrace, "$Trace", "NewTrace");

	// Always subscribe to diagnostics and frame events for metadata/structure
	Builder.RouteEvent(RouteId_DiagSession, "Diagnostics", "Session");
	Builder.RouteEvent(RouteId_DiagSession2, "Diagnostics", "Session2");
	Builder.RouteEvent(RouteId_BeginFrame, "Misc", "BeginFrame");

	if (Options.bWantAllEvents)
	{
		Builder.RouteAllEvents(RouteId_AllEvents);
	}

	if (Options.bWantStats || Options.bWantAllEvents)
	{
		Builder.RouteEvent(RouteId_StatsSpec, "Stats", "Spec");
		Builder.RouteEvent(RouteId_StatsEventBatch, "Stats", "EventBatch");
		Builder.RouteEvent(RouteId_StatsEventBatch2, "Stats", "EventBatch2");
	}

	// Note: CpuProfiler and Counters routes are registered by the factory-created analyzers,
	// not by this analyzer. See TraceQuery.cpp for the wiring.
}

void FJsonTraceAnalyzer::OnThreadInfo(const FThreadInfo& ThreadInfo)
{
	// Feed thread names from the trace's Diagnostics.Thread events into our CpuProfiler provider
	if (CpuProfilerProvider)
	{
		uint32 ThreadId = ThreadInfo.GetId();
		FString Name = ThreadInfo.GetName();
		if (!Name.IsEmpty())
		{
			CpuProfilerProvider->SetThreadName(ThreadId, *Name);
		}
	}
}

void FJsonTraceAnalyzer::OnAnalysisEnd()
{
	// Emit the session record now that both $Trace.NewTrace (startTime) and
	// Diagnostics.Session2 (metadata) are guaranteed to have been processed.
	if (PendingSession.IsSet())
	{
		const FPendingSessionInfo& S = PendingSession.GetValue();
		FString Line = FString::Printf(
			TEXT("{")
			TEXT("\"type\":\"session\",")
			TEXT("\"startTime\":%.3f,")
			TEXT("\"platform\":\"%s\",")
			TEXT("\"appName\":\"%s\",")
			TEXT("\"projectName\":\"%s\",")
			TEXT("\"branch\":\"%s\",")
			TEXT("\"buildVersion\":\"%s\",")
			TEXT("\"engineVersion\":\"%s\",")
			TEXT("\"changelist\":%u,")
			TEXT("\"configuration\":\"%s\",")
			TEXT("\"targetType\":\"%s\"")
			TEXT("}"),
			StartTimeSinceEpoch,
			*JsonEscape(S.Platform), *JsonEscape(S.AppName), *JsonEscape(S.ProjectName),
			*JsonEscape(S.Branch), *JsonEscape(S.BuildVersion), *JsonEscape(S.EngineVersion), S.Changelist,
			*JsonEscape(S.Configuration), *JsonEscape(S.TargetType));
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}

	// Flush buffered frame groups as grouped JSONL
	static const char* FrameTypeNames[] = { "game", "render" };
	for (TPair<uint8, TArray<double>>& Pair : FrameGroups)
	{
		uint8 FrameType = Pair.Key;
		TArray<double>& Times = Pair.Value;
		const char* FrameTypeName = (FrameType < UE_ARRAY_COUNT(FrameTypeNames)) ? FrameTypeNames[FrameType] : "unknown";

		FString DataArray;
		DataArray.Reserve(Times.Num() * 16);
		DataArray += TEXT("[");
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Index > 0)
			{
				DataArray += TEXT(",");
			}
			DataArray += FString::Printf(TEXT("%.6f"), Times[Index]);
		}
		DataArray += TEXT("]");

		FString Line = FString::Printf(
			TEXT("{\"type\":\"frame\",\"frameType\":\"%s\",\"count\":%d,\"data\":%s}"),
			ANSI_TO_TCHAR(FrameTypeName), Times.Num(), *DataArray);
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}

	// Emit CSV frame number records (populated when bWantCsvFrameNumbers is set).
	// One record per game frame that had a "Frame" scope with RHI breadcrumb metadata.
	// {"type":"csv_frame_number","time_s":N.NNN,"csv_frame":NNN}
	for (const TPair<double, int64>& Pair : CsvFrameNumbers)
	{
		FString Line = FString::Printf(
			TEXT("{\"type\":\"csv_frame_number\",\"time_s\":%.6f,\"csv_frame\":%lld}"),
			Pair.Key, Pair.Value);
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}

	// Flush buffered CPU scope groups as grouped JSONL
	for (TPair<FScopeGroupKey, TArray<FScopeDataPoint>>& Pair : ScopeGroups)
	{
		const FScopeGroupKey& Key = Pair.Key;
		TArray<FScopeDataPoint>& Points = Pair.Value;

		// Resolve timer name via the CpuProfiler provider
		FString TimerName;
		if (CpuProfilerProvider)
		{
			const FString* Name = CpuProfilerProvider->LookupTimerName(Key.SpecId);
			TimerName = Name ? *Name : FString::Printf(TEXT("Timer_%u"), Key.SpecId);
		}
		else
		{
			TimerName = FString::Printf(TEXT("Timer_%u"), Key.SpecId);
		}

		// Resolve parent names for this group's data points
		// Build data array: [[time,dur,depth,parentName],...]
		FString DataArray;
		DataArray.Reserve(Points.Num() * 48);
		DataArray += TEXT("[");
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			if (Index > 0)
			{
				DataArray += TEXT(",");
			}

			FString ParentName;
			if (Points[Index].ParentSpecId != 0 && CpuProfilerProvider)
			{
				const FString* Name = CpuProfilerProvider->LookupTimerName(Points[Index].ParentSpecId);
				if (Name)
				{
					ParentName = *Name;
				}
			}

			if (ParentName.IsEmpty())
			{
				DataArray += FString::Printf(TEXT("[%.6f,%.9g,%d,null]"),
					Points[Index].Time, Points[Index].Duration, Points[Index].Depth);
			}
			else
			{
				DataArray += FString::Printf(TEXT("[%.6f,%.9g,%d,\"%s\"]"),
					Points[Index].Time, Points[Index].Duration, Points[Index].Depth,
					*JsonEscape(ParentName));
			}
		}
		DataArray += TEXT("]");

		// Resolve thread name via the CpuProfiler provider
		FString ThreadName;
		if (CpuProfilerProvider)
		{
			const FString* Name = CpuProfilerProvider->LookupThreadName(Key.ThreadId);
			ThreadName = Name ? *Name : FString::Printf(TEXT("Thread_%u"), Key.ThreadId);
		}
		else
		{
			ThreadName = FString::Printf(TEXT("Thread_%u"), Key.ThreadId);
		}

		FString Line = FString::Printf(
			TEXT("{\"type\":\"cpu_scope\",\"thread\":%u,\"threadName\":\"%s\",\"specId\":%u,\"name\":\"%s\",\"count\":%d,\"data\":%s}"),
			Key.ThreadId, *JsonEscape(ThreadName), Key.SpecId, *JsonEscape(TimerName), Points.Num(), *DataArray);
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}

	if (Options.bSummaryOnly)
	{
		fprintf(stdout, "=== TraceQuery Summary ===\n");
		fprintf(stdout, "Stats specs:      %llu\n", NumStatsSpecs);
		fprintf(stdout, "Stats batches:    %llu\n", NumStatsBatches);
		fprintf(stdout, "Stats operations: %llu\n", NumStatsOps);
		fprintf(stdout, "Counter specs:    %llu\n", NumCounterSpecs);
		fprintf(stdout, "Counter values:   %llu\n", NumCounterValues);
		fprintf(stdout, "Frames:           %llu\n", NumFrames);
		fprintf(stdout, "CPU timer specs:  %llu\n", NumCpuSpecs);
		fprintf(stdout, "CPU events:       %llu\n", NumCpuEvents);
		fprintf(stdout, "Total events:     %llu\n", NumTotalEvents);
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// NewTrace / Diagnostics
////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::OnNewTrace(const FOnEventContext& Context)
{
	StartTimeSinceEpoch = Context.EventData.GetValue<double>("StartDateTime");
}

void FJsonTraceAnalyzer::OnDiagnosticsSession2(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;

	static const char* ConfigNames[] = { "Unknown", "Debug", "DebugGame", "Development", "Shipping", "Test" };
	static const char* TargetNames[] = { "Unknown", "Game", "Server", "Client", "Editor", "Program" };
	uint8 ConfigurationType = EventData.GetValue<uint8>("ConfigurationType");
	uint8 TargetType        = EventData.GetValue<uint8>("TargetType");

	FPendingSessionInfo& S = PendingSession.Emplace();
	EventData.GetString("Platform",     S.Platform);
	EventData.GetString("AppName",      S.AppName);
	EventData.GetString("ProjectName",  S.ProjectName);
	EventData.GetString("Branch",         S.Branch);
	EventData.GetString("BuildVersion",   S.BuildVersion);
	EventData.GetString("EngineVersion",  S.EngineVersion);
	S.Changelist     = EventData.GetValue<uint32>("Changelist", 0);
	S.Configuration  = ANSI_TO_TCHAR((ConfigurationType < UE_ARRAY_COUNT(ConfigNames)) ? ConfigNames[ConfigurationType] : "Unknown");
	S.TargetType     = ANSI_TO_TCHAR((TargetType       < UE_ARRAY_COUNT(TargetNames)) ? TargetNames[TargetType]        : "Unknown");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Stats
////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::OnProcessedStatsEventBatch(const FStatEventValue& Event)
{
	static const char* OpNames[] = { "inc", "dec", "add", "set", "add", "set" };
	const uint8 OpIndex = static_cast<uint8>(Event.OpType);
	const char* OpName = (OpIndex < UE_ARRAY_COUNT(OpNames)) ? OpNames[OpIndex] : "unknown";

	if (Event.ValueType == ETraceCounterValueType::Type_Double)
	{
		FString Line = FString::Printf(
			TEXT("{\"type\":\"stat\",\"time\":%.6f,\"thread\":%u,\"statId\":%u,\"name\":\"%s\",\"group\":\"%s\",\"op\":\"%s\",\"value\":%.9g}"),
			Event.Time, Event.ThreadId, Event.StatId, *JsonEscape(Event.Name), *JsonEscape(Event.Group), ANSI_TO_TCHAR(OpName), Event.DoubleValue);
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}
	else
	{
		FString Line = FString::Printf(
			TEXT("{\"type\":\"stat\",\"time\":%.6f,\"thread\":%u,\"statId\":%u,\"name\":\"%s\",\"group\":\"%s\",\"op\":\"%s\",\"value\":%lld}"),
			Event.Time, Event.ThreadId, Event.StatId, *JsonEscape(Event.Name), *JsonEscape(Event.Group), ANSI_TO_TCHAR(OpName), Event.Int64Value);
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	}
}

void FJsonTraceAnalyzer::OnTraceCounterValue(const FTraceCounterValue& CounterValue)
{
	FString Line;

	switch (CounterValue.ValueType)
	{
	case ETraceCounterValueType::Type_Double:
		Line = FString::Printf(
			TEXT("{\"type\":\"counter\",\"time\":%.6f,\"counterId\":%u,\"name\":\"%s\",\"value\":%.9g}"),
			CounterValue.Time, (uint32)CounterValue.CounterId, *JsonEscape(CounterValue.Name), CounterValue.DoubleValue);
		break;
	case ETraceCounterValueType::Type_Int64:
		Line = FString::Printf(
			TEXT("{\"type\":\"counter\",\"time\":%.6f,\"counterId\":%u,\"name\":\"%s\",\"value\":%lld}"),
			CounterValue.Time, (uint32)CounterValue.CounterId, *JsonEscape(CounterValue.Name), CounterValue.Int64Value);
		break;
	}
	
	EmitJsonLine(TCHAR_TO_UTF8(*Line));
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Frame
////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::OnBeginFrame(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint8 FrameType = EventData.GetValue<uint8>("FrameType");
	uint64 Cycle = EventData.GetValue<uint64>("Cycle");
	double Time = Context.EventTime.AsSeconds(Cycle);

	++NumFrames;

	if (Options.bSummaryOnly || !PassesTimeFilter(Time))
	{
		return;
	}

	FrameGroups.FindOrAdd(FrameType).Add(Time);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Helpers
////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::EmitJsonLine(const char* JsonLine)
{
	if (!Options.bSummaryOnly)
	{
		puts(JsonLine);
	}
}

FString FJsonTraceAnalyzer::JsonEscape(const FString& Input)
{
	FString Result;
	Result.Reserve(Input.Len() + 8);

	for (int32 Index = 0; Index < Input.Len(); ++Index)
	{
		TCHAR Ch = Input[Index];
		switch (Ch)
		{
		case TEXT('"'):  Result += TEXT("\\\""); break;
		case TEXT('\\'): Result += TEXT("\\\\"); break;
		case TEXT('\n'): Result += TEXT("\\n");  break;
		case TEXT('\r'): Result += TEXT("\\r");  break;
		case TEXT('\t'): Result += TEXT("\\t");  break;
		default:
			if (Ch < 0x20)
			{
				Result += FString::Printf(TEXT("\\u%04x"), (uint32)Ch);
			}
			else
			{
				Result.AppendChar(Ch);
			}
			break;
		}
	}

	return Result;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Memory (post-analysis)
////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::EmitMemoryTags(const TraceServices::IMemoryProvider& MemProvider)
{
	MemProvider.BeginRead();

	const double StartTime = (Options.TimeA >= 0.0) ? Options.TimeA : 0.0;
	const double EndTime   = (Options.TimeB   >= 0.0) ? Options.TimeB   : 1e30;

	// First pass: collect tags that pass the filter and emit their definitions.
	TArray<TraceServices::FMemoryTagInfo> MatchingTags;
	MemProvider.EnumerateTags([&](const TraceServices::FMemoryTagInfo& Tag)
	{
		if (!Options.MemoryTagFilter.IsEmpty())
		{
			if (!Tag.Name.Contains(Options.MemoryTagFilter, ESearchCase::IgnoreCase))
			{
				return;
			}
		}
		MatchingTags.Add(Tag);

		FString Line = FString::Printf(
			TEXT("{\"type\":\"mem_tag\",\"tagId\":%lld,\"parentId\":%lld,\"name\":\"%s\"}"),
			Tag.Id, Tag.ParentId, *JsonEscape(Tag.Name));
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	});

	// Second pass: emit time-series samples for each matching tag x tracker.
	MemProvider.EnumerateTrackers([&](const TraceServices::FMemoryTrackerInfo& Tracker)
	{
		for (const TraceServices::FMemoryTagInfo& Tag : MatchingTags)
		{
			if (MemProvider.GetTagSampleCount(Tracker.Id, Tag.Id) == 0)
			{
				continue;
			}

			MemProvider.EnumerateTagSamples(Tracker.Id, Tag.Id, StartTime, EndTime,
				/*bIncludeRangeNeighbors=*/false,
				[&](double Time, double /*Duration*/, const TraceServices::FMemoryTagSample& Sample)
				{
					FString Line = FString::Printf(
						TEXT("{\"type\":\"mem_tag_sample\",\"tagId\":%lld,\"name\":\"%s\",\"trackerId\":%d,\"time\":%.6f,\"value_bytes\":%lld}"),
						Tag.Id, *JsonEscape(Tag.Name), (int32)Tracker.Id, Time, (int64)Sample.Value);
					EmitJsonLine(TCHAR_TO_UTF8(*Line));
				});
		}
	});

	MemProvider.EndRead();
}

void FJsonTraceAnalyzer::EmitMemoryTimeline(const TraceServices::IAllocationsProvider& AllocProvider)
{
	AllocProvider.BeginRead();

	const int32 NumPoints = AllocProvider.GetTimelineNumPoints();
	if (NumPoints == 0)
	{
		AllocProvider.EndRead();
		return;
	}

	int32 StartIndex = 0;
	int32 EndIndex   = NumPoints - 1;

	if (Options.TimeA >= 0.0 || Options.TimeB >= 0.0)
	{
		const double FilterStart = (Options.TimeA >= 0.0) ? Options.TimeA : 0.0;
		const double FilterEnd   = (Options.TimeB   >= 0.0) ? Options.TimeB   : 1e30;
		AllocProvider.GetTimelineIndexRange(FilterStart, FilterEnd, StartIndex, EndIndex);
		if (StartIndex < 0)
		{
			StartIndex = 0;
		}
		if (EndIndex >= NumPoints)
		{
			EndIndex = NumPoints - 1;
		}
	}

	if (StartIndex > EndIndex)
	{
		AllocProvider.EndRead();
		return;
	}

	AllocProvider.EnumerateTimeline(
		TraceServices::IAllocationsProvider::ETimelineU64::MaxTotalAllocatedMemory,
		StartIndex, EndIndex,
		[this](double Time, double Duration, uint64 Value)
		{
			// Last bucket has infinite duration (open-ended). JSON does not support
			// inf  --  emit null so consumers can treat it as unknown/unbounded.
			FString DurationStr = FMath::IsFinite(Duration)
				? FString::Printf(TEXT("%.9g"), Duration)
				: TEXT("null");
			FString Line = FString::Printf(
				TEXT("{\"type\":\"mem_timeline\",\"time\":%.6f,\"duration\":%s,\"total_alloc_bytes\":%llu}"),
				Time, *DurationStr, Value);
			EmitJsonLine(TCHAR_TO_UTF8(*Line));
		});

	AllocProvider.EndRead();
}

void FJsonTraceAnalyzer::EmitAllocationTags(const TraceServices::IAllocationsProvider& AllocProvider)
{
	AllocProvider.BeginRead();

	AllocProvider.EnumerateTags([this](const TCHAR* Name, const TCHAR* FullPath, TraceServices::TagIdType TagId, TraceServices::TagIdType ParentTagId)
	{
		// Skip tags with no name
		if (!Name || *Name == TEXT('\0'))
		{
			return;
		}

		FString NameStr(Name);
		FString FullPathStr(FullPath ? FullPath : Name);

		FString Line = FString::Printf(
			TEXT("{\"type\":\"alloc_tag\",\"tagId\":%u,\"parentTagId\":%u,\"name\":\"%s\",\"fullPath\":\"%s\"}"),
			TagId, ParentTagId, *JsonEscape(NameStr), *JsonEscape(FullPathStr));
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	});

	AllocProvider.EndRead();
}

void FJsonTraceAnalyzer::EmitPackageMemory(
	const TraceServices::IAllocationsProvider& AllocProvider,
	const TraceServices::IMetadataProvider& MetadataProvider,
	const TraceServices::IDefinitionProvider& DefinitionProvider,
	const FPackageMemoryQuery& Query)
{
	// Narrow schema lookup to its own scope -- Schema pointer is stable post-release
	// (schemas are registered once and never removed during analysis).
	uint16 AssetMetadataType;
	const TraceServices::FMetadataSchema* Schema;
	{
		TraceServices::FProviderReadScopeLock MetaSchemaLock(MetadataProvider);
		AssetMetadataType = MetadataProvider.GetRegisteredMetadataType(TEXT("Asset"));
		if (AssetMetadataType == TraceServices::IMetadataProvider::InvalidMetadataType)
		{
			return;
		}
		Schema = MetadataProvider.GetRegisteredMetadataSchema(AssetMetadataType);
		if (!Schema)
		{
			return;
		}
	}

	// Accumulate size and allocation count per (LLM tag, package, class) triple.
	// TagPackageClassSizes[LlmTag][PackageName][ClassName] = total bytes
	// TagTotals[LlmTag] = total bytes across all packages in that tag (for sorting)
	// Allocations without Asset metadata are counted under package "N/A".
	static const FString NAPackage = TEXT("N/A");
	static const FString NATag     = TEXT("N/A");

	TMap<FString, TMap<FString, TMap<FString, uint64>>> TagPackageClassSizes;
	TMap<FString, TMap<FString, TMap<FString, uint32>>> TagPackageClassCounts;
	TMap<FString, TMap<FString, uint64>> TagPackageTotals;
	TMap<FString, uint64> TagTotals;

	AllocProvider.BeginRead();

	TraceServices::IAllocationsProvider::FQueryParams Params{};
	Params.TimeA = Query.TimeA;
	Params.TimeB = (Query.TimeB >= 0.0) ? Query.TimeB : TNumericLimits<double>::Max();
	Params.TimeC = Query.TimeC;
	Params.TimeD = Query.TimeD;
	Params.Rule  = Query.Rule;

	TraceServices::IAllocationsProvider::FQueryHandle QueryHandle = AllocProvider.StartQuery(Params);

	for (;;)
	{
		const TraceServices::IAllocationsProvider::FQueryStatus Status = AllocProvider.PollQuery(QueryHandle);

		if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Available)
		{
			TraceServices::FProviderReadScopeLock MetaBatchLock(MetadataProvider);
			TraceServices::IAllocationsProvider::FQueryResult QueryResult = Status.NextResult();
			if (!QueryResult)
			{
				continue;
			}

			const TraceServices::IAllocationsProvider::FAllocations* Allocations = QueryResult.Get();
			const uint32 NumAllocs = Allocations->Num();

			for (uint32 Index = 0; Index < NumAllocs; ++Index)
			{
				const TraceServices::IAllocationsProvider::FAllocation* Allocation = Allocations->Get(Index);
				if (!Allocation)
				{
					continue;
				}

				// Resolve LLM tag name (full path, e.g. "UI/UI Text").
				TraceServices::TagIdType LlmTagId = Allocation->GetTag();
				const TCHAR* TagPathRaw = AllocProvider.GetTagFullPath(LlmTagId);
				FString LlmTagName = (TagPathRaw && *TagPathRaw) ? FString(TagPathRaw) : NATag;

				const uint64 AllocSize = Allocation->GetSize();
				const uint32 MetadataId = Allocation->GetMetadataId();

				if (MetadataId == TraceServices::IMetadataProvider::InvalidMetadataId)
				{
					// No Asset metadata  --  count under "N/A" package within the LLM tag.
					TagPackageClassSizes.FindOrAdd(LlmTagName).FindOrAdd(NAPackage).FindOrAdd(TEXT("Unknown")) += AllocSize;
					TagPackageClassCounts.FindOrAdd(LlmTagName).FindOrAdd(NAPackage).FindOrAdd(TEXT("Unknown")) += 1;
					TagPackageTotals.FindOrAdd(LlmTagName).FindOrAdd(NAPackage) += AllocSize;
					TagTotals.FindOrAdd(LlmTagName) += AllocSize;
					continue;
				}

				MetadataProvider.EnumerateMetadata(
					Allocation->GetAllocThreadId(), MetadataId,
					[AssetMetadataType, Schema, &Allocation, &LlmTagName, &AllocSize,
					 &TagPackageClassSizes, &TagPackageClassCounts, &TagPackageTotals, &TagTotals,
					 &DefinitionProvider]
					(uint32 StackDepth, uint16 Type, const void* Data, uint32 Size) -> bool
					{
						if (Type == AssetMetadataType)
						{
							TraceServices::FProviderReadScopeLock DefReadLock(DefinitionProvider);
							const auto Reader = Schema->Reader();

							// Field 2 = Package, Field 1 = Class (from AssetMetadataTrace.h schema)
							const auto* PackageNameRef = Reader.GetValueAs<UE::Trace::FEventRef32>((uint8*)Data, 2);
							const auto* ClassNameRef   = Reader.GetValueAs<UE::Trace::FEventRef32>((uint8*)Data, 1);

							if (!PackageNameRef)
							{
								return true; // malformed schema -- skip this allocation
							}
							const auto* PackageDef = DefinitionProvider.Get<TraceServices::FStringDefinition>(*PackageNameRef);
							FString PackageName = (PackageDef && PackageDef->Display && *PackageDef->Display != TEXT('\0'))
								? FString(PackageDef->Display) : TEXT("N/A");

							FString ClassName;
							if (ClassNameRef)
							{
								const auto* ClassDef = DefinitionProvider.Get<TraceServices::FStringDefinition>(*ClassNameRef);
								if (ClassDef && ClassDef->Display && *ClassDef->Display != TEXT('\0'))
								{
									ClassName = FString(ClassDef->Display);
								}
							}
							if (ClassName.IsEmpty())
							{
								ClassName = TEXT("Unknown");
							}

							TagPackageClassSizes.FindOrAdd(LlmTagName).FindOrAdd(PackageName).FindOrAdd(ClassName) += AllocSize;
							TagPackageClassCounts.FindOrAdd(LlmTagName).FindOrAdd(PackageName).FindOrAdd(ClassName) += 1;
							TagPackageTotals.FindOrAdd(LlmTagName).FindOrAdd(PackageName) += AllocSize;
							TagTotals.FindOrAdd(LlmTagName) += AllocSize;

							return false; // found Asset metadata, stop enumerating stack
						}
						return true; // keep looking up the stack
					});
			}
		}
		else if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Working)
		{
			FPlatformProcess::Sleep(0.01f);
		}
		else // Done or Unknown
		{
			break;
		}
	}

	AllocProvider.CancelQuery(QueryHandle);
	AllocProvider.EndRead();

	// Sort LLM tags by total size descending, packages within each tag by size desc.
	TArray<FString> TagNames;
	TagTotals.GetKeys(TagNames);
	TagNames.Sort([&TagTotals](const FString& A, const FString& B)
	{
		return TagTotals[A] > TagTotals[B];
	});

	// Emit one JSONL record per (LLM tag, package) with an inline classes array.
	// Field "llm_tag" carries the tag full path so consumers can reconstruct the hierarchy.
	for (const FString& TagName : TagNames)
	{
		const TMap<FString, uint64>& PkgTotals = TagPackageTotals[TagName];

		TArray<FString> PackageNames;
		PkgTotals.GetKeys(PackageNames);
		PackageNames.Sort([&PkgTotals](const FString& A, const FString& B)
		{
			return PkgTotals[A] > PkgTotals[B];
		});

		for (const FString& PkgName : PackageNames)
		{
			uint64 PkgTotalBytes = PkgTotals[PkgName];

			const TMap<FString, uint64>& ClassSizes  = TagPackageClassSizes[TagName][PkgName];
			const TMap<FString, uint32>& ClassCounts = TagPackageClassCounts[TagName][PkgName];

			TArray<FString> ClassNames;
			ClassSizes.GetKeys(ClassNames);
			ClassNames.Sort([&ClassSizes](const FString& A, const FString& B)
			{
				return ClassSizes[A] > ClassSizes[B];
			});

			uint32 PkgTotalCount = 0;
			for (const FString& CN : ClassNames)
			{
				PkgTotalCount += ClassCounts.FindRef(CN);
			}

			FString ClassesArray = TEXT("[");
			for (int32 CI = 0; CI < ClassNames.Num(); ++CI)
			{
				if (CI > 0)
			{
				ClassesArray += TEXT(",");
			}
				const FString& CN = ClassNames[CI];
				ClassesArray += FString::Printf(
					TEXT("{\"name\":\"%s\",\"size_bytes\":%llu,\"alloc_count\":%u}"),
					*JsonEscape(CN), ClassSizes[CN], ClassCounts.FindRef(CN));
			}
			ClassesArray += TEXT("]");

			FString Line;
			if (Query.Id.IsEmpty())
			{
				Line = FString::Printf(
					TEXT("{\"type\":\"pkg_mem\",\"llm_tag\":\"%s\",\"name\":\"%s\",\"size_bytes\":%llu,\"alloc_count\":%u,\"classes\":%s}"),
					*JsonEscape(TagName), *JsonEscape(PkgName), PkgTotalBytes, PkgTotalCount, *ClassesArray);
			}
			else
			{
				Line = FString::Printf(
					TEXT("{\"type\":\"pkg_mem\",\"query_id\":\"%s\",\"llm_tag\":\"%s\",\"name\":\"%s\",\"size_bytes\":%llu,\"alloc_count\":%u,\"classes\":%s}"),
					*JsonEscape(Query.Id), *JsonEscape(TagName), *JsonEscape(PkgName),
					PkgTotalBytes, PkgTotalCount, *ClassesArray);
			}
			EmitJsonLine(TCHAR_TO_UTF8(*Line));
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FJsonTraceAnalyzer::EmitLogMessages(const TraceServices::ILogProvider& LogProvider)
{
	// Enumerate log messages within the requested time range (or full trace if no filter).
	// Each record: {"type":"log_msg","time_s":N.NNN,"category":"LogFort","verbosity":"Warning","message":"..."}
	const double StartS = (Options.TimeA >= 0.0) ? Options.TimeA : 0.0;
	const double EndS   = (Options.TimeB   >= 0.0) ? Options.TimeB   : TNumericLimits<double>::Max();

	TraceServices::FProviderReadScopeLock LogReadLock(LogProvider);
	LogProvider.EnumerateMessages(StartS, EndS, [&](const TraceServices::FLogMessageInfo& Msg)
	{
		if (!Msg.Message || !*Msg.Message)
		{
			return;
		}

		const TCHAR* CategoryName = (Msg.Category && Msg.Category->Name) ? Msg.Category->Name : TEXT("");
		const TCHAR* VerbosityStr = ::ToString(Msg.Verbosity);

		FString Line = FString::Printf(
			TEXT("{\"type\":\"log_msg\",\"time_s\":%.6f,\"category\":\"%s\",\"verbosity\":\"%s\",\"message\":\"%s\"}"),
			Msg.Time,
			*JsonEscape(FString(CategoryName)),
			*JsonEscape(FString(VerbosityStr)),
			*JsonEscape(FString(Msg.Message)));
		EmitJsonLine(TCHAR_TO_UTF8(*Line));
	});
}

void FJsonTraceAnalyzer::EmitRegions(const TraceServices::IRegionProvider& RegionProvider)
{
	// Enumerate all timing regions from the default timeline.
	// Each record: {"type":"region","name":"...","begin_s":N.NNN,"end_s":N.NNN}
	// end_s is -1.0 for open-ended regions (TRACE_BEGIN_REGION with no matching TRACE_END_REGION).
	RegionProvider.BeginRead();

	const TraceServices::IRegionTimeline& Timeline = RegionProvider.GetDefaultTimeline();
	Timeline.EnumerateLanes([&](const TraceServices::FRegionLane& Lane, const int32 /*Depth*/)
	{
		Lane.EnumerateRegions(0.0, TNumericLimits<double>::Max(),
			[&](const TraceServices::FTimeRegion& Region) -> bool
		{
			const TCHAR* Name = Region.Timer ? Region.Timer->Name : nullptr;
			if (!Name || !*Name)
			{
				return true;
			}

			const double BeginS = Region.BeginTime;
			const bool bOpen    = !FMath::IsFinite(Region.EndTime) || Region.EndTime >= 1e29;
			const double EndS   = bOpen ? -1.0 : Region.EndTime;

			if (!PassesTimeFilter(BeginS))
			{
				return true;
			}

			FString Line = FString::Printf(
				TEXT("{\"type\":\"region\",\"name\":\"%s\",\"begin_s\":%.6f,\"end_s\":%.6f}"),
				*JsonEscape(FString(Name)), BeginS, EndS);
			EmitJsonLine(TCHAR_TO_UTF8(*Line));
			return true;
		});
	});

	RegionProvider.EndRead();
}
