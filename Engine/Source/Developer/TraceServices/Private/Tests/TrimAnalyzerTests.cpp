// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Containers/AnsiString.h"
#include "Containers/Map.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

// TraceAnalysis
#include "Trace/Analysis.h"
#include "Trace/Analyzer.h"
#include "Trace/DataStream.h"
#include "Trace/OutDataStream.h"
#include "Trace/TraceWriter.h"

// TraceServices
#include "TraceServices/TraceTrimmer.h"

namespace UE::Insights::Automation
{

FString GetTraceServicesUnitTestBaseName();

////////////////////////////////////////////////////////////////////////////////////////////////////
// Trimming with a start time: on-connect and thread info events
//
// TraceLog emits the thread info events of the existing threads, and other events needed by the rest of the trace
// (ex. string definitions), when the trace connection is opened. These are normal events, written on the pseudo-importants
// thread. The thread info events of the threads created later are normal events, written on their own thread. The trimmer
// must keep all these events, even if they are emitted before the start time (UE-387086).
//
// The test writes a short trace with this layout, with FTraceWriter, trims it from a start time and analyzes the result.
////////////////////////////////////////////////////////////////////////////////////////////////////

namespace TrimAnalyzerTestHelpers
{
	constexpr uint64 StartCycle = 1000;
	constexpr uint64 CycleFrequency = 1000 * 1000;

	constexpr double TrimStartTime = 5.0;

	// Times of the timed events, in seconds. None is at TrimStartTime.
	constexpr double MainThreadEventTimes[] = { 1.0, 2.0, 3.0, 4.0, 6.0, 7.0, 8.0, 9.0 };
	constexpr double WorkerThreadEventTimes[] = { 7.0 };
	constexpr double LateThreadEventTimes[] = { 2.0, 6.0 };

	constexpr const ANSICHAR* MainThreadName = "MainThread";
	constexpr const ANSICHAR* WorkerThreadName = "Worker";
	constexpr const ANSICHAR* WorkerThreadGroupName = "Workers";
	constexpr const ANSICHAR* LateThreadName = "LateThread";

	static uint64 ToCycle(double Time)
	{
		return StartCycle + uint64(Time * double(CycleFrequency));
	}

	static int32 CountTimesAfterTrimStart(TConstArrayView<double> Times)
	{
		int32 Count = 0;
		for (double Time : Times)
		{
			Count += (Time > TrimStartTime) ? 1 : 0;
		}
		return Count;
	}

	struct FWrittenThreads
	{
		uint32 MainThreadId = 0;
		uint32 WorkerThreadId = 0;
		uint32 LateThreadId = 0;
	};

