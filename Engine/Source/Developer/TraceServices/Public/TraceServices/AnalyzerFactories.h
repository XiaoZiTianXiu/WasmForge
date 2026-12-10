// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE
{
namespace Trace
{

class IAnalyzer;
class IInDataStream;

} // namespace Trace
} // namespace UE

namespace TraceServices
{

class IAnalysisSession;
class IEditableBookmarkProvider;
class IEditableCounterProvider;
class IEditableTimingProfilerProvider;
class IEditableThreadProvider;

/*
* Create an IAnalysisSession object for external analysis.
* 
* @param InTraceId		A user defined identifier for this session.
* @param InSessionName	A user defined string to present to the user for this session.
* @param InDataStream	The data stream interface for this analysis session.
*/
TRACESERVICES_API TSharedPtr<IAnalysisSession> CreateAnalysisSession(uint32 InTraceId, const TCHAR* InSessionName, TUniquePtr<UE::Trace::IInDataStream>&& InDataStream);

/*
* Create an IAnalyzer object for analyzing bookmark events.
*
* @param InSession					The session object to interact with.
* @param InEditableBookmarkProvider	The bookmark provider interface to receive the event callbacks.
*/
TRACESERVICES_API TSharedPtr<UE::Trace::IAnalyzer> CreateBookmarksAnalyzer(IAnalysisSession& InSession, IEditableBookmarkProvider& InEditableBookmarkProvider);

/*
* Create an IAnalyzer object for analyzing counter events.
*
* @param InSession					The session object to interact with.
* @param InEditableCounterProvider	The counter provider interface to receive the event callbacks.
*/
TRACESERVICES_API TSharedPtr<UE::Trace::IAnalyzer> CreateCountersAnalyzer(IAnalysisSession& InSession, IEditableCounterProvider& InEditableCounterProvider);

/*
* Create an IAnalyzer object for external analysis.
*
* @param InSession							The session object to interact with.
* @param InEditableTimingProfilerProvider	The timing profiler provider interface to receive the cpu timing event callbacks.
* @param InEditableThreadProvider			The thread provider interface to receive the thread event callbacks.
*/
TRACESERVICES_API TSharedPtr<UE::Trace::IAnalyzer> CreateCpuProfilerAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider);

/*
* Create an IAnalyzer object for analyzing the CSV profiler minimal trace events, which carry the
* timing of a trace captured on the "csv" channel. Emitted as cpu timing events on separate threads.
*
* @param InSession							The session object to interact with.
* @param InEditableTimingProfilerProvider	The timing profiler provider interface to receive the cpu timing event callbacks.
* @param InEditableThreadProvider			The thread provider interface to receive the thread event callbacks.
*/
TRACESERVICES_API TSharedPtr<UE::Trace::IAnalyzer> CreateCsvProfilerMinTraceAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider);

/*
* Create an IAnalyzer object for analyzing the GPU profiler events (the new GPU profiler, trace channel "GpuProfiler").
*
* The provider must return a read provider from GetReadProvider(). The analyzer reads timers, metadata and
* metadata specs through it (for example to find the original timer id of an event that has metadata).
*
* @param InSession							The session object to interact with.
* @param InEditableTimingProfilerProvider	The timing profiler provider interface to receive the gpu timing event callbacks.
* @param InEditableCounterProvider			The counter provider interface to receive the gpu counter callbacks.
*/
TRACESERVICES_API TSharedPtr<UE::Trace::IAnalyzer> CreateGpuProfilerAnalyzer(IAnalysisSession& InSession, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableCounterProvider& InEditableCounterProvider);

} // namespace TraceServices
