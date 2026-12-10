// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CsvTraceAnalyzer.h"

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"

// Public TraceServices utilities (LegacyAttachmentArray, LegacyAttachmentString)
#include "TraceServices/Utils.h"

#include <stdio.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
// FCsvTraceAnalyzer
////////////////////////////////////////////////////////////////////////////////////////////////////

FCsvTraceAnalyzer::FCsvTraceAnalyzer(const FTraceQueryOptions& InOptions)
	: FBaseTraceAnalyzer(InOptions)
{
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::TimerName)	= FString("TimerName");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::TimerId)		= FString("TimerId");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::ThreadName)	= FString("ThreadName");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::ThreadId)	= FString("ThreadId");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::StartTime)	= FString("StartTime");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::EndTime)		= FString("EndTime");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::Duration)	= FString("Duration");
	ColumnNamesMap.FindOrAdd(ECsvTraceColumnNames::Depth)		= FString("Depth");
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvTraceAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	FInterfaceBuilder& Builder = Context.InterfaceBuilder;

	// Always subscribe to diagnostics and frame events for metadata/structure
	Builder.RouteEvent(RouteId_DiagSession, "Diagnostics", "Session");
	Builder.RouteEvent(RouteId_DiagSession2, "Diagnostics", "Session2");
	Builder.RouteEvent(RouteId_BeginFrame, "Misc", "BeginFrame");
	Builder.RouteEvent(RouteId_EndFrame, "Misc", "EndFrame");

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

	if (ProcessingMode == ECsvTraceProcessingMode::AggregateStats)
	{
		puts("Name,Count,C.Avg,Incl,I.Min,I.Max,I.Avg,I.Med,Excl,E.Min,E.Max,E.Avg,E.Med");//Fix warning here
	}
	
}

void FCsvTraceAnalyzer::OnThreadInfo(const FThreadInfo& ThreadInfo)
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