	static bool WriteTrace(const FString& TraceFile, FWrittenThreads& OutThreads, FAutomationTestBase& Test)
	{
		using namespace UE::Trace;

		FFileOutDataStream DataStream;
		if (!DataStream.Open(*TraceFile))
		{
			Test.AddError(FString::Printf(TEXT("Failed to create the trace file \"%s\"."), *TraceFile));
			return false;
		}

		FTraceWriter Writer(DataStream);
		Writer.Begin(ETraceWriterBeginOptions::None);

		// The $Trace events are declared with the same flags and fields as in TraceLog (see Writer.cpp and Trace.cpp).
		const uint32 NewTraceEventId = Writer.DeclareEvent(ANSITEXTVIEW("$Trace"), ANSITEXTVIEW("NewTrace"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("StartCycle"), ETraceWriterFieldType::Uint64)
			.Field(ANSITEXTVIEW("CycleFrequency"), ETraceWriterFieldType::Uint64)
			.Field(ANSITEXTVIEW("Endian"), ETraceWriterFieldType::Uint16)
			.Field(ANSITEXTVIEW("PointerSize"), ETraceWriterFieldType::Uint8)
			.Field(ANSITEXTVIEW("StartDateTime"), ETraceWriterFieldType::Float64)
			.End();

		const uint32 ThreadInfoEventId = Writer.DeclareEvent(ANSITEXTVIEW("$Trace"), ANSITEXTVIEW("ThreadInfo"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("ThreadId"), ETraceWriterFieldType::Uint32)
			.Field(ANSITEXTVIEW("SystemId"), ETraceWriterFieldType::Uint32)
			.Field(ANSITEXTVIEW("SortHint"), ETraceWriterFieldType::Int32)
			.Field(ANSITEXTVIEW("Name"), ETraceWriterFieldType::AnsiString)
			.End();

		const uint32 ThreadGroupBeginEventId = Writer.DeclareEvent(ANSITEXTVIEW("$Trace"), ANSITEXTVIEW("ThreadGroupBegin"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("Name"), ETraceWriterFieldType::AnsiString)
			.End();

		const uint32 ThreadGroupEndEventId = Writer.DeclareEvent(ANSITEXTVIEW("$Trace"), ANSITEXTVIEW("ThreadGroupEnd"), ETraceWriterEventFlags::NoSync)
			.End();

		const uint32 OnConnectEventId = Writer.DeclareEvent(ANSITEXTVIEW("TrimTest"), ANSITEXTVIEW("OnConnect"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("Value"), ETraceWriterFieldType::Uint32)
			.End();

		// The "Cycle" field gives the time of the thread to the trimmer.
		const uint32 TimedEventId = Writer.DeclareEvent(ANSITEXTVIEW("TrimTest"), ANSITEXTVIEW("Timed"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("Cycle"), ETraceWriterFieldType::Uint64)
			.End();

		constexpr bool bShouldWriteThreadInfo = false;
		OutThreads.MainThreadId = Writer.RegisterThread(MainThreadName, 0, 0, bShouldWriteThreadInfo);
		OutThreads.WorkerThreadId = Writer.RegisterThread(WorkerThreadName, 0, 0, bShouldWriteThreadInfo);
		OutThreads.LateThreadId = Writer.RegisterThread(LateThreadName, 0, 0, bShouldWriteThreadInfo);
		Writer.RegisterCustomThread(uint32(ETransportTid::PseudoImportants), ANSITEXTVIEW("OnConnect"), 0, 0, bShouldWriteThreadInfo);

		auto WriteThreadInfoEvent = [&Writer, ThreadInfoEventId](uint32 ThreadId, const ANSICHAR* ThreadName)
		{
			Writer.WriteEvent(ThreadInfoEventId)
				.Field(0, ThreadId)
				.Field(1, uint32(0)) // SystemId
				.Field(2, int32(0)) // SortHint
				.Field(3, FAnsiStringView(ThreadName))
				.End();
		};

		auto WriteTimedEvents = [&Writer, TimedEventId](TConstArrayView<double> Times)
		{
			for (double Time : Times)
			{
				Writer.WriteEvent(TimedEventId)
					.Field(0, ToCycle(Time))
					.End();
			}
		};

		// The new-trace event, written ahead of the other events, on the thread that opens the connection.
		Writer.SetCurrentThread(OutThreads.MainThreadId);
		Writer.WriteEvent(NewTraceEventId)
			.Field(0, StartCycle)
			.Field(1, CycleFrequency)
			.Field(2, uint16(0x524d)) // Endian
			.Field(3, uint8(sizeof(void*))) // PointerSize
			.Field(4, 0.0) // StartDateTime
			.End();

		// The on-connect events (see Writer_CallbackOnConnect): ungrouped threads first, then the thread groups.
		Writer.SetCurrentThread(uint32(ETransportTid::PseudoImportants));
		WriteThreadInfoEvent(OutThreads.MainThreadId, MainThreadName);
		Writer.WriteEvent(ThreadGroupBeginEventId)
			.Field(0, FAnsiStringView(WorkerThreadGroupName))
			.End();
		WriteThreadInfoEvent(OutThreads.WorkerThreadId, WorkerThreadName);
		Writer.WriteEvent(ThreadGroupEndEventId)
			.End();
		Writer.WriteEvent(OnConnectEventId)
			.Field(0, uint32(42))
			.End();

		Writer.SetCurrentThread(OutThreads.MainThreadId);
		WriteTimedEvents(MainThreadEventTimes);

		Writer.SetCurrentThread(OutThreads.WorkerThreadId);
		WriteTimedEvents(WorkerThreadEventTimes);

		// A thread created after the connection, before the trim start time. Its thread info event is on its own thread.
		Writer.SetCurrentThread(OutThreads.LateThreadId);
		WriteThreadInfoEvent(OutThreads.LateThreadId, LateThreadName);
		WriteTimedEvents(LateThreadEventTimes);

		Writer.End();

		bool bSuccess = true;
		for (FString Error = Writer.GetLastError(); !Error.IsEmpty(); Error = Writer.GetLastError())
		{
			Test.AddError(FString::Printf(TEXT("FTraceWriter error for \"%s\": %s"), *TraceFile, *Error));
			bSuccess = false;
		}
		return bSuccess;
	}

	class FTrimmedTraceAnalyzer : public UE::Trace::IAnalyzer
	{
	public:
		virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
		{
			Context.InterfaceBuilder.RouteEvent(RouteId_OnConnect, "TrimTest", "OnConnect");
			Context.InterfaceBuilder.RouteEvent(RouteId_Timed, "TrimTest", "Timed");
		}

		virtual void OnThreadInfo(const FThreadInfo& ThreadInfo) override
		{
			if (const ANSICHAR* Name = ThreadInfo.GetName())
			{
				ThreadNames.Add(ThreadInfo.GetId(), FAnsiString(Name));
				ThreadGroupNames.Add(ThreadInfo.GetId(), FAnsiString(ThreadInfo.GetGroupName()));
			}
		}

		virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override
		{
			if (RouteId == RouteId_OnConnect)
			{
				++NumOnConnectEvents;
			}
			else if (RouteId == RouteId_Timed)
			{
				++NumTimedEvents.FindOrAdd(Context.ThreadInfo.GetId());
			}
			return true;
		}

		TMap<uint32, FAnsiString> ThreadNames;
		TMap<uint32, FAnsiString> ThreadGroupNames;
		int32 NumOnConnectEvents = 0;
		TMap<uint32, int32> NumTimedEvents;

	private:
		enum : uint16
		{
			RouteId_OnConnect,
			RouteId_Timed,
		};
	};
} // namespace TrimAnalyzerTestHelpers

////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrimOnConnectAndThreadInfoEventsTest, GetTraceServicesUnitTestBaseName() + TEXT("Trim.OnConnectAndThreadInfoEvents"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FTrimOnConnectAndThreadInfoEventsTest::RunTest(const FString& Parameters)
{
	using namespace TrimAnalyzerTestHelpers;
	using namespace UE::Trace;

	const FString BasePath = FPaths::Combine(FPaths::AutomationTransientDir(), FString::Printf(TEXT("TrimOnConnectTest_%s"), *FGuid::NewGuid().ToString()));
	const FString TraceFile = BasePath + TEXT(".utrace");
	const FString TrimmedTraceFile = BasePath + TEXT("_trimmed.utrace");
	IFileManager::Get().MakeDirectory(*FPaths::AutomationTransientDir(), true);
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*TraceFile);
		IFileManager::Get().Delete(*TrimmedTraceFile);
	};

	FWrittenThreads Threads;
	if (!WriteTrace(TraceFile, Threads, *this))
	{
		return false;
	}

	{
		FFileDataStream InDataStream;
		FFileOutDataStream OutDataStream;
		if (!InDataStream.Open(*TraceFile) || !OutDataStream.Open(*TrimmedTraceFile))
		{
			AddError(FString::Printf(TEXT("Failed to open the trace files for trimming (\"%s\", \"%s\")."), *TraceFile, *TrimmedTraceFile));
			return false;
		}

		TraceServices::FTrimParameters TrimParams;
		TrimParams.StartTime = TrimStartTime;
		const int32 NumErrors = TraceServices::Trim(TrimParams, InDataStream, OutDataStream);
		TestEqual(TEXT("Number of trimmer errors"), NumErrors, 0);
	}

	FFileDataStream DataStream;
	if (!DataStream.Open(*TrimmedTraceFile))
	{
		AddError(FString::Printf(TEXT("Failed to open the trimmed trace file \"%s\"."), *TrimmedTraceFile));
		return false;
	}

	FTrimmedTraceAnalyzer Analyzer;
	FAnalysisContext Context;
	Context.AddAnalyzer(Analyzer);
	Context.Process(DataStream).Wait();

	auto TestThread = [this, &Analyzer](uint32 ThreadId, const ANSICHAR* ExpectedName, const ANSICHAR* ExpectedGroupName)
	{
		const FAnsiString* Name = Analyzer.ThreadNames.Find(ThreadId);
		const FAnsiString* GroupName = Analyzer.ThreadGroupNames.Find(ThreadId);
		if (TestNotNull(FString::Printf(TEXT("Thread %u has a name"), ThreadId), Name))
		{
			TestEqual(FString::Printf(TEXT("Name of thread %u"), ThreadId), FString(*Name), FString(ExpectedName));
			TestEqual(FString::Printf(TEXT("Group name of thread %u"), ThreadId), FString(*GroupName), FString(ExpectedGroupName));
		}
	};

	// The thread info events emitted on connection (incl. the thread group) and by a thread created before the start time.
	TestThread(Threads.MainThreadId, MainThreadName, "");
	TestThread(Threads.WorkerThreadId, WorkerThreadName, WorkerThreadGroupName);
	TestThread(Threads.LateThreadId, LateThreadName, "");

	// The other events emitted on connection.
	TestEqual(TEXT("Number of on-connect events"), Analyzer.NumOnConnectEvents, 1);

	// The timed events are still filtered by time.
	TestEqual(TEXT("Number of timed events on the main thread"), Analyzer.NumTimedEvents.FindRef(Threads.MainThreadId), CountTimesAfterTrimStart(MainThreadEventTimes));
	TestEqual(TEXT("Number of timed events on the worker thread"), Analyzer.NumTimedEvents.FindRef(Threads.WorkerThreadId), CountTimesAfterTrimStart(WorkerThreadEventTimes));
	TestEqual(TEXT("Number of timed events on the late thread"), Analyzer.NumTimedEvents.FindRef(Threads.LateThreadId), CountTimesAfterTrimStart(LateThreadEventTimes));

	return !HasAnyErrors();
}

} // namespace UE::Insights::Automation
