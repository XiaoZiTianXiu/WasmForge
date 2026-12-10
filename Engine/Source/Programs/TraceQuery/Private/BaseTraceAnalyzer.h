// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TraceQuery.h"

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Trace/Analyzer.h"
#include "TraceQueryShared.h"

////////////////////////////////////////////////////////////////////////////////////////////////////
// Stats batch op type. Lower 3 bits of the encoded (StatId|Op) field in a Stats.EventBatch
// payload. Names mirror those in StatsTraceAnalysis.cpp.
////////////////////////////////////////////////////////////////////////////////////////////////////

enum class EOpType : uint8
{
	Increment  = 0,
	Decrement  = 1,
	AddInteger = 2,
	SetInteger = 3,
	AddFloat   = 4,
	SetFloat   = 5,
};

////////////////////////////////////////////////////////////////////////////////////////////////////
// One decoded operation from a Stats.EventBatch / Stats.EventBatch2 payload. Passed to the
// per-op virtual hook so each subclass can format/emit it however it likes.
////////////////////////////////////////////////////////////////////////////////////////////////////

struct FStatEventValue
{
	double Time = 0.0;
	uint32 ThreadId = 0;
	uint32 StatId = 0;
	FString Name;
	FString Group;
	EOpType OpType = EOpType::Increment;
	ETraceCounterValueType ValueType = ETraceCounterValueType::Type_Int64;
	union
	{
		int64  Int64Value;
		double DoubleValue;
	};
};

////////////////////////////////////////////////////////////////////////////////////////////////////
// FBaseTraceAnalyzer
//
// Stores the summary mode counters, which are incremented within the Analyzer and Provider
// Handle OnEvent routing to virtual functions to allow for child class implementation
// Owns the Stats decode path (OnStatsSpec + OnStatsEventBatch) and the supporting state (StatSpecs, 
// ThreadStates, counters, options ref). Subclasses can override OnProcessedStatsEventBatch to emit each 
// decodedevent in their own format.
////////////////////////////////////////////////////////////////////////////////////////////////////

class FBaseTraceAnalyzer : public UE::Trace::IAnalyzer
{
public:
	explicit FBaseTraceAnalyzer(const FTraceQueryOptions& InOptions);

	// Checks against the TimeA/B parameters to filter events - publicly accessed via TraceQuery lambdas
	virtual bool PassesTimeFilter(double Time) const;

	// Summary mode counters -- providers access some of these directly inside TraceQuery
	uint64 NumStatsSpecs = 0;
	uint64 NumStatsBatches = 0;
	uint64 NumStatsOps = 0;
	uint64 NumCounterSpecs = 0;
	uint64 NumCounterValues = 0;
	uint64 NumFrames = 0;
	uint64 NumCpuSpecs = 0;
	uint64 NumCpuEvents = 0;
	uint64 NumTotalEvents = 0;	

protected:
	struct FStatSpec
	{
		FString Name;
		FString Group;
		FString Description;
		bool bIsFloatingPoint = false;
		bool bIsResetEveryFrame = false;
	};

	struct FThreadState
	{
		uint64 LastCycle = 0;
	};

	enum : uint16
	{
		RouteId_NewTrace,
		RouteId_StatsSpec,
		RouteId_StatsEventBatch,
		RouteId_StatsEventBatch2,
		RouteId_DiagSession,
		RouteId_DiagSession2,
		RouteId_BeginFrame,
		RouteId_EndFrame,
		RouteId_AllEvents,
	};

	// Event dispatch which responds to RouteIds
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context);

	// Stats handlers routed from OnEvent (base implementation included)
	virtual void OnStatsSpec(const FOnEventContext& Context);
	virtual void OnStatsEventBatch(const FOnEventContext& Context, bool bV2);

	// Handlers for specific Analyzer Events routed from OnEvent (no base implementation)
	virtual void OnNewTrace(const FOnEventContext& Context) {}
	virtual void OnDiagnosticsSession2(const FOnEventContext& Context) {}
	virtual void OnBeginFrame(const FOnEventContext& Context) {}
	virtual void OnEndFrame(const FOnEventContext& Context) {}

	// Per-op hook for processing/outputting to the EventBatch data from OnStatsEventBatch
	virtual void OnProcessedStatsEventBatch(const FStatEventValue& Event) {}

	FThreadState& GetThreadState(uint32 ThreadId);

	const FTraceQueryOptions& Options;
	TMap<uint32, FStatSpec> StatSpecs;
	TMap<uint32, TSharedPtr<FThreadState>> ThreadStates;
};
