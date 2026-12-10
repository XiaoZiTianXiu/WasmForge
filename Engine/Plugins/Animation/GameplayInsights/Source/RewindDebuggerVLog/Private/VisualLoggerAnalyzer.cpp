// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLoggerAnalyzer.h"

#include "Common/ProviderLock.h"
#include "HAL/LowLevelMemTracker.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/MemoryReader.h"
#include "VisualLoggerProvider.h"

FVisualLoggerAnalyzer::FVisualLoggerAnalyzer(TraceServices::IAnalysisSession& InSession, FVisualLoggerProvider& InProvider)
	: Session(InSession)
	, Provider(InProvider)
{
}

void FVisualLoggerAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	auto& Builder = Context.InterfaceBuilder;

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Builder.RouteEvent(RouteId_VisualLogEntry, "VisualLogger", "VisualLogEntry");
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	Builder.RouteEvent(RouteId_VisualLogEntryHeader, "VisualLogger", "VisualLogEntryHeader");
	Builder.RouteEvent(RouteId_VisualLogEntryChunk, "VisualLogger", "VisualLogEntryChunk");
	Builder.RouteEvent(RouteId_VisualLogEntrySmall, "VisualLogger", "VisualLogEntrySmall");
}

bool FVisualLoggerAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_AnalyzerOnEvent);
	LLM_SCOPE_BYNAME(TEXT("Insights/FVisualLoggerAnalyzer"));

	TraceServices::FProviderEditScopeLock ProviderEditScope(Provider);

	const auto& EventData = Context.EventData;
	switch (RouteId)
	{
		case RouteId_VisualLogEntryHeader:
		{
			FVLogEntry& LogEntry = Provider.AddLogEntry();
			LogEntry.EntryID = EventData.GetValue<uint32>("ID");
			const uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			LogEntry.RecordingTime = Context.EventTime.AsSeconds(Cycle);
			LogEntry.RecordingWorldTime = EventData.GetValue<double>("RecordingTime");
			LogEntry.OwnerID = EventData.GetValue<uint64>("OwnerID");
			LogEntry.Size = EventData.GetValue<uint32>("Size");
			LogEntry.Data.Reserve(LogEntry.Size);

			break;
		}

		case RouteId_VisualLogEntryChunk:
		{
			const uint32 ID = EventData.GetValue<uint32>("ID");
			const uint16 ChunkNum = EventData.GetValue<uint16>("ChunkNum");
			const uint16 Size = EventData.GetValue<uint16>("Size");
			TArrayView<const uint8> Data = EventData.GetArrayView<uint8>("Data");

			Provider.AddLogEntryChunk(ID, ChunkNum, Size, Data);

			break;
		}

		case RouteId_VisualLogEntrySmall:
		{
			const uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			const double RecordingTime = EventData.GetValue<double>("RecordingTime");
			const uint64 OwnerID = EventData.GetValue<uint64>("OwnerID");
			TArrayView<const uint8> Data = EventData.GetArrayView<uint8>("Data");

			Provider.AppendVisualLogEntryFromTraceData(OwnerID, Context.EventTime.AsSeconds(Cycle), RecordingTime, Data);

			break;
		}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
		case RouteId_VisualLogEntry:
		{
			const uint64 OwnerId = EventData.GetValue<uint64>("OwnerId");
			const uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			const double RecordingTime = EventData.GetValue<double>("RecordingTime");
			TArrayView<const uint8> Data = EventData.GetArrayView<uint8>("LogEntry");

			Provider.AppendVisualLogEntryFromTraceData(OwnerId, Context.EventTime.AsSeconds(Cycle), RecordingTime, Data);

			break;
		}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	return true;
}
