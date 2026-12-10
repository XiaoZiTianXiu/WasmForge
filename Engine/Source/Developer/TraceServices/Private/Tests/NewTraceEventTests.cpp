// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"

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
// $Trace.NewTrace as a normal event
//
// TraceLog emits $Trace.NewTrace as a normal NoSync event (not important), on the thread that opens the connection, ahead
// of all other events. The analysis dispatches the important events before the events of the other threads, but it must
// dispatch the new-trace event first, as it provides the trace's timing. Otherwise, the important events have no time
// and the trimmer fails (UE-387086).
//
// The tests below write a short trace with this layout in memory, with FTraceWriter. Unless specified otherwise, the
// whole trace is analyzed in a single chunk of data, so the new-trace event and the important events are dispatched in
// the same pass.
//
// If the new-trace event is a Sync event, it has a serial and it must be dispatched in serial order, like the other
// events of its thread.
////////////////////////////////////////////////////////////////////////////////////////////////////

namespace NewTraceEventTestHelpers
{
	constexpr uint64 StartCycle = 1000;
	constexpr uint64 CycleFrequency = 1000 * 1000;
	constexpr uint32 NumImportantEvents = 4;
	constexpr uint32 NumWrittenSyncEvents = 3;

	// Time of an important event, in seconds.
	static double GetImportantEventTime(uint32 Index)
	{
		return double(Index + 1);
	}

	class FMemoryOutDataStream : public UE::Trace::IOutDataStream
	{
	public:
		virtual int32 Write(void* InData, uint32 Size) override
		{
			Data.Append((const uint8*)InData, Size);
			return int32(Size);
		}

		TArray<uint8> Data;
	};

	// Reads the data in chunks. A read stops at the end of the current chunk.
	class FChunkedMemoryInDataStream : public UE::Trace::IInDataStream
	{
	public:
		FChunkedMemoryInDataStream(TConstArrayView<uint8> InData, TConstArrayView<int32> InChunkEnds)
			: Data(InData)
			, ChunkEnds(InChunkEnds)
		{
		}

		virtual int32 Read(void* OutData, uint32 Size) override
		{
			int32 ChunkEnd = Data.Num();
			for (int32 End : ChunkEnds)
			{
				if (End > Offset)
				{
					ChunkEnd = FMath::Min(End, ChunkEnd);
					break;
				}
			}

			const int32 ReadSize = FMath::Min(int32(Size), ChunkEnd - Offset);
			FMemory::Memcpy(OutData, Data.GetData() + Offset, ReadSize);
			Offset += ReadSize;
			return ReadSize;
		}

	private:
		TConstArrayView<uint8> Data;
		TConstArrayView<int32> ChunkEnds; // sorted
		int32 Offset = 0;
	};

	struct FTraceLayout
	{
		UE::Trace::ETraceWriterEventFlags NewTraceFlags = UE::Trace::ETraceWriterEventFlags::NoSync;
		bool bEventBeforeNewTrace = false; // a NoSync event before the new-trace event, on the same thread
		bool bImportantEventsBeforeNewTrace = false; // the important events are written before the new-trace event
		bool bSyncEventsBeforeNewTrace = false; // the Sync events are written before the new-trace event, on another thread
		bool bWriteNewTrace = true; // false: the new-trace event is declared, but not written
		bool bWriteSyncEvents = true;
	};

