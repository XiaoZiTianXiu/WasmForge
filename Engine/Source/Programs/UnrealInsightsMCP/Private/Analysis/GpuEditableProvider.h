// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Math/NumericLimits.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "TraceServices/Model/TimingProfiler.h"

#include "GpuSessionRecords.h"

namespace TraceAnalysisCore
{

/**
 * IEditableTimingProfilerProvider for TraceServices' GPU profiler analyzer (CreateGpuProfilerAnalyzer)
 *
 * MCP Server only: it writes into the session-owned FGpuData.
 *
 * Keeps the GPU queues and each queue's work timeline: GpuWork / GpuWait intervals with the GPU frame
 * number the analyzer attaches as CBOR metadata ({"Frame": N}). Breadcrumb scopes are only counted, per
 * queue and timer; Finalize() counts those with no name once every SetTimerName has arrived.
 *
 * Timer ids start at 1: the GPU analyzer treats timer id 0 as invalid.
 */
class FGpuEditableProvider
	: public TraceServices::ITimingProfilerProvider
	, public TraceServices::ITimingProfilerTimerReader
	, public TraceServices::IEditableTimingProfilerProvider
{
public:
	// InGpuData is the session-owned destination. The session must outlive this provider.
	FGpuEditableProvider(TraceServices::IAnalysisSession& InSession, FGpuData& InGpuData);

	// Call once, after analysis: moves the work intervals and their whole-trace values into GpuData, fills the Errors
	// of GpuData and its queues, and frees the analysis-only state.
	void Finalize();

private:
	static constexpr uint32 NoFrame = ~0u;

	// One AddMetadata call: the timer it belongs to and the GPU frame number of a {"Frame": N} payload
	struct FMetadataEntry
	{
		uint32 TimerId = 0;
		uint32 Frame = NoFrame;
	};

	// A queue's work timeline: GpuWork and GpuWait scopes.
	class FWorkTimeline : public TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>
	{
	public:
		explicit FWorkTimeline(const FGpuEditableProvider* InProvider)
			: Provider(InProvider)
		{
		}

		virtual void AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event) override;
		virtual void AppendEndEvent(double EndTime) override;
		virtual double GetLastTimestamp() const override
		{
			return LastTime;
		}

		// Ends the scopes still open at the end of the trace at the last time, like the engine's timeline.
		void CloseOpenScopes();

		TArray<FGpuWorkInterval> Intervals;
		FGpuDataErrors Errors;

		// Running values of Intervals, updated as each interval is added.
		uint32 NumWorkIntervals = 0;
		uint32 NumWaitIntervals = 0;
		double EarliestStartTime = TNumericLimits<double>::Max();
		double LatestEndTime = TNumericLimits<double>::Lowest();

		// The begin and end events the analyzer sent, also those of dropped intervals; not the ends CloseOpenScopes adds.
		uint32 NumEvents = 0;
		// Intervals of frame 0, dropped.
		uint32 NumFrameZeroIntervals = 0;

	private:
		struct FOpenScope
		{
			double StartTime = 0.0;
			uint32 TimerIndex = 0;
		};

		// Ends the innermost open scope at EndTime and keeps it as an interval, or counts why it is dropped.
		void EndScope(double EndTime);

		const FGpuEditableProvider* Provider;
		TArray<FOpenScope> OpenScopes;
		double LastTime = 0.0;
	};

	// A queue's breadcrumb timeline: counts the scopes per timer, keeps no scope.
	class FBreadcrumbTimeline : public TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>
	{
	public:
		explicit FBreadcrumbTimeline(const FGpuEditableProvider* InProvider)
			: Provider(InProvider)
		{
		}

		virtual void AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event) override;
		virtual void AppendEndEvent(double EndTime) override;
		virtual double GetLastTimestamp() const override
		{
			return LastTime;
		}

		TMap<uint32, uint64> CountsByTimerId;

