// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "TraceServices/Model/Threads.h"
#include "TraceServices/Model/TimingProfiler.h"

#include "RetentionPolicy.h"

#include "SessionRecords.h"
#include "StreamRecords.h"

// Forward-declared: this header only holds a pointer.
struct FTraceExportOptions;

namespace TraceAnalysisCore
{

/**
 * Single IEditableThreadProvider + IEditableTimingProfilerProvider serving both frontends. It
 * receives decoded CPU profiler events from TraceServices' FCpuProfilerAnalyzer via the inner
 * per-thread IEditableTimeline<FTimingProfilerEvent>.
 *
 * The editable surface (AddTimer/AddCpuTimer/SetTimerName/AddMetadata/GetCpuThreadEditableTimeline,
 * the ~MetadataId bit-inversion) and the scope-stack tracking (per-thread push on begin, parent
 * resolution from stack top at pop) are shared. The two frontends diverge on ONE axis with an
 * explicit hook set, selected by ERetentionPolicy:
 *
 *   RetainInSession (server): eager exclusive time (Duration - children), negative/non-finite
 *     clamped to 0, unconditional parent child-time accumulation, typed FScopeEvent appended into
 *     the session map. Nothing emitted during analysis; tools aggregate lazily.
 *   StreamAndEmit (CLI): raw child-inclusive time stored (exclusive deferred to aggregation), the
 *     CLI-option filters (-summary/TimeA/TimeB/-timers), filter-gated (unclamped) parent
 *     accumulation, summary-only NumCpuEvents counting, and CsvFrames scope suppression (in
 *     CsvFrames mode no scope reaches ScopeGroups -- the output is csv_frame_number records alone).
 *     Scope groups are filled + an optional per-scope streaming callback fired; the CLI flush emits.
 *
 * The CSV frame-number CBOR breadcrumb decode is NOT a policy fork: one walk
 * (TryAppendCsvFrameNumber) feeds whichever CsvFrameNumbers destination is wired -- the CLI's
 * record array under StreamAndEmit, the session's resident sequence under RetainInSession. Only
 * the destination is policy-dependent; the CLI's scope suppression stays in its own pop path.
 */
class FCpuEditableProvider
	: public TraceServices::IEditableThreadProvider
	, public TraceServices::IEditableTimingProfilerProvider
{
public:
	explicit FCpuEditableProvider(ERetentionPolicy InPolicy)
		: Policy(InPolicy)
	{
	}

	// RetainInSession destination (server); wired by the session before analysis.
	// Session-owned maps; this provider holds pointers, so the session must outlive it.
	TMap<uint32, FTimerInfo>* TimerInfoMap = nullptr;
	TMap<uint32, TArray<FScopeEvent>>* ScopeEvents = nullptr;

	// StreamAndEmit destination (CLI); wired by TraceExport.cpp before analysis.
	const FTraceExportOptions* Options = nullptr;
	TMap<FScopeGroupKey, TArray<FScopeDataPoint>>* ScopeGroups = nullptr;
	uint64* NumCpuSpecs = nullptr;
	uint64* NumCpuEvents = nullptr;
	TFunction<void(const FScopeDataPoint&)> ScopeDataPointCallback;

	// Shared CSV frame-number destination (both policies, opt-in by wiring).
	// The "Frame" timer's CBOR breadcrumb decode appends {frame_start_time_s, csv_frame_number}
	// here. Wired by the CLI under -logger=CsvFrames (with Options->bWantCsvFrameNumbers set) and
	// by the session under trace_open include_csv_frames; left null, the walk never runs, so
	// ordinary sessions pay nothing.
	TArray<TPair<double, int64>>* CsvFrameNumbers = nullptr;

	// Resolve a TimerIndex (which may be a ~MetadataId) to its scope name, or nullptr. Used by the
	// CLI flush and streaming callback (the server reads names from its own TimerInfoMap instead).
	const FString* LookupTimerName(uint32 TimerId) const;

	// Resolve a ThreadId to its human-readable name (e.g. "GameThread"), or nullptr (CLI only).
	const FString* LookupThreadName(uint32 ThreadId) const;

	// Store a thread name (called by the CLI analyzers' OnThreadInfo). CLI only.
	void SetThreadName(uint32 ThreadId, const TCHAR* Name);

	// Store the current frame index (called by the CLI analyzers' OnBeginFrame). CLI only.
	void SetCurrentFrameNum(uint32 FrameNum);

	// RetainInSession only: re-key the retained scope events (and their ParentTimerId) from raw timer
	// indices to resolved timer ids. The retain path files a scope under its raw index -- a ~MetadataId
	// for scopes with metadata -- because a scope can end before its CpuProfiler.Metadata event is
	// analyzed, while its index still points at the analyzer's "<unknown>" placeholder. Call once, after
	// analysis, when SetMetadata has repointed every placeholder whose metadata arrived.
	void ResolveRetainedMetadataTimerIds();

private:
	// Live scope on a thread's stack. ChildInclusiveTime accumulates the inclusive durations of this
	// scope's direct children as they pop; the server subtracts it eagerly, the CLI stores it raw.
	struct FScopeEntry
	{
		uint32 TimerId = 0;
		double StartTime = 0.0;
		double ChildInclusiveTime = 0.0;
	};

	class FThread : public TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>
	{
	public:
		FThread(uint32 InThreadId, FCpuEditableProvider* InProvider)
			: ThreadId(InThreadId)
			, Provider(InProvider)
		{
		}

		virtual void AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event) override;
		virtual void AppendEndEvent(double EndTime) override;

	private:
		// The server-retention pop path (eager exclusive, clamped, unconditional accumulation).
		void AppendEndEventRetain(const FScopeEntry& Entry, double EndTime);
		// The CLI stream-and-emit pop path (filters, filter-gated accumulation, CsvFrames CBOR).
		void AppendEndEventStream(const FScopeEntry& Entry, double EndTime);

		uint32 ThreadId;
		FCpuEditableProvider* Provider;
		TArray<FScopeEntry> ScopeStack;
	};