	// The new-trace event is followed by Sync events on the same thread, then by important events.
	// OutNewTraceEventOffset receives the offset of the packet with the new-trace event. FTraceWriter writes it after the
	// packet with the event descriptions (or with the events written before it).
	static bool WriteNewTraceAsNormalEventTrace(FMemoryOutDataStream& DataStream, const FTraceLayout& Layout, FAutomationTestBase& Test, int32* OutNewTraceEventOffset = nullptr)
	{
		using namespace UE::Trace;

		FTraceWriter Writer(DataStream);
		Writer.Begin(ETraceWriterBeginOptions::None);

		// Same fields as the $Trace.NewTrace event emitted by TraceLog (see Writer_SessionPrologue), but not important.
		const uint32 NewTraceEventId = Writer.DeclareEvent(ANSITEXTVIEW("$Trace"), ANSITEXTVIEW("NewTrace"), Layout.NewTraceFlags)
			.Field(ANSITEXTVIEW("StartCycle"), ETraceWriterFieldType::Uint64)
			.Field(ANSITEXTVIEW("CycleFrequency"), ETraceWriterFieldType::Uint64)
			.Field(ANSITEXTVIEW("Endian"), ETraceWriterFieldType::Uint16)
			.Field(ANSITEXTVIEW("PointerSize"), ETraceWriterFieldType::Uint8)
			.Field(ANSITEXTVIEW("StartDateTime"), ETraceWriterFieldType::Float64)
			.End();

		const uint32 ImportantEventId = Writer.DeclareEvent(ANSITEXTVIEW("NewTraceTest"), ANSITEXTVIEW("Important"), ETraceWriterEventFlags::ImportantNoSync)
			.Field(ANSITEXTVIEW("Cycle"), ETraceWriterFieldType::Uint64)
			.End();

		const uint32 SyncEventId = Writer.DeclareEvent(ANSITEXTVIEW("NewTraceTest"), ANSITEXTVIEW("Sync"), ETraceWriterEventFlags::None)
			.Field(ANSITEXTVIEW("Value"), ETraceWriterFieldType::Uint32)
			.End();

		const uint32 BeforeEventId = Writer.DeclareEvent(ANSITEXTVIEW("NewTraceTest"), ANSITEXTVIEW("Before"), ETraceWriterEventFlags::NoSync)
			.Field(ANSITEXTVIEW("Value"), ETraceWriterFieldType::Uint32)
			.End();

		auto WriteImportantEvents = [&Writer, ImportantEventId]()
		{
			Writer.SetCurrentThreadImportants();
			for (uint32 Index = 0; Index < NumImportantEvents; ++Index)
			{
				Writer.WriteEvent(ImportantEventId)
					.Field(0, StartCycle + uint64(GetImportantEventTime(Index) * double(CycleFrequency)))
					.End();
			}
		};

		auto WriteSyncEvents = [&Writer, &Layout, SyncEventId]()
		{
			if (Layout.bWriteSyncEvents)
			{
				for (uint32 Index = 0; Index < NumWrittenSyncEvents; ++Index)
				{
					Writer.WriteEvent(SyncEventId)
						.Field(0, Index)
						.End();
				}
			}
		};

		const uint32 ThreadId = Writer.RegisterThread(ANSITEXTVIEW("MainThread"), 0, 0, false);

		// Changing the current thread writes the packet with the event descriptions (or with the events written before
		// the new-trace event).
		if (Layout.bImportantEventsBeforeNewTrace)
		{
			WriteImportantEvents();
		}
		if (Layout.bSyncEventsBeforeNewTrace)
		{
			Writer.SetCurrentThread(Writer.RegisterThread(ANSITEXTVIEW("OtherThread"), 0, 0, false));
			WriteSyncEvents();
		}
		Writer.SetCurrentThread(ThreadId);
		if (OutNewTraceEventOffset)
		{
			*OutNewTraceEventOffset = DataStream.Data.Num();
		}

		if (Layout.bEventBeforeNewTrace)
		{
			Writer.WriteEvent(BeforeEventId)
				.Field(0, uint32(0))
				.End();
		}

		if (Layout.bWriteNewTrace)
		{
			Writer.WriteEvent(NewTraceEventId)
				.Field(0, StartCycle)
				.Field(1, CycleFrequency)
				.Field(2, uint16(0x524d)) // Endian
				.Field(3, uint8(sizeof(void*))) // PointerSize
				.Field(4, 0.0) // StartDateTime
				.End();
		}

		if (!Layout.bSyncEventsBeforeNewTrace)
		{
			WriteSyncEvents();
		}

		if (!Layout.bImportantEventsBeforeNewTrace)
		{
			WriteImportantEvents();
		}

		Writer.End();

		bool bSuccess = true;
		for (FString Error = Writer.GetLastError(); !Error.IsEmpty(); Error = Writer.GetLastError())
		{
			Test.AddError(FString::Printf(TEXT("FTraceWriter error: %s"), *Error));
			bSuccess = false;
		}
		return bSuccess;
	}

