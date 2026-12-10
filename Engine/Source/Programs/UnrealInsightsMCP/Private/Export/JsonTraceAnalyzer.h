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
#include "Common/ProviderLock.h"
#include "TraceServices/Model/AllocationsProvider.h"
#include "TraceServices/Model/Counters.h"
#include "TraceServices/Model/Definitions.h"
#include "TraceServices/Model/Memory.h"
#include "TraceServices/Model/MetadataProvider.h"
#include "TraceServices/Model/Log.h"
#include "TraceServices/Model/Regions.h"
#include "TraceServices/Model/Strings.h"
#include "TraceServices/Model/Threads.h"
#include "TraceServices/Model/TimingProfiler.h"
#include "StreamRecords.h"
#include "CpuEditableProvider.h"

////////////////////////////////////////////////////////////////////////////////////////////////////
// Forward declaration so FJsonTraceAnalyzer can reference FPackageMemoryQuery in its declaration.
// Full definition follows the class closing brace.
struct FPackageMemoryQuery;

////////////////////////////////////////////////////////////////////////////////////////////////////
// FJsonTraceAnalyzer
//
// IAnalyzer that handles Stats, Diagnostics, BeginFrame, and AllEvents.
// CpuProfiler and Counters are handled by TraceServices factory analyzers with custom providers.
////////////////////////////////////////////////////////////////////////////////////////////////////

class FJsonTraceAnalyzer : public FBaseTraceAnalyzer
{
public:
	explicit FJsonTraceAnalyzer(const FTraceExportOptions& InOptions);

	// Escape a string for JSON output (handles quotes, backslashes, control chars)
	static FString JsonEscape(const FString& Input);

	// Invoked from the shared TraceAnalysisCore::FCounterProvider (StreamAndEmit) via TraceCounterCallback
	// when a counter value passes filters and is set.
	// Note that CounterValue is not guaranteed to be valid outside the scope of this function
	void OnTraceCounterValue(const FTraceCounterValue& CounterValue);

	// Output helper -- routes one JSONL record through the output sink (honors -summaryOnly).
	void EmitJsonLine(const FString& Line);

	// Same routing for a record streamed in pieces -- see ITraceOutputSink for the contract.
	void EmitJsonFragment(const TCHAR* Fragment);
	void EmitJsonLineEnd();

	// Post-analysis emission -- called from TraceExport.cpp after Process().Wait()
	void EmitMemoryTags(const TraceServices::IMemoryProvider& MemProvider);
	void EmitMemoryTimeline(const TraceServices::IAllocationsProvider& AllocProvider);
	void EmitAllocationTags(const TraceServices::IAllocationsProvider& AllocProvider);
	void EmitPackageMemory(
		const TraceServices::IAllocationsProvider& AllocProvider,
		const TraceServices::IMetadataProvider& MetadataProvider,
		const TraceServices::IDefinitionProvider& DefinitionProvider,
		const FPackageMemoryQuery& Query);
	void EmitRegions(const TraceServices::IRegionProvider& RegionProvider);
	void EmitLogMessages(const TraceServices::IAnalysisSession& Session, const TraceServices::ILogProvider& LogProvider);

	// Buffered CPU scope data -- populated by CpuProfiler provider, flushed in OnAnalysisEnd
	TMap<FScopeGroupKey, TArray<FScopeDataPoint>> ScopeGroups;

	// CSV frame numbers -- populated by CpuProfiler provider when bWantCsvFrameNumbers is set.
	// Entries: {frame_start_time_s, csv_frame_number}, emitted as csv_frame_number records.
	TArray<TPair<double, int64>> CsvFrameNumbers;

	// Set by TraceExport.cpp to enable timer/thread name resolution in OnAnalysisEnd
	TraceAnalysisCore::FCpuEditableProvider* CpuProfilerProvider = nullptr;

private:
	// IAnalyzer interface
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override;
	virtual void OnThreadInfo(const FThreadInfo& ThreadInfo) override;

	// Per-op stats hook -- emits one JSONL record per decoded op.
	virtual void OnProcessedStatsEventBatch(const FStatEventValue& Event) override;

	// Simple event handlers
	virtual void OnNewTrace(const FOnEventContext& Context) override;
	virtual	void OnDiagnosticsSession2(const FOnEventContext& Context) override;
	virtual void OnBeginFrame(const FOnEventContext& Context) override;

	// Buffered frame timestamps -- flushed as grouped JSONL in OnAnalysisEnd
	// Key: frameType (0=game, 1=render)
	TMap<uint8, TArray<double>> FrameGroups;

	// Session record is deferred until OnAnalysisEnd so both $Trace.NewTrace
	// (startTime) and Diagnostics.Session2 (metadata) are guaranteed available.
	double StartTimeSinceEpoch = 0.0;
	struct FPendingSessionInfo
	{
		FString Platform;
		FString AppName;
		FString ProjectName;
		FString Branch;
		FString BuildVersion;
		FString EngineVersion;
		uint32  Changelist = 0;
		FString Configuration;
		FString TargetType;
	};
	TOptional<FPendingSessionInfo> PendingSession;
};

////////////////////////////////////////////////////////////////////////////////////////////////////
// FPackageMemoryQuery -- parameters for a single EmitPackageMemory call.
// Id is echoed as "query_id" in output records; empty = single-query (no field emitted).

struct FPackageMemoryQuery
{
	FString Id;
	TraceServices::IAllocationsProvider::EQueryRule Rule =
		TraceServices::IAllocationsProvider::EQueryRule::Aaf;
	double TimeA = 0.0;
	double TimeB = -1.0;
	double TimeC = 0.0;
	double TimeD = 0.0;
};
