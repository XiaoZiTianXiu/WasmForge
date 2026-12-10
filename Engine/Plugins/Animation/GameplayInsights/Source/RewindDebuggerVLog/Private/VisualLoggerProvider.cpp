// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLoggerProvider.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/MemoryReader.h"

namespace TraceServices
{
thread_local FProviderLock::FThreadLocalState GVisualLoggerProviderLockState;
}

FName FVisualLoggerProvider::ProviderName("VisualLoggerProvider");

#define LOCTEXT_NAMESPACE "VisualLoggerProvider"

FVisualLoggerProvider::FVisualLoggerProvider(TraceServices::IAnalysisSession& InSession)
	: Session(InSession)
{
}

bool FVisualLoggerProvider::ReadVisualLogEntryTimeline(const uint64 InObjectId, TFunctionRef<void(const VisualLogEntryTimeline&)> Callback) const
{
	ReadAccessCheck();

	const uint32* IndexPtr = ObjectIdToLogEntryTimelines.Find(InObjectId);
	if (IndexPtr != nullptr)
	{
		if (*IndexPtr < static_cast<uint32>(LogEntryTimelines.Num()))
		{
			Callback(*LogEntryTimelines[*IndexPtr]);
			return true;
		}
	}

	return false;
}

void FVisualLoggerProvider::ReadVisualLogEntryTimelines(TFunctionRef<TraceServices::EEventEnumerate(const VisualLogEntryTimeline&)> Callback) const
{
	ReadAccessCheck();

	for (const TSharedRef<TraceServices::TPointTimeline<FVisualLogEntry, FVLogTimelineSettings>>& Timeline : LogEntryTimelines)
	{
		if (Callback(Timeline.Get()) == TraceServices::EEventEnumerate::Stop)
		{
			break;
		}
	}
}

void FVisualLoggerProvider::EnumerateCategories(TFunctionRef<void(const FName&)> Callback) const
{
	ReadAccessCheck();

	for (const FName& Category : Categories)
	{
		Callback(Category);
	}
}

void FVisualLoggerProvider::AppendVisualLogEntry(uint64 InObjectId, double InTime, FVisualLogEntry&& Entry)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_AppendLogEntry);
	EditAccessCheck();

	TSharedPtr<TraceServices::TPointTimeline<FVisualLogEntry, FVLogTimelineSettings>> Timeline;
	uint32* IndexPtr = ObjectIdToLogEntryTimelines.Find(InObjectId);
	if (IndexPtr != nullptr)
	{
		Timeline = LogEntryTimelines[*IndexPtr];
	}
	else
	{
		Timeline = MakeShared<TraceServices::TPointTimeline<FVisualLogEntry, FVLogTimelineSettings>>(Session.GetLinearAllocator());
		ObjectIdToLogEntryTimelines.Add(InObjectId, LogEntryTimelines.Num());
		LogEntryTimelines.Add(Timeline.ToSharedRef());
	}

	// Scan categories before the entry is moved into the timeline.
	for (const FVisualLogLine& Line : Entry.LogLines)
	{
		bool bAlreadyInSet = false;
		CategorySet.Add(Line.Category, &bAlreadyInSet);
		if (!bAlreadyInSet)
		{
			Categories.Add(Line.Category);
		}
	}

	for (const FVisualLogShapeElement& Shape : Entry.ElementsToDraw)
	{
		bool bAlreadyInSet = false;
		CategorySet.Add(Shape.Category, &bAlreadyInSet);
		if (!bAlreadyInSet)
		{
			Categories.Add(Shape.Category);
		}
	}

	Timeline->EmplaceEvent(InTime, MoveTemp(Entry));
}

void FVisualLoggerProvider::AppendVisualLogEntryFromTraceData(uint64 InObjectId, double InTime, double InWorldTime, TArrayView<const uint8> InSerializedEntry)
{
	EditAccessCheck();

	FMemoryReaderView Archive(InSerializedEntry);
	FVisualLogEntry Entry;
	Archive << Entry;
	Entry.TimeStamp = InWorldTime;

	AppendVisualLogEntry(InObjectId, InTime, MoveTemp(Entry));
}

FVLogEntry& FVisualLoggerProvider::AddLogEntry()
{
	EditAccessCheck();

	return LogEntries.AddDefaulted_GetRef();
}

void FVisualLoggerProvider::AddLogEntryChunk(const uint32 ID, const uint32 ChunkNum, const uint16 Size, const TArrayView<const uint8>& ChunkData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_AddLogEntryChunk);
	EditAccessCheck();

	const int32 Index = LogEntries.IndexOfByPredicate([ID](const FVLogEntry& Entry) { return Entry.EntryID == ID; });
	if (Index == INDEX_NONE)
	{
		return;
	}

	FVLogEntry& LogEntry = LogEntries[Index];
	constexpr uint32 ChunkSize = TNumericLimits<uint16>::Max();
	check(LogEntry.Data.Num() == ChunkNum * ChunkSize);

	LogEntry.Data.Append(ChunkData.GetData(), Size);

	if (LogEntry.Size == LogEntry.Data.Num())
	{
		FMemoryReaderView Archive(LogEntry.Data);
		FVisualLogEntry Entry;
		Archive << Entry;
		Entry.TimeStamp = LogEntry.RecordingWorldTime;
		AppendVisualLogEntry(LogEntry.OwnerID, LogEntry.RecordingTime, MoveTemp(Entry));
		LogEntries.RemoveAtSwap(Index);
	}
}

#undef LOCTEXT_NAMESPACE
