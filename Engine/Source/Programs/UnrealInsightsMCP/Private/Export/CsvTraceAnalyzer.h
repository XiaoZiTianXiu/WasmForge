// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TraceExport.h"

#include "BaseTraceAnalyzer.h"

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "TraceServices/Model/Counters.h"
#include "TraceServices/Model/Threads.h"
#include "TraceServices/Model/TimingProfiler.h"
#include "StreamRecords.h"
#include "CpuEditableProvider.h"
#include "Misc/EnumRange.h"

typedef uint16 ColumnBitType;
enum class ECsvTraceColumnNames : ColumnBitType
{
	TimerName,
	TimerId,
	ThreadName,
	ThreadId,
	StartTime,
	EndTime,
	Duration,
	Depth,
	Count
};

ENUM_RANGE_BY_COUNT(ECsvTraceColumnNames, ECsvTraceColumnNames::Count);

enum class ECsvTraceProcessingMode : uint8
{
	TimingEvents, // Mimics ExportTimingEvents to output each event as it is processed for each frame
	AggregateStats, // Mimics ExportTimerStatistics to output average stats for an event over many frames
	Count
};

////////////////////////////////////////////////////////////////////////////////////////////////////
// FCsvTraceAnalyzer
//
// IAnalyzer that handles Stats, Diagnostics, BeginFrame, and AllEvents.
// CpuProfiler and Counters are handled by TraceServices factory analyzers with custom providers.
////////////////////////////////////////////////////////////////////////////////////////////////////

class FCsvTraceAnalyzer : public FBaseTraceAnalyzer
{
public:
	explicit FCsvTraceAnalyzer(const FTraceExportOptions& InOptions);

	//Handler for event data points
	void OnScopeDataPointCallback(const FScopeDataPoint& Point);

	// Buffered CPU scope data -- populated by CpuProfiler provider, flushed in OnAnalysisEnd
	TMap<FScopeGroupKey, TArray<FScopeDataPoint>> ScopeGroups;

	ECsvTraceProcessingMode ProcessingMode = ECsvTraceProcessingMode::TimingEvents;

	// Set by TraceExport.cpp to enable timer name resolution in OnAnalysisEnd
	TraceAnalysisCore::FCpuEditableProvider* CpuProfilerProvider = nullptr;

private:
	// IAnalyzer interface
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override;
	virtual void OnThreadInfo(const FThreadInfo& ThreadInfo) override;

	// Simple event handlers
	virtual void OnDiagnosticsSession2(const FOnEventContext& Context) override;
	virtual void OnBeginFrame(const FOnEventContext& Context) override;
	virtual void OnEndFrame(const FOnEventContext& Context) override;

	// Returns true if the column has been requested for output
	bool IsColumnIncluded(ECsvTraceColumnNames Column);

	struct FFrameTiming
	{
		int32 FrameId = 0;
		double StartTime = 0;
		double EndTime = 0;
		bool bIsCompleteFrame = false;
	};

	TArray<FFrameTiming> FrameTimings;

	// Defines which columns will be output. Bit order matches ECsvTraceColumnNames
	ColumnBitType IncludedColumnBits = 0;
	TMap<ECsvTraceColumnNames, FString> ColumnNamesMap;
};