void FCsvTraceAnalyzer::OnAnalysisEnd()
{
	// Calculate and output the Aggregated stats data for this trace, which will match these headers in this order:
	// Name,Count,C.Avg,Incl,I.Min,I.Max,I.Avg,I.Med,Excl,E.Min,E.Max,E.Avg,E.Med
	if (ProcessingMode == ECsvTraceProcessingMode::AggregateStats)
	{
		// FScopeGroupKey is Unique on SpecId+ThreadId (meaning we get the same SpecId multiple times if it appears on different threads)
		// But we want the overall aggregate timings inclusive of all threads, so we do three passes:
		// 1. Pass over all ScopeGroups and build a map of structs which is unique per SpecId, initially accumulating just the total stat count for each SpecId - this is required for the median calculation in step 2
		// 2. Pass over all ScopeGroups and build a map of structs which stores the counter stats/timers for each unique SpecId and accumulate values into that. Use the Median Index to calculate the median for the stat.
		// 3. For each entry in that new array, calculate and output the aggregated stats

		struct FScopeDataStatCounter
		{
			uint32 StatCountTotal = 0;
			uint32 StatCountIndex = 0;
			double InclusiveMinTime = 0.0;
			double InclusiveMaxTime = 0.0;
			double InclusiveMedTime = 0.0;
			double InclusiveTotalTime = 0.0;
			double ExclusiveMinTime = 0.0;
			double ExclusiveMaxTime = 0.0;
			double ExclusiveMedTime = 0.0;
			double ExclusiveTotalTime = 0.0;

			// Used to store the calculated Inclusive/Exclusive times to be used in Median calculation
			TArray<double> InclusiveTimeList;
			TArray<double> ExclusiveTimeList;
		};

		TMap<uint32, FScopeDataStatCounter> StatCounterMap;

		

		// Step 1 - setup totals
		for (TTuple<FScopeGroupKey, TArray<FScopeDataPoint>> ScopePair : ScopeGroups)
		{
			const FScopeGroupKey& Key = ScopePair.Key;
			const uint32 SpecId = Key.SpecId;

			FScopeDataStatCounter& Counter = StatCounterMap.FindOrAdd(SpecId);

			Counter.StatCountTotal += ScopePair.Value.Num();
		}

		// Step 2 - Count up inclusive/exclusive times per DataStatCounter and also find the Median
		for (TTuple<FScopeGroupKey, TArray<FScopeDataPoint>> ScopePair : ScopeGroups)
		{
			const FScopeGroupKey& Key = ScopePair.Key;
			const uint32 SpecId = Key.SpecId;

			FScopeDataStatCounter& Counter = StatCounterMap.FindOrAdd(SpecId);
			
			const uint32 HalfCount = Counter.StatCountTotal / 2;
			const uint32 CountIsEven = Counter.StatCountTotal % 2 == 0;

			for (FScopeDataPoint& DataPoint : ScopePair.Value)
			{
				double ThisStatInclusiveTime = FMath::Max(0.0, DataPoint.Duration);
				Counter.InclusiveMinTime = Counter.InclusiveMinTime > 0.0 ? FMath::Min(Counter.InclusiveMinTime, ThisStatInclusiveTime) : ThisStatInclusiveTime;
				Counter.InclusiveMaxTime = FMath::Max(Counter.InclusiveMaxTime, ThisStatInclusiveTime);
				Counter.InclusiveTotalTime += ThisStatInclusiveTime;
				Counter.InclusiveTimeList.Add(ThisStatInclusiveTime);

				double ThisStatExclusiveTime = FMath::Max(0.0, DataPoint.Duration - DataPoint.ChildInclusiveTime);
				Counter.ExclusiveMinTime = Counter.ExclusiveMinTime > 0.0 ? FMath::Min(Counter.ExclusiveMinTime, ThisStatExclusiveTime) : ThisStatExclusiveTime;
				Counter.ExclusiveMaxTime = FMath::Max(Counter.ExclusiveMaxTime, ThisStatExclusiveTime);
				Counter.ExclusiveTotalTime += ThisStatExclusiveTime;
				Counter.ExclusiveTimeList.Add(ThisStatExclusiveTime);

				Counter.StatCountIndex++;
			}
		}

		// Step 3 - Calculate overall Average times and Medians
		for(TTuple<uint32, FScopeDataStatCounter> StatEntry : StatCounterMap)
		{
			const uint32 SpecId = StatEntry.Key;
			FScopeDataStatCounter& StatCounter = StatEntry.Value;
			const double CountAvg = static_cast<double>(StatCounter.StatCountTotal);// Mimic ExportTimerStatistics behavior, where C.Avg is equal to Count (TimelineStatistics.cpp 216)

			const double InclusiveAvgTime = NumFrames > 0 ? StatCounter.InclusiveTotalTime / static_cast<double>(NumFrames) : 0.0;
			const double ExclusiveAvgTime = NumFrames > 0 ? StatCounter.ExclusiveTotalTime / static_cast<double>(NumFrames) : 0.0;

			StatCounter.InclusiveMedTime = TraceQueryLocal::CalculateMedian(StatCounter.InclusiveTimeList);
			StatCounter.ExclusiveMedTime = TraceQueryLocal::CalculateMedian(StatCounter.ExclusiveTimeList);

			const FString* StatNamePtr = CpuProfilerProvider->LookupTimerName(SpecId);

			FString Str = FString::Printf(TEXT("%s,%i,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f"), 
				StatNamePtr ? **StatNamePtr : TEXT("NULL"), StatCounter.StatCountTotal, CountAvg, StatCounter.InclusiveTotalTime, StatCounter.InclusiveMinTime, StatCounter.InclusiveMaxTime, InclusiveAvgTime, StatCounter.InclusiveMedTime, StatCounter.ExclusiveTotalTime, StatCounter.ExclusiveMinTime, StatCounter.ExclusiveMaxTime, ExclusiveAvgTime, StatCounter.ExclusiveMedTime);
			puts(TCHAR_TO_UTF8(*Str));
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Diagnostics
////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvTraceAnalyzer::OnDiagnosticsSession2(const FOnEventContext& Context)
{
	//Aggregate stats mode and column selection mode (TimingEvents) are mutually exclusive
	if (ProcessingMode == ECsvTraceProcessingMode::TimingEvents)
	{
		// Process the user defined columns option into a sanitized list of only valid columns
		FString ColumnsHeaderStr;
		uint32 BitIndex = 0;
		for (ECsvTraceColumnNames EnumVal : TEnumRange<ECsvTraceColumnNames>())
		{
			const FString EnumStr = ColumnNamesMap.FindOrAdd(EnumVal);
			ensure(EnumStr.Len() > 0);
			const bool bIncludeAll = Options.CsvColumns.IsEmpty();
			if (bIncludeAll || Options.CsvColumns.Contains(EnumStr, ESearchCase::IgnoreCase))
			{
				if (ColumnsHeaderStr.Len() > 0)
				{
					ColumnsHeaderStr += ",";
				}

				ColumnsHeaderStr += EnumStr;
				IncludedColumnBits |= (1 << BitIndex);
			}
			BitIndex++;
		}

		puts(TCHAR_TO_UTF8(*ColumnsHeaderStr));
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Frame
////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvTraceAnalyzer::OnBeginFrame(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint8 FrameType = EventData.GetValue<uint8>("FrameType");

	// TODO: When the new Frame Analyzer/Provider is implemented, refactor this function to properly
	// consider different frame types and index FrameTimings based on FrameNumber rather than inferring it
	// Filter to GameFrames only 
	if (FrameType != 0)
	{
		return;
	}

	uint64 Cycle = EventData.GetValue<uint64>("Cycle");
	double StartTime = Context.EventTime.AsSeconds(Cycle);

	// Feed the current frame index through to the provider so it can be used when tracking scopes
	if (CpuProfilerProvider)
	{
		CpuProfilerProvider->SetCurrentFrameNum(NumFrames);
	}

	++NumFrames;

	if (Options.bSummaryOnly || !PassesTimeFilter(StartTime))
	{
		return;
	}

	FrameTimings.Add(FFrameTiming(NumFrames-1, StartTime, 0, false));
}

void FCsvTraceAnalyzer::OnEndFrame(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint8 FrameType = EventData.GetValue<uint8>("FrameType");

	// TODO: When the new Frame Analyzer/Provider is implemented, refactor this function to properly
	// consider different frame types and index FrameTimings based on FrameNumber rather than inferring it
	// Filter to GameFrames only 
	if (FrameType != 0)
	{
		return;
	}

	uint64 Cycle = EventData.GetValue<uint64>("Cycle");
	double EndTime = Context.EventTime.AsSeconds(Cycle);

	if (Options.bSummaryOnly || !PassesTimeFilter(EndTime))
	{
		return;
	}

	if (FrameTimings.Num() > NumFrames - 1)
	{
		FrameTimings[NumFrames - 1].EndTime = EndTime;
		FrameTimings[NumFrames - 1].bIsCompleteFrame = true;

		if (ProcessingMode == ECsvTraceProcessingMode::TimingEvents)
		{
			FString FrameName = FString::Printf(TEXT("Game Frame %llu"), NumFrames - 1);

			FString CsvLine = FString::Printf(
				TEXT("%s,%llu,%s,%i,%.9f,%.9f,%.9f,%i"),
				*FrameName, NumFrames - 1, TEXT("Game Frames"), 0, FrameTimings[NumFrames - 1].StartTime, FrameTimings[NumFrames - 1].EndTime, FrameTimings[NumFrames - 1].EndTime - FrameTimings[NumFrames - 1].StartTime, 1);
			puts(TCHAR_TO_UTF8(*CsvLine));
		}
	}
}

bool FCsvTraceAnalyzer::IsColumnIncluded(ECsvTraceColumnNames Column)
{
	return (IncludedColumnBits & (1 << (ColumnBitType)Column)) != 0;
}

void FCsvTraceAnalyzer::OnScopeDataPointCallback(const FScopeDataPoint& Point)
{
	if (ProcessingMode == ECsvTraceProcessingMode::TimingEvents)
	{
		//TEMP - tidy up later
		const FString* TimerNamePtr = CpuProfilerProvider->LookupTimerName(Point.ResolvedTimerId);
		const FString* ThreadNamePtr = CpuProfilerProvider->LookupThreadName(Point.ThreadId);

		FString TimerName = TimerNamePtr ? *TimerNamePtr : TEXT("Unknown Name");
		FString ThreadName = ThreadNamePtr ? *ThreadNamePtr : TEXT("Unknown Thread");
		FString CsvLine;

		if (IsColumnIncluded(ECsvTraceColumnNames::TimerName))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += *TimerName;
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::TimerId))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%i"), Point.ResolvedTimerId);
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::ThreadName))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += *ThreadName;
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::ThreadId))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%i"), Point.ThreadId);
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::StartTime))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%.9f"), Point.Time);
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::EndTime))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%.9f"), Point.Time + Point.Duration);
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::Duration))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%.9f"), Point.Duration);
		}
		if (IsColumnIncluded(ECsvTraceColumnNames::Depth))
		{
			CsvLine += CsvLine.Len() > 0 ? "," : "";
			CsvLine += FString::Printf(TEXT("%i"), Point.Depth);
		}

		puts(TCHAR_TO_UTF8(*CsvLine));
	}
}
