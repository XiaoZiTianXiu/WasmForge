// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceServices/AnalyzerFactories.h"
#include "Trace/DataStream.h"

#include "AnalysisServicePrivate.h"
#include "Analyzers/BookmarksTraceAnalysis.h"
#include "Analyzers/CountersTraceAnalysis.h"
#include "Analyzers/CpuProfilerTraceAnalysis.h"
#include "Analyzers/CsvProfilerMinTraceAnalysis.h"
#include "Analyzers/GpuProfilerTraceAnalysis.h"

TSharedPtr<TraceServices::IAnalysisSession> TraceServices::CreateAnalysisSession(uint32 InTraceId, const TCHAR* InSessionName, TUniquePtr<UE::Trace::IInDataStream>&& InDataStream)
{
	return MakeShared<FAnalysisSession>(InTraceId, InSessionName, MoveTemp(InDataStream));
}

TSharedPtr<UE::Trace::IAnalyzer> TraceServices::CreateBookmarksAnalyzer(IAnalysisSession& InSession, IEditableBookmarkProvider& InEditableBookmarkProvider)
{
	return MakeShared<FBookmarksAnalyzer>(InSession, InEditableBookmarkProvider, nullptr);
}

TSharedPtr<UE::Trace::IAnalyzer> TraceServices::CreateCountersAnalyzer(IAnalysisSession& InSession, IEditableCounterProvider& InEditableCounterProvider)
{
	return MakeShared<FCountersAnalyzer>(InSession, InEditableCounterProvider);
}

TSharedPtr<UE::Trace::IAnalyzer> TraceServices::CreateCpuProfilerAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider)
{
	return MakeShared<FCpuProfilerAnalyzer>(InSession, InEditableTimingProfilerProvider, InEditableThreadProvider);
}

TSharedPtr<UE::Trace::IAnalyzer> TraceServices::CreateCsvProfilerMinTraceAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider)
{
	return MakeShared<FCsvProfilerMinTraceAnalyzer>(InSession, InEditableTimingProfilerProvider, InEditableThreadProvider);
}

TSharedPtr<UE::Trace::IAnalyzer> TraceServices::CreateGpuProfilerAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableCounterProvider& InEditableCounterProvider)
{
	return MakeShared<FGpuProfilerAnalyzer>(InSession, InEditableTimingProfilerProvider, InEditableCounterProvider);
}