	// Records the order of the new-trace event, the time of the important events and the number of Sync events.
	class FNewTraceOrderAnalyzer : public UE::Trace::IAnalyzer
	{
	public:
		virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
		{
			Context.InterfaceBuilder.RouteEvent(RouteId_NewTrace, "$Trace", "NewTrace");
			Context.InterfaceBuilder.RouteEvent(RouteId_Important, "NewTraceTest", "Important");
			Context.InterfaceBuilder.RouteEvent(RouteId_Sync, "NewTraceTest", "Sync");
		}

		virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override
		{
			if (RouteId == RouteId_NewTrace)
			{
				if (NewTraceEventIndex < 0)
				{
					NewTraceEventIndex = NumEvents;
				}
				++NumNewTraceEvents;
			}
			else if (RouteId == RouteId_Important)
			{
				ImportantEventTimes.Add(Context.EventTime.AsSeconds(Context.EventData.GetValue<uint64>("Cycle")));
			}
			else if (RouteId == RouteId_Sync)
			{
				++NumSyncEvents;
			}
			++NumEvents;
			return true;
		}

		int32 NumEvents = 0;
		int32 NumNewTraceEvents = 0;
		int32 NewTraceEventIndex = -1;
		TArray<double> ImportantEventTimes;
		int32 NumSyncEvents = 0;
		TArray<FString> Warnings; // the warning messages of the analysis
		TArray<FString> Errors; // the error messages of the analysis

	private:
		enum : uint16
		{
			RouteId_NewTrace,
			RouteId_Important,
			RouteId_Sync,
		};
	};

	static void AnalyzeTrace(TConstArrayView<uint8> TraceData, FNewTraceOrderAnalyzer& Analyzer, TConstArrayView<int32> ChunkEnds = {})
	{
		using namespace UE::Trace;

		FChunkedMemoryInDataStream DataStream(TraceData, ChunkEnds);
		FAnalysisContext Context;
		Context.AddAnalyzer(Analyzer);
		Context.SetMessageDelegate(FMessageDelegate::CreateLambda([&Analyzer](EAnalysisMessageSeverity Severity, FStringView Message)
		{
			if (Severity == EAnalysisMessageSeverity::Warning)
			{
				Analyzer.Warnings.Emplace(Message);
			}
			else if (Severity == EAnalysisMessageSeverity::Error)
			{
				Analyzer.Errors.Emplace(Message);
			}
		}));
		Context.Process(DataStream).Wait();
	}

	static void ValidateNewTraceOrder(const FNewTraceOrderAnalyzer& Analyzer, const TCHAR* Name, FAutomationTestBase& Test)
	{
		Test.TestEqual(FString::Printf(TEXT("%s: Number of analysis warnings"), Name), Analyzer.Warnings.Num(), 0);
		Test.TestEqual(FString::Printf(TEXT("%s: Number of analysis errors"), Name), Analyzer.Errors.Num(), 0);
		Test.TestEqual(FString::Printf(TEXT("%s: Number of $Trace.NewTrace events"), Name), Analyzer.NumNewTraceEvents, 1);
		Test.TestEqual(FString::Printf(TEXT("%s: Number of Sync events"), Name), Analyzer.NumSyncEvents, int32(NumWrittenSyncEvents));
		Test.TestEqual(FString::Printf(TEXT("%s: $Trace.NewTrace is the first dispatched event"), Name), Analyzer.NewTraceEventIndex, 0);
		if (Test.TestEqual(FString::Printf(TEXT("%s: Number of important events"), Name), Analyzer.ImportantEventTimes.Num(), int32(NumImportantEvents)))
		{
			for (uint32 Index = 0; Index < NumImportantEvents; ++Index)
			{
				Test.TestEqual(FString::Printf(TEXT("%s: Time of important event %u"), Name, Index), Analyzer.ImportantEventTimes[Index], GetImportantEventTime(Index), 1.0e-9);
			}
		}
	}
} // namespace NewTraceEventTestHelpers

