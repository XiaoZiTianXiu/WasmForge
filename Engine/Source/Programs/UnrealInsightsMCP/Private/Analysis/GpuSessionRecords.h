// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Math/NumericLimits.h"

/**
 * Session-side GPU record types: the GPU data that FGpuEditableProvider writes into the session-owned FGpuData.
 */

// Problems in the GPU data found while loading the trace: a count per kind. trace_open reports them as warnings.
struct FGpuDataErrors
{
	uint32 NumFrameDecodeFailures = 0;  // work intervals dropped: no decoded frame
	uint32 NumEndsWithNoOpenScope = 0;  // work end events dropped: no open work scope
	uint32 NumScopesWithNoMetadata = 0; // work scopes dropped: their timer index is not a metadata id
	uint32 NumNestedBegins = 0;         // work scopes that begin while another one is open
	uint32 NumOpenAtEnd = 0;            // work scopes still open at the end of the trace, ended at the last time
	uint64 NumUnnamedBreadcrumbs = 0;   // breadcrumb events whose timer never got a name
	uint32 NumRedeclarations = 0;       // QueueSpec events for a known queue id with a different name, ignored
	uint64 NumEventsBeforeQueueSpec = 0; // work, wait and breadcrumb begin and end events dropped: before the QueueSpec

	void Add(const FGpuDataErrors& Other)
	{
		NumFrameDecodeFailures += Other.NumFrameDecodeFailures;
		NumEndsWithNoOpenScope += Other.NumEndsWithNoOpenScope;
		NumScopesWithNoMetadata += Other.NumScopesWithNoMetadata;
		NumNestedBegins += Other.NumNestedBegins;
		NumOpenAtEnd += Other.NumOpenAtEnd;
		NumUnnamedBreadcrumbs += Other.NumUnnamedBreadcrumbs;
		NumRedeclarations += Other.NumRedeclarations;
		NumEventsBeforeQueueSpec += Other.NumEventsBeforeQueueSpec;
	}
};

// GPU queue spec from the GPU profiler
struct FGpuQueueInfo
{
	uint32 QueueId = 0;
	uint8 Gpu = 0;
	uint8 Index = 0;
	uint8 Type = 0;
	FString Name; // queue type name from the trace, e.g. "Graphics"
	FGpuDataErrors Errors;

	// The queue's display name: GPU<n>-<Name><i>, e.g. "GPU0-Graphics0".
	FString GetDisplayName() const;
};

// One GpuWork or GpuWait scope of a GPU queue's work timeline
struct FGpuWorkInterval
{
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint32 Frame = 0;     // GPU frame number (the scope's CBOR metadata), never 0
	bool bIsWait = false; // GpuWait, else GpuWork
};

// Values of one GPU queue over a time window, for trace_gpu_queues
struct FGpuQueueWindowStats
{
	uint32 WorkCount = 0;           // GpuWork intervals that start in the window
	uint32 ZeroLengthWorkCount = 0; // of them, with equal start and end
	double BusySeconds = 0.0;       // whole length of those GpuWork intervals
	double WaitSeconds = 0.0;       // whole length of the GpuWait intervals that start in the window
	int32 NumFramesWithWork = 0;    // distinct frames of those GpuWork intervals
};

// One GPU frame: the values that are not per queue
struct FGpuFrame
{
	uint32 Frame = 0;          // GPU frame number
	double StartTime = 0.0;    // earliest GpuWork start on any queue (GpuWait start for a frame with no GpuWork)
	double LastWorkEnd = 0.0;  // latest GpuWork end on any queue (GpuWait end for a frame with no GpuWork)
	double UnionSeconds = 0.0; // length of the union of the frame's GpuWork intervals across queues
	double IdleSeconds = 0.0;  // time in the frame's span with no GpuWork on any queue, of any frame
};

// One GPU frame on one queue
struct FGpuFrameQueueValues
{
	double BusySeconds = 0.0; // sum of the frame's GpuWork lengths on the queue
	double WaitSeconds = 0.0; // sum of the frame's GpuWait lengths on the queue
	bool bHasWork = false;    // the frame has a GpuWork interval on the queue, zero-length too
};

// The GPU frames whose start is in a time range, for trace_gpu_frame_summary
struct FGpuFrameSummary
{
	struct FQueue
	{
		TArray<double> BusyMs; // one value per frame in the range (0 with no work on the queue), sorted
		TArray<double> WaitMs; // one value per frame in the range, sorted
		int32 NumFramesWithWork = 0;
	};

	int32 FirstFrame = 0; // the frames in the range are FGpuData::Frames[FirstFrame, FirstFrame + NumFrames)
	int32 NumFrames = 0;

	// One value per frame in the range, sorted
	TArray<double> GpuTimeMs;      // union of GpuWork across queues
	TArray<double> MaxQueueBusyMs; // the busiest queue's busy time
	TArray<double> IdleMs;         // FGpuFrame::IdleSeconds

	TArray<FQueue> Queues; // one entry per FGpuData::Queues entry, in the same order

	int32 OverBudgetCount = 0;         // frames with a union above the budget
	int32 MaxQueueOverBudgetCount = 0; // frames with a busiest queue's busy time above the budget

