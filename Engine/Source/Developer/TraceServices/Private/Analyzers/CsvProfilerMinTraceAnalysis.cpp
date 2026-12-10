// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CsvProfilerMinTraceAnalysis.h"

#include "HAL/LowLevelMemTracker.h"

// TraceServices
#include "Common/ProviderLock.h"
#include "Common/Utils.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/Definitions.h"
#include "TraceServices/Model/Strings.h"
#include "TraceServices/Model/Threads.h"
#include "TraceServices/Model/TimingProfiler.h"

namespace TraceServices
{

////////////////////////////////////////////////////////////////////////////////////////////////////

FCsvProfilerMinTraceAnalyzer::FCsvProfilerMinTraceAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider)
	: Session(InSession)
	, EditableTimingProfilerProvider(InEditableTimingProfilerProvider)
	, EditableThreadProvider(InEditableThreadProvider)
{
	DefinitionProvider = ReadDefinitionProvider(Session);
}

////////////////////////////////////////////////////////////////////////////////////////////////////

FCsvProfilerMinTraceAnalyzer::~FCsvProfilerMinTraceAnalyzer()
{
	for (const auto& KV : ThreadsMap)
	{
		delete KV.Value;
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvProfilerMinTraceAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	auto& Builder = Context.InterfaceBuilder;

	Builder.RouteEvent(RouteId_BeginCapture,        "CsvProfilerMin", "BeginCapture");
	Builder.RouteEvent(RouteId_EndCapture,          "CsvProfilerMin", "EndCapture");
	Builder.RouteEvent(RouteId_BeginFrame,          "CsvProfilerMin", "BeginFrame");
	Builder.RouteEvent(RouteId_EndFrame,            "CsvProfilerMin", "EndFrame");
	Builder.RouteEvent(RouteId_RegisterCategory,    "CsvProfilerMin", "RegisterCategory");
	Builder.RouteEvent(RouteId_BeginScope,          "CsvProfilerMin", "BeginScope");
	Builder.RouteEvent(RouteId_BeginScopeFName,     "CsvProfilerMin", "BeginScopeFName");
	Builder.RouteEvent(RouteId_EndScope,            "CsvProfilerMin", "EndScope");
	Builder.RouteEvent(RouteId_EndScopeFName,       "CsvProfilerMin", "EndScopeFName");
	Builder.RouteEvent(RouteId_BeginExclusiveScope, "CsvProfilerMin", "BeginExclusiveScope");
	Builder.RouteEvent(RouteId_EndExclusiveScope,   "CsvProfilerMin", "EndExclusiveScope");
	Builder.RouteEvent(RouteId_CounterInt32,        "CsvProfilerMin", "CounterInt32");
	Builder.RouteEvent(RouteId_CounterInt32FName,   "CsvProfilerMin", "CounterInt32FName");
	Builder.RouteEvent(RouteId_CounterFloat,        "CsvProfilerMin", "CounterFloat");
	Builder.RouteEvent(RouteId_CounterFloatFName,   "CsvProfilerMin", "CounterFloatFName");
	Builder.RouteEvent(RouteId_Event,               "CsvProfilerMin", "Event");
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvProfilerMinTraceAnalyzer::OnAnalysisEnd()
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FCsvProfilerMinTraceAnalyzer::TryReadString(const UE::Trace::IAnalyzer::FEventData& EventData, const ANSICHAR* FieldName, const TCHAR*& OutString) const
{
	if (DefinitionProvider)
	{
		const int32 FieldIndex = EventData.GetTypeInfo().GetFieldIndex(FieldName);
		if (FieldIndex >= 0)
		{
			UE::Trace::FEventRef32 StringRef = EventData.GetReferenceValue<uint32>(FieldIndex);

			FProviderReadScopeLock DefinitionProviderReadLock(*DefinitionProvider);
			const FStringDefinition* StringDef = DefinitionProvider->Get<FStringDefinition>(StringRef);
			if (StringDef)
			{
				OutString = StringDef->Display;
				return true;
			}
		}
	}
	return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FCsvProfilerMinTraceAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	LLM_SCOPE_BYNAME(TEXT("Insights/FCsvProfilerMinTraceAnalyzer"));

	const auto& EventData = Context.EventData;

	switch (RouteId)
	{

	case RouteId_BeginCapture:
	{
		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);

		FString Filename;
		EventData.GetString("Filename", Filename);

		UE_LOGF(LogTraceServices, Verbose, "[CSV] BeginCapture Time=%f, Filename=\"%ls\"", Time, *Filename);

		// Close open scopes, for each thread (timeline).
		// Uses time=0.0 to force the close events to have the timestamp of the last added timing event.
		// Error messages may be emitted.
		CloseOpenScopes(0.0);

		break;
	}

	case RouteId_EndCapture:
	{
		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);

		UE_LOGF(LogTraceServices, Verbose, "[CSV] EndCapture Time=%f", Time);

		// Close open scopes, for each thread (timeline).
		CloseOpenScopes(Time);

		break;
	}

	case RouteId_BeginFrame:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 FrameType = EventData.GetValue<int32>("FrameType");
		int32 FrameNumber = EventData.GetValue<int32>("FrameNumber");

		const char* FrameName = (FrameType == 0) ? "CsvGameFrame" : (FrameType == 1) ? "CsvRenderingFrame" : "CsvUnknownFrame";

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u BeginFrame Time=%f, FrameType=%d (%s), FrameNumber=%d",
			ThreadId, Time, FrameType, FrameName, FrameNumber);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(FString(FrameName));
		BeginScope(Thread, Time, TimerId);

		//FAnalysisSessionEditScope _(Session);
		//TODO: FFrameProvider& FrameProvider;

		break;
	}

	case RouteId_EndFrame:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 FrameType = EventData.GetValue<int32>("FrameType");
		int32 FrameNumber = EventData.GetValue<int32>("FrameNumber");

		const char* FrameName = (FrameType == 0) ? "CsvGameFrame" : (FrameType == 1) ? "CsvRenderingFrame" : "CsvUnknownFrame";

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u EndFrame Time=%f, FrameType=%d (%s), FrameNumber=%d",
			ThreadId, Time, FrameType, FrameName, FrameNumber);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(FString(FrameName));
		EndScope(Thread, Time, TimerId);

		//FAnalysisSessionEditScope _(Session);
		//TODO: FFrameProvider& FrameProvider;

		break;
	}

	case RouteId_RegisterCategory:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		int32 CategoryIndex = EventData.GetValue<int32>("Index");

		FString CategoryName;
		EventData.GetString("Name", CategoryName);

		UE_LOGF(LogTraceServices, Log, "[CSV] Tid=%u RegisterCategory Index=%d, Name=\"%ls\"", ThreadId, CategoryIndex, *CategoryName);

		FAnalysisSessionEditScope _(Session);
		const TCHAR* PersistentName = Session.StoreString(CategoryName);

		CategoriesMap.Add(CategoryIndex, PersistentName);
		break;
	}

	case RouteId_BeginScope:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");
		FString ScopeName;
		EventData.GetString("Name", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u BeginScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex , *ScopeName);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(ScopeName);
		BeginScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_BeginScopeFName:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");

		const TCHAR* ScopeName = TEXT("<CsvScopeFName>");
		TryReadString(EventData, "NameRef", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u BeginScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex, ScopeName);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(FString(ScopeName));
		BeginScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_EndScope:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");
		FString ScopeName;
		EventData.GetString("Name", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u EndScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex, *ScopeName);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(ScopeName);
		EndScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_EndScopeFName:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");

		const TCHAR* ScopeName = TEXT("<CsvScopeFName>");
		TryReadString(EventData, "NameRef", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u EndScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex, ScopeName);

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(FString(ScopeName));
		EndScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_BeginExclusiveScope:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");
		FString ScopeName;
		EventData.GetString("Name", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u BeginExclusiveScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex, *ScopeName);
		//ScopeName += TEXT("_EX");

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(ScopeName);
		BeginScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_EndExclusiveScope:
	{
		const uint32 ThreadId = Context.ThreadInfo.GetId();

		const uint64 Cycles = EventData.GetValue<uint64>("Cycles");
		const double Time = Context.EventTime.AsSeconds(Cycles);
		int32 CategoryIndex = EventData.GetValue<int32>("Index");
		FString ScopeName;
		EventData.GetString("Name", ScopeName);

		UE_LOGF(LogTraceServices, VeryVerbose, "[CSV] Tid=%u EndExclusiveScope Time=%f, CategoryIndex=%d, Name=\"%ls\"", ThreadId, Time, CategoryIndex, *ScopeName);
		//ScopeName += TEXT("_EX");

		FThread& Thread = GetOrAddThread(ThreadId);
		const uint32 TimerId = GetOrAddTimerId(ScopeName);
		EndScope(Thread, Time, TimerId);
		break;
	}

	case RouteId_CounterInt32:
	{
		//TODO: add/update counter
		break;
	}

	case RouteId_CounterInt32FName:
	{
		//TODO: add/update counter
		break;
	}

	case RouteId_CounterFloat:
	{
		//TODO: add/update counter
		break;
	}

	case RouteId_CounterFloatFName:
	{
		//TODO: add/update counter
		break;
	}

	case RouteId_Event:
	{
		//TODO: add bookmark
		break;
	}

	//////////////////////////////////////////////////

	} // switch (RouteId)

	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