	private:
		const FGpuEditableProvider* Provider;
		double LastTime = 0.0;
	};

	// ITimingProfilerProvider -- read side the GPU analyzer uses through GetReadProvider()
	virtual bool ReadTimeline(uint32 Index, TFunctionRef<void(const Timeline&)> Callback) const override
	{
		// Not called by the GPU analyzer.
		return false;
	}
	virtual uint32 GetTimelineCount() const override
	{
		// Not called by the GPU analyzer.
		return 0;
	}
	virtual void EnumerateTimelines(TFunctionRef<void(const Timeline&)> Callback) const override
	{
		// Not called by the GPU analyzer.
	}
	virtual bool GetCpuThreadTimelineIndex(uint32 ThreadId, uint32& OutTimelineIndex) const override
	{
		// Not called by the GPU analyzer.
		return false;
	}
	virtual const TraceServices::ITimingProfilerTimerReader& GetTimerReader() const override
	{
		return *this;
	}
	virtual uint32 GetOriginalTimerIdFromMetadata(uint32 MetadataTimerId) const override; // also in ITimingProfilerTimerReader
	virtual const TraceServices::FMetadataSpec* GetMetadataSpec(uint32 MetadataSpecId) const override;

	// ITimingProfilerTimerReader
	virtual uint32 GetTimerCount() const override;
	virtual const TraceServices::FTimingProfilerTimer* GetTimer(uint32 TimerId) const override;

	// IEditableTimingProfilerProvider -- methods called by the GPU analyzer
	virtual uint32 AddTimer(TraceServices::ETimingProfilerTimerType Type) override;
	virtual void SetTimerName(uint32 TimerId, FStringView Name) override;
	virtual void SetMetadataSpec(uint32 TimerId, uint32 MetadataSpecId) override;
	virtual uint32 AddMetadataSpec(TraceServices::FMetadataSpec&& Spec) override;
	virtual const TraceServices::ITimingProfilerProvider* GetReadProvider() const override
	{
		return this;
	}
	virtual uint32 AddMetadata(uint32 MainTimerId, TArray<uint8>&& Metadata) override;
	virtual TArrayView<uint8> GetEditableMetadata(uint32 MetadataTimerId) override;
	virtual void AddGpuQueue(uint32 QueueId, uint8 GPU, uint8 Index, uint8 Type, const TCHAR* Name) override;
	// The analyzer asks for a queue's timeline once for each begin or end event it appends, and drops the event when the
	// queue has no timeline yet: these two count such events in NumEventsWithNoQueueSpec.
	virtual TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>* GetGpuQueueEditableTimeline(uint32 QueueId) override;
	virtual TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>* GetGpuQueueWorkEditableTimeline(uint32 QueueId) override;
	virtual TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>& GetCpuThreadEditableTimeline(uint32 ThreadId) override;

	TraceServices::IAnalysisSession& Session;
	FGpuData& GpuData;

	// Timers, indexed by timer id. Entry 0 is reserved (invalid id).
	TArray<TraceServices::FTimingProfilerTimer> Timers;
	TArray<TraceServices::FMetadataSpec> MetadataSpecs;
	TMultiMap<uint32, uint32> MetadataSpecMap; // hash of the Format and field name pointers --> metadata spec id

	// nullptr for a queue with no QueueSpec
	FGpuQueueInfo* FindQueue(uint32 QueueId);

	// True for the analyzer's GpuWait timer.
	bool IsGpuWaitTimer(uint32 TimerId) const;

	// Every metadata entry, indexed by ~MetadataTimerId. Freed by Finalize().
	TArray<FMetadataEntry> Metadatas;

	TMap<uint32, TUniquePtr<FWorkTimeline>> WorkTimelines;
	TMap<uint32, TUniquePtr<FBreadcrumbTimeline>> BreadcrumbTimelines;

	// Queue id --> the begin and end events the analyzer dropped while the queue had no QueueSpec (no timeline). Finalize()
	// moves the counts into the queue's Errors, or GpuData.NumEventsByUndeclaredQueue for a queue never declared.
	TMap<uint32, uint64> NumEventsWithNoQueueSpec;
};

} // namespace TraceAnalysisCore