////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceAsNormalEventAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.AnalysisOrder"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceAsNormalEventAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	FMemoryOutDataStream TraceData;
	if (WriteNewTraceAsNormalEventTrace(TraceData, FTraceLayout(), *this))
	{
		FNewTraceOrderAnalyzer Analyzer;
		AnalyzeTrace(TraceData.Data, Analyzer);
		ValidateNewTraceOrder(Analyzer, TEXT("Trace"), *this);
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// The packet with the event descriptions and the packet with the new-trace event are analyzed in different chunks of
// data. This can happen while a trace is analyzed as it is written, if the descriptions are written first (ex. by
// FTraceWriter; TraceLog writes the new-trace event first). The new-trace event must still be dispatched before the
// important events from the same chunk.
////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceAsNormalEventChunkedAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.ChunkedAnalysisOrder"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceAsNormalEventChunkedAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	FMemoryOutDataStream TraceData;
	int32 NewTraceEventOffset = 0;
	if (WriteNewTraceAsNormalEventTrace(TraceData, FTraceLayout(), *this, &NewTraceEventOffset))
	{
		const int32 ChunkEnds[] = { NewTraceEventOffset };
		FNewTraceOrderAnalyzer Analyzer;
		AnalyzeTrace(TraceData.Data, Analyzer, ChunkEnds);
		ValidateNewTraceOrder(Analyzer, TEXT("Trace analyzed in two chunks"), *this);
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// The important events and/or the events of another thread are written before the new-trace event (TraceLog writes them
// after it). If they are analyzed in an earlier chunk of data, they wait for the new-trace event, as it is the first event
// of its thread.
////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceAfterOtherEventsAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.AfterOtherEvents"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceAfterOtherEventsAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	struct FTestCase
	{
		const TCHAR* Name;
		bool bImportantEventsBeforeNewTrace;
		bool bSyncEventsBeforeNewTrace;
	};
	const FTestCase TestCases[] =
	{
		{ TEXT("Important events before"), true, false },
		{ TEXT("Other thread events before"), false, true },
		{ TEXT("Important and other thread events before"), true, true },
	};

	for (const FTestCase& TestCase : TestCases)
	{
		FTraceLayout Layout;
		Layout.bImportantEventsBeforeNewTrace = TestCase.bImportantEventsBeforeNewTrace;
		Layout.bSyncEventsBeforeNewTrace = TestCase.bSyncEventsBeforeNewTrace;

		FMemoryOutDataStream TraceData;
		int32 NewTraceEventOffset = 0;
		if (!WriteNewTraceAsNormalEventTrace(TraceData, Layout, *this, &NewTraceEventOffset))
		{
			continue;
		}

		{
			FNewTraceOrderAnalyzer Analyzer;
			AnalyzeTrace(TraceData.Data, Analyzer);
			ValidateNewTraceOrder(Analyzer, *FString::Printf(TEXT("%s, one chunk"), TestCase.Name), *this);
		}
		{
			const int32 ChunkEnds[] = { NewTraceEventOffset };
			FNewTraceOrderAnalyzer Analyzer;
			AnalyzeTrace(TraceData.Data, Analyzer, ChunkEnds);
			ValidateNewTraceOrder(Analyzer, *FString::Printf(TEXT("%s, two chunks"), TestCase.Name), *this);
		}
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// The new-trace event type is declared, but the event is not written. No event is dispatched and the analysis reports an
// error.
////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceNotWrittenAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.NotWritten"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceNotWrittenAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	for (const bool bWriteSyncEvents : { true, false })
	{
		const TCHAR* Name = bWriteSyncEvents ? TEXT("With Sync events") : TEXT("Without thread events");

		FTraceLayout Layout;
		Layout.bWriteNewTrace = false;
		Layout.bWriteSyncEvents = bWriteSyncEvents;

		FMemoryOutDataStream TraceData;
		if (!WriteNewTraceAsNormalEventTrace(TraceData, Layout, *this))
		{
			continue;
		}

		FNewTraceOrderAnalyzer Analyzer;
		AnalyzeTrace(TraceData.Data, Analyzer);

		TestEqual(FString::Printf(TEXT("%s: Number of dispatched events"), Name), Analyzer.NumEvents, 0);
		if (TestEqual(FString::Printf(TEXT("%s: Number of analysis errors"), Name), Analyzer.Errors.Num(), 1))
		{
			TestTrue(FString::Printf(TEXT("%s: The error is about $Trace.NewTrace"), Name), Analyzer.Errors[0].Contains(TEXT("$Trace.NewTrace")));
		}

		// The events are left in the transport buffers, which the analysis reports as a warning.
		TestEqual(FString::Printf(TEXT("%s: Number of analysis warnings"), Name), Analyzer.Warnings.Num(), 1);
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// A Sync new-trace event is not dispatched ahead of the important events. Taking it out of its thread stream would leave
// a gap in the serials and, without SYNC packets, the other Sync events would not be dispatched.
////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceAsSyncEventAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.SyncAnalysis"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceAsSyncEventAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	FTraceLayout Layout;
	Layout.NewTraceFlags = UE::Trace::ETraceWriterEventFlags::None;

	FMemoryOutDataStream TraceData;
	if (WriteNewTraceAsNormalEventTrace(TraceData, Layout, *this))
	{
		FNewTraceOrderAnalyzer Analyzer;
		AnalyzeTrace(TraceData.Data, Analyzer);

		// All events are dispatched. The important events are dispatched first, so there is no check for the order of
		// the new-trace event or for the time of the important events.
		TestEqual(TEXT("Number of $Trace.NewTrace events"), Analyzer.NumNewTraceEvents, 1);
		TestEqual(TEXT("Number of Sync events"), Analyzer.NumSyncEvents, int32(NumWrittenSyncEvents));
		TestEqual(TEXT("Number of important events"), Analyzer.ImportantEventTimes.Num(), int32(NumImportantEvents));
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// A NoSync new-trace event that is not the first event of its thread cannot be dispatched ahead of the other events. No
// event is dispatched and the analysis reports an error.
////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceNotFirstOnThreadAnalysisTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.NotFirstOnThread"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceNotFirstOnThreadAnalysisTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	FTraceLayout Layout;
	Layout.bEventBeforeNewTrace = true;

	FMemoryOutDataStream TraceData;
	if (WriteNewTraceAsNormalEventTrace(TraceData, Layout, *this))
	{
		FNewTraceOrderAnalyzer Analyzer;
		AnalyzeTrace(TraceData.Data, Analyzer);

		TestEqual(TEXT("Number of dispatched events"), Analyzer.NumEvents, 0);
		if (TestEqual(TEXT("Number of analysis errors"), Analyzer.Errors.Num(), 1))
		{
			TestTrue(TEXT("The error is about $Trace.NewTrace"), Analyzer.Errors[0].Contains(TEXT("$Trace.NewTrace")));
		}

		// The events are left in the transport buffers, which the analysis reports as a warning.
		TestEqual(TEXT("Number of analysis warnings"), Analyzer.Warnings.Num(), 1);
	}

	return !HasAnyErrors();
}

////////////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNewTraceAsNormalEventTrimTest, GetTraceServicesUnitTestBaseName() + TEXT("NewTraceEvent.Trim"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FNewTraceAsNormalEventTrimTest::RunTest(const FString& Parameters)
{
	using namespace NewTraceEventTestHelpers;

	FMemoryOutDataStream TraceData;
	if (!WriteNewTraceAsNormalEventTrace(TraceData, FTraceLayout(), *this))
	{
		return false;
	}

	// The trimmer writes the $Trace.NewTrace event when it is dispatched. It reports an error if other events are
	// dispatched before it.
	FChunkedMemoryInDataStream InDataStream(TraceData.Data, {});
	FMemoryOutDataStream TrimmedTraceData;
	TraceServices::FTrimParameters TrimParams;
	const int32 NumErrors = TraceServices::Trim(TrimParams, InDataStream, TrimmedTraceData);
	TestEqual(TEXT("Number of trimmer errors"), NumErrors, 0);

	FNewTraceOrderAnalyzer Analyzer;
	AnalyzeTrace(TrimmedTraceData.Data, Analyzer);
	ValidateNewTraceOrder(Analyzer, TEXT("Trimmed trace"), *this);

	return !HasAnyErrors();
}

} // namespace UE::Insights::Automation