uint32 FCsvProfilerMinTraceAnalyzer::GetOrAddTimerId(const FString& Name)
{
	const uint32* FoundTimerId = TimerNameToIdMap.Find(Name);
	if (FoundTimerId)
	{
		return *FoundTimerId;
	}
	else
	{
		uint32 TimerId;
		{
			FAnalysisSessionEditScope _(Session);
			TimerId = EditableTimingProfilerProvider.AddCpuTimer(Name, nullptr, 0);
		}

		const TCHAR* TimerName = TEXT("<undefined>");
		{
			FAnalysisSessionReadScope _(Session);
			const ITimingProfilerProvider* TimingProfilerProvider = EditableTimingProfilerProvider.GetReadProvider();
			if (TimingProfilerProvider)
			{
				const ITimingProfilerTimerReader& TimerReader = TimingProfilerProvider->GetTimerReader();
				const FTimingProfilerTimer* Timer = TimerReader.GetTimer(TimerId);
				if (Timer)
				{
					TimerName = Timer->Name;
				}
			}
		}

		TimerNameToIdMap.Add(FString(Name), TimerId);
		TimerIdToNameMap.Add(TimerId, TimerName);
		return TimerId;
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

const TCHAR* FCsvProfilerMinTraceAnalyzer::GetTimerName(uint32 TimerId) const
{
	const TCHAR* const* TimerNamePtr = TimerIdToNameMap.Find(TimerId);
	return TimerNamePtr ? *TimerNamePtr : TEXT("<unknown>");
}

////////////////////////////////////////////////////////////////////////////////////////////////////

FCsvProfilerMinTraceAnalyzer::FThread& FCsvProfilerMinTraceAnalyzer::GetOrAddThread(uint32 ThreadId)
{
	// It is not safe to merge the batched CPU Profiler events with CSV Profiler scope events.
	// A crash (check) may occur when events are added to the monotonic timeline!
	// We change the thread id, so events are added on a separate timeline (track) and
	// will not collide with CPU profiler events anymore.
	const uint32 CsvThreadId = ThreadId | 0xF0000000;

	FThread* Thread = ThreadsMap.FindRef(CsvThreadId);
	if (!Thread)
	{
		Thread = new FThread();
		Thread->Id = CsvThreadId;
		ThreadsMap.Add(CsvThreadId, Thread);

		// Register new thread with the Thread provider.
		FAnalysisSessionEditScope _(Session);
		FString ThreadName = "<UnknownThread>";
		uint32 ThreadSystemId = 0;
		int32 ThreadSortHint = INT_MAX;
		EThreadPriority ThreadPriority = TPri_Num; // unknown priority
		const IThreadProvider* ThreadProvider = EditableThreadProvider.GetReadProvider();
		if (ThreadProvider)
		{
			ThreadName = ThreadProvider->GetThreadName(ThreadId);
			ThreadSystemId = ThreadProvider->GetThreadSystemId(ThreadId);
			ThreadSortHint = ThreadProvider->GetThreadSortHint(ThreadId);
			ThreadPriority = ThreadProvider->GetThreadPriority(ThreadId);
		}
		else if (ThreadId == 2)
		{
			ThreadName = "GameThread";
			ThreadSystemId = 0;
			ThreadSortHint = -1;
			ThreadPriority = TPri_Num;
		}
		ThreadName += " (*)";
		EditableThreadProvider.AddThread(CsvThreadId, *ThreadName, ThreadPriority);
		EditableThreadProvider.SetThreadSystemId(CsvThreadId, ThreadSystemId);
		EditableThreadProvider.SetThreadSortHint(CsvThreadId, ThreadSortHint);
	}
	return *Thread;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvProfilerMinTraceAnalyzer::BeginScope(FThread& Thread, double BeginScopeTime, uint32 BeginScopeTimerId)
{
	Thread.ScopeStack.Push({ BeginScopeTime, BeginScopeTimerId });

	FAnalysisSessionEditScope _(Session);
	IEditableTimeline<FTimingProfilerEvent>& Timeline = EditableTimingProfilerProvider.GetCpuThreadEditableTimeline(Thread.Id);
	FTimingProfilerEvent Event;
	Event.TimerIndex = BeginScopeTimerId;
	const double LastTimestamp = Timeline.GetLastTimestamp();
	if (BeginScopeTime < LastTimestamp)
	{
		//BeginScopeTimerId = TimingProfilerProvider.GetOriginalTimerIdFromMetadata(BeginScopeTimerId);
		UE_LOGF(LogTraceServices, Error, "[CSV] Tid=%u BEGIN %u \"%ls\" : Time %f < %f !!!",
			Thread.Id,
			BeginScopeTimerId, GetTimerName(BeginScopeTimerId),
			BeginScopeTime, LastTimestamp);
		BeginScopeTime = LastTimestamp;
	}
	Timeline.AppendBeginEvent(BeginScopeTime, Event);
	Session.UpdateDurationSeconds(BeginScopeTime);
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvProfilerMinTraceAnalyzer::EndScope(FThread& Thread, double EndScopeTime, uint32 EndScopeTimerId)
{
	if (Thread.ScopeStack.IsEmpty())
	{
		UE_LOGF(LogTraceServices, Error, "[CSV] Tid=%u END %u \"%ls\" : Scope stack is empty!",
			Thread.Id,
			EndScopeTimerId, GetTimerName(EndScopeTimerId));
		return;
	}

	FOpenScope BeginScope = Thread.ScopeStack.Pop(EAllowShrinking::No);
	uint32 BeginScopeTimerId = BeginScope.TimerId;
	//{
	//	FAnalysisSessionReadScope _(Session);
	//	BeginScopeTimerId = TimingProfilerProvider.GetOriginalTimerIdFromMetadata(BeginScopeTimerId);
	//}
	if (BeginScopeTimerId != EndScopeTimerId)
	{
		UE_LOGF(LogTraceServices, Error, "[CSV] Tid=%u END %u \"%ls\" (%f) != BEGIN %u \"%ls\" (%f) !!!",
			Thread.Id,
			EndScopeTimerId, GetTimerName(EndScopeTimerId), EndScopeTime,
			BeginScopeTimerId, GetTimerName(BeginScopeTimerId), BeginScope.Time);
	}
	if (BeginScope.Time > EndScopeTime)
	{
		UE_LOGF(LogTraceServices, Error, "[CSV] Tid=%u END %u \"%ls\" (%f) < BEGIN %u \"%ls\" (%f) !!!",
			Thread.Id,
			EndScopeTimerId, GetTimerName(EndScopeTimerId), EndScopeTime,
			BeginScopeTimerId, GetTimerName(BeginScopeTimerId), BeginScope.Time);
	}

	FAnalysisSessionEditScope _(Session);
	IEditableTimeline<FTimingProfilerEvent>& Timeline = EditableTimingProfilerProvider.GetCpuThreadEditableTimeline(Thread.Id);
	const double LastTimestamp = Timeline.GetLastTimestamp();
	if (EndScopeTime < LastTimestamp)
	{
		UE_LOGF(LogTraceServices, Error, "[CSV] Tid=%u END %u \"%ls\" : Time %f < %f !!!",
			Thread.Id,
			EndScopeTimerId, GetTimerName(EndScopeTimerId),
			EndScopeTime, LastTimestamp);
		EndScopeTime = LastTimestamp;
	}
	Timeline.AppendEndEvent(EndScopeTime);
	Session.UpdateDurationSeconds(EndScopeTime);
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FCsvProfilerMinTraceAnalyzer::CloseOpenScopes(double Time)
{
	for (const auto& KV : ThreadsMap)
	{
		FThread& Thread = *KV.Value;
		TArray<uint32> ScopesToClose;
		for (FOpenScope& OpenScope : Thread.ScopeStack)
		{
			ScopesToClose.Add(OpenScope.TimerId);
		}
		for (int32 Index = ScopesToClose.Num() - 1; Index >= 0; --Index)
		{
			EndScope(Thread, Time, ScopesToClose[Index]);
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace TraceServices