	struct FMetadata
	{
		TArray<uint8> Payload;
		uint32 TimerId;
	};

	virtual void AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority) override;

	// IEditableTimingProfilerProvider -- methods called by FCpuProfilerAnalyzer
	virtual uint32 AddTimer(TraceServices::ETimingProfilerTimerType Type) override;
	virtual uint32 AddCpuTimer(FStringView Name, const TCHAR* File, uint32 Line) override;
	virtual void SetTimerName(uint32 TimerId, FStringView Name) override;
	virtual uint32 AddMetadata(uint32 MainTimerId, TArray<uint8>&& Metadata) override;
	// The analyzer calls these when a CpuProfiler.Metadata event arrives after a scope already
	// referenced its id: the scope got a placeholder attached to the "<unknown>" timer, which the
	// three-argument overload repoints to the real timer.
	virtual void SetMetadata(uint32 MetadataTimerId, TArray<uint8>&& Metadata) override;
	virtual void SetMetadata(uint32 MetadataTimerId, TArray<uint8>&& Metadata, uint32 NewTimerId) override;
	virtual TArrayView<uint8> GetEditableMetadata(uint32 TimerId) override;
	virtual TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>& GetCpuThreadEditableTimeline(uint32 ThreadId) override;

	uint32 AddTimerInternal(FStringView Name);

	// Resolve a scope's own raw timer index to its spec id: a negative value is a metadata index
	// (~MetadataId); when it resolves, use the underlying spec id, otherwise keep the raw value.
	uint32 ResolveScopeTimerId(uint32 RawTimerId) const;

	// Resolve a parent's raw timer index to its spec id, returning 0 when the metadata index is out
	// of range (a root or unresolvable parent). Differs from ResolveScopeTimerId on the out-of-range
	// case -- both frontends' original pop paths make exactly this distinction.
	uint32 ResolveParentTimerId(uint32 RawTimerId) const;

	// The single CSV frame-number CBOR decode, called from BOTH pop paths -- a second copy is a
	// defect. When Entry is a "Frame" scope carrying breadcrumb metadata, decodes its CSV frame
	// number and appends {StartTime, CsvFrameNum} to CsvFrameNumbers. No-op when no destination is
	// wired. Never touches scope retention: the CsvFrames-mode suppression is the stream pop path's
	// own return, deliberately not inherited by the retain path.
	void TryAppendCsvFrameNumber(const FScopeEntry& Entry);

	const ERetentionPolicy Policy;

	// Shared timer/metadata storage (both policies). Timer name storage is indexed by timer id.
	TArray<TOptional<FString>> TimerNames;
	TMap<uint32, TUniquePtr<FThread>> Threads;
	TArray<FMetadata> Metadatas;

	// StreamAndEmit only.
	TMap<uint32, FString> ThreadNames;
	uint32 CurrentFrameNum = 0;
};

} // namespace TraceAnalysisCore