	TArray<int32> WorstFrames; // FGpuData::Frames indexes, highest union first (equal values: lower frame number first)
};

// GPU profiler data of the session
struct FGpuData
{
	TArray<FGpuQueueInfo> Queues;
	TMap<uint32, TArray<FGpuWorkInterval>> WorkIntervals; // by queue id, in the order they end
	FGpuDataErrors Errors; // the sum of the queues' Errors

	// Whole-trace values of the intervals of all queues, kept while loading. The times are valid only when there is an
	// interval.
	uint64 NumWorkIntervals = 0;
	uint64 NumWaitIntervals = 0;
	double EarliestStartTime = TNumericLimits<double>::Max();
	double LatestEndTime = TNumericLimits<double>::Lowest();
	uint64 NumWorkEvents = 0;         // GpuWork and GpuWait begin and end events, also those of dropped intervals
	uint64 NumFrameZeroIntervals = 0; // GpuWork and GpuWait intervals of GPU frame 0, dropped (see MakeNoKeptIntervalsWarning)
	// Queue id --> the work, wait and breadcrumb begin and end events of a queue with no QueueSpec in the trace, dropped.
	// Such a queue is not in Queues.
	TMap<uint32, uint64> NumEventsByUndeclaredQueue;

	// Per-frame values, built by BuildFrames after loading, read-only afterwards.
	TArray<FGpuFrame> Frames;                 // in StartTime order (equal times: lower frame number first)
	TArray<FGpuFrameQueueValues> FrameQueues; // Frames.Num() x Queues.Num(), see GetFrameQueue
	uint64 NumDrawEventScopes = 0;            // MaterialDrawEvent breadcrumbs, all queues
	uint64 NumRdgPassNameScopes = 0;          // RDGEvent breadcrumbs (RDG pass names), all queues
	uint64 NumBreadcrumbs = 0;                // breadcrumbs of all timers, unnamed ones too, all queues

	// The problems in the GPU data found while loading the trace: one string for each kind with a count above 0,
	// with the queues (the ids of those not declared), then MakeNoKeptIntervalsWarning. Empty for good data.
	TArray<FString> MakeLoadWarnings() const;

	bool HasGpuWork() const;
	bool HasGpuWait() const;

	// True when the trace declares GPU queues but has no GpuWork, GpuWait or breadcrumb scope, kept or dropped, so there
	// is no GPU time. The null RHI (-nullrhi) declares one graphics queue and sends only frame boundaries. A scope before
	// its queue's QueueSpec, or on a queue with none, counts too (NumEventsBeforeQueueSpec, NumEventsByUndeclaredQueue).
	// TraceServices' analyzer drops a work end without its begin (a trace that starts inside a scope) before the provider
	// sees it: such an end is not a scope.
	bool HasNoGpuScopes() const;

	// True when GPU work, wait or breadcrumb events were dropped while loading for a reason other than GPU frame 0: no
	// frame number, no metadata, an end with no open scope, before their queue's QueueSpec, or on a queue without one.
	// Each reason has its load warning.
	bool HasDroppedGpuEvents() const;

	// For GPU data with GpuWork or GpuWait intervals in GPU frame 0, which is dropped, or with dropped events
	// (HasDroppedGpuEvents), but no interval kept: says that the trace has no GPU times. When frame 0 holds all the
	// intervals, that this is why; else, that no interval was kept, how many frame 0 holds, and that events were dropped,
	// as the load warnings before it say. Empty for any other GPU data. The analyzer gives work the frame number of its
	// queue's last frame boundary, 0 before the first; a boundary carries the number of the frame it ends, and the
	// engine's first frame is 0, so in a trace from the engine's start frame 0 lasts until the second boundary. Frame 0
	// is dropped in every trace; it leaves no GPU time only when it holds all the intervals.
	FString MakeNoKeptIntervalsWarning() const;

	// The earliest interval start and the latest interval end, on any queue. 0 and 0 when there is no interval.
	void GetTimeSpan(double& OutStart, double& OutEnd) const;

	// One entry per Queues entry, in the same order. An interval counts, with its whole length, when it starts in
	// [StartTime, EndTime). Zero-length intervals too. An empty window (EndTime <= StartTime)
	// counts no interval.
	TArray<FGpuQueueWindowStats> ComputeQueueWindowStats(double StartTime, double EndTime) const;

	// Fills Frames and FrameQueues from WorkIntervals. A frame number with a GpuWork or a GpuWait interval on any queue
	// is a frame.
	void BuildFrames();

	const FGpuFrameQueueValues& GetFrameQueue(int32 FrameIndex, int32 QueueIndex) const;

	// From the frame's start to the next frame's start; for the last frame, to its LastWorkEnd.
	double GetFrameSpanSeconds(int32 FrameIndex) const;

	double GetFrameMaxQueueBusySeconds(int32 FrameIndex) const;

	// The frames whose StartTime is in [StartTime, EndTime); a negative edge sets no limit. BudgetMs gives the over
	// budget counts, TopN the length of WorstFrames.
	FGpuFrameSummary ComputeFrameSummary(double StartTime, double EndTime, double BudgetMs, int32 TopN) const;
};
