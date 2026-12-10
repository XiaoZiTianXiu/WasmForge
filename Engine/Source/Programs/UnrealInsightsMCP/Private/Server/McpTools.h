// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"

#include "McpToolRegistry.h"

class FInsightsTraceSession;

/**
 * Tool handlers exposed by FMcpServer via the MCP `tools/call` method.
 *
 * Each function returns a compact single-line JSON string. FMcpServer wraps
 * that string as the `text` field of the tool result's content array. On
 * failure, bOutIsError is set to true and the returned string is an error
 * JSON of the form {"error":"<message>"}.
 */
namespace McpTools
{
	/**
	 * Load a .utrace file into the session. Must be called before any other tool.
	 *
	 * @param Session             Session to populate; assumed unloaded.
	 * @param SessionId           The session's id in the registry, returned to the caller.
	 * @param Evicted             The traces the session caps freed before the load; those freed after it,
	 *                            by ApplySessionCaps, are appended. The result lists them all.
	 * @param ApplySessionCaps    Frees the traces over the session caps, never the caller's current trace.
	 *                            Run once the trace is loaded, so that its memory counts. May be unset.
	 * @param FilePath            Absolute path to the .utrace file.
	 * @param bIncludeMemory      When true, enable memory/callstack analysis (slower, more RAM).
	 * @param bIncludeAssetLoading When true, enable asset-loading (LoadTimeProfiler) analysis
	 *                            so trace_asset_load_requests can query it. Cheaper than memory.
	 * @param bIncludeNet         When true, enable NetProfiler analysis so net_stats can query
	 *                            bytes-on-wire (runs the official analysis pass; slower).
	 * @param bIncludeCsvFrames   When true, extract the CSV profiler's row index from each "Frame"
	 *                            scope (a CBOR breadcrumb) so trace_csv_frames can query it.
	 *                            Pass-1 decode; negligible cost. Unrelated to the csv-channel
	 *                            timing scopes, which are always read.
	 * @param bIncludeObjects     When true, enable UObject snapshot analysis so the trace-objects
	 *                            tools can query it.
	 * @param bIncludeVerse       When true, decode VerseVM sampling events into the Verse
	 *                            timeline so the trace-verse tools can query it (runs the
	 *                            official analysis pass; slower).
	 * @param bIncludeGpu         When true, enable GPU profiler analysis so the trace-gpu tools can
	 *                            query the GPU queues; also adds the per-queue draw counters.
	 *                            Pass-1 analyzer; adds load time and memory.
	 * @param bOutIsError         Set to true on failure.
	 * @return JSON: {status, file, project_name, platform, duration_seconds,
	 *               first_frame_s, last_frame_s, covered_s,
	 *               timer_count, game_frame_count, render_frame_count, counter_count, include_memory,
	 *               has_memory_data, include_asset_loading, has_asset_loading_data,
	 *               include_net, has_net_data, include_objects, has_object_data}.
	 *               When (and only when) bIncludeCsvFrames is true, also
	 *               {include_csv_frames, has_csv_frame_data}; when (and only when)
	 *               bIncludeVerse is true, also {include_verse, has_verse_data,
	 *               verse_sample_count}; when (and only when) bIncludeGpu is true, also
	 *               {include_gpu, has_gpu_data} -- withheld otherwise so the default result
	 *               keeps its existing key set; warnings, present only when the GPU data has
	 *               problems, its queues have no GPU scope, or none of its intervals was kept, lists them.
	 *               When bIncludeVerse is false and the trace carries Verse samples, also
	 *               {verse_samples_present, verse_hint}.
	 *               session_id is the id the other tools take for this trace; evicted, present only
	 *               when the session caps freed traces for this one (before the load, or after it by
	 *               ApplySessionCaps), lists them as {session_id, file}; an error result carries it too,
	 *               when traces were freed before the load failed. Last, close_with: how to free the
	 *               trace (trace_close).
	 *               duration_seconds is the session duration: the time of the last timestamped event
	 *               since process launch (process uptime for a tail or late-connect capture).
	 *               covered_s is the span between the first and last frames. The three coverage
	 *               fields are null without frames.
	 */
	FString TraceOpen(FInsightsTraceSession& Session, const FString& SessionId, TArray<FMcpEvictedSession>& Evicted, const TFunction<void (TArray<FMcpEvictedSession>&)>& ApplySessionCaps, const FString& FilePath, bool bIncludeMemory, bool bIncludeAssetLoading, bool bIncludeNet, bool bIncludeCsvFrames, bool bIncludeObjects, bool bIncludeVerse, bool bIncludeGpu, bool& bOutIsError);

	/**
	 * Top Verse functions on the Verse sampling timeline. Requires trace_open include_verse=true
	 * on a trace with Verse samples. total_exclusive_ms is the time in a function's own bytecode
	 * and native samples; the analyzer's marker timers are folded in, never listed.
	 *
	 * @param StartTime  Window start in seconds (negative means trace start).
	 * @param EndTime    Window end in seconds (negative means trace end).
	 * @param TopN       Max functions returned (<= 0 means 20).
	 * @param SortBy     total_inclusive (default), total_exclusive, max_inclusive, or count.
	 * @param Filter     Case-insensitive substring on function name.
	 * @return JSON: {start_time, end_time, sample_count, bytecode_samples, native_samples,
	 *               function_count, returned, note, functions:[{name, count, total_inclusive_ms,
	 *               total_exclusive_ms, max_inclusive_ms, avg_inclusive_ms, bytecode_samples,
	 *               native_samples}]}.
	 */
	FString TraceVerseSummary(const FInsightsTraceSession& Session, double StartTime, double EndTime, int32 TopN, const FString& SortBy, const FString& Filter, bool& bOutIsError);

	/**
	 * Callers and callees of one Verse function. Requires trace_open include_verse=true.
	 *
	 * @return JSON: {function, start_time, end_time, count, inclusive_ms, exclusive_ms,
	 *               bytecode_samples, native_samples, callers:[{name, count, inclusive_ms}],
	 *               callees:[...]}.
	 */
	FString TraceVerseCallTree(const FInsightsTraceSession& Session, const FString& FunctionName, double StartTime, double EndTime, int32 TopN, bool& bOutIsError);

	/**
	 * Verse sample density per fixed time window. Requires trace_open include_verse=true.
	 *
	 * @return JSON: {bin_seconds, start_time, end_time, sample_count,
	 *               bins:[{start, samples, bytecode, native}]}.
	 */
	FString TraceVerseTimeline(const FInsightsTraceSession& Session, double StartTime, double EndTime, double BinSeconds, bool& bOutIsError);

	/**
	 * Hot Verse source lines from bytecode samples and from native samples carrying the line of
	 * their Verse call. A line is attributed to the function executing it, or for a native call to
	 * the function making the call; native_samples counts only the native samples with a line.
	 * Requires trace_open include_verse=true.
	 *
	 * @return JSON: {start_time, end_time, bytecode_samples, native_samples, line_count, returned, note,
	 *               lines:[{function, line, samples, time_ms}]}.
	 */
	FString TraceVerseLines(const FInsightsTraceSession& Session, double StartTime, double EndTime, int32 TopN, const FString& FunctionName, bool& bOutIsError);

	/**
	 * NetProfiler bytes-on-wire ("data transferred") for the trace's connections.
	 * Requires the trace to have been opened with include_net=true.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest
	 *                        connection in the requested mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopN            Max event types returned, sorted by total bits desc.
	 * @return JSON: {net_trace_version, game_instances:[{index,name,is_server,is_iris}],
	 *               connections:[{index,game_instance_index,name,address,has_incoming,
	 *               has_outgoing,incoming_packets,outgoing_packets}], selection:{
	 *               connection_index, mode, packet_count, wire_bytes, content_bits,
	 *               content_bytes}|null, top_events:[{name, instance_count, total_bits,
	 *               total_bytes, max_bits}]}.
	 */
	FString TraceNetStats(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError);

	/**
	 * NetProfiler hitch analysis for one mode: per-connection byte-spike packets, bandwidth
	 * peaks, dropped-packet counts, and biggest-write event types. Requires trace_open with
	 * include_net=true.
	 *
	 * @param Mode             "incoming" or "outgoing" (default outgoing).
	 * @param BinMs            Bandwidth window size in ms (default 100).
	 * @param TopPacketsN      Max spike packets per connection (default 5).
	 * @param TopWriteEventsN  Max biggest-write event types per connection (default 8).
	 * @return JSON: {net_trace_version, mode, bin_ms, connections:[{index,
	 *               game_instance_index, name, address, packet_count, wire_bytes,
	 *               size_bytes:{p50,p95,p99,max,avg}, dropped, unknown_delivery,
	 *               top_packets:[{time,sequence,wire_bytes,content_bits,delivery}],
	 *               peak_windows:[{start,end,bytes,bytes_per_sec,packets}],
	 *               top_write_events:[{name,instance_count,max_bits,total_bytes}]}]}.
	 */
	FString TraceNetHitches(const FInsightsTraceSession& Session, const FString& Mode, double BinMs, int32 TopPacketsN, int32 TopWriteEventsN, bool& bOutIsError);

	/**
	 * Per-replicated-class write costs for one connection+mode (NetProfiler type-stats).
	 * Use to attribute HugeObjectState bytes to a class. Requires trace_open include_net=true.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopN            Max classes returned, sorted by write bits desc.
	 * @return JSON: {net_trace_version, mode, connection_index, packet_count,
	 *               classes:[{name, write_count, write_bytes, write_bits, waste_bytes,
	 *               poll_count, avg_write_bytes}]}.
	 */
	FString TraceNetObjectCosts(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError);

	/**
	 * Attribute HugeObjectState bytes to the object class producing them (resolved via the
	 * enclosing object event's ObjectInstanceIndex -> name + NetObjectId). Answers "what is
	 * going huge". Requires trace_open include_net=true.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopN            Max object classes returned, sorted by total huge bits.
	 * @return JSON: {net_trace_version, mode, connection_index, packet_count,
	 *               total_huge_events, total_huge_bytes, unattributed_huge_events,
	 *               objects:[{name, huge_event_count, huge_bytes, max_bytes,
	 *               distinct_net_ids, sample_net_ids:[...]}]}.
	 */
	FString TraceNetHugeObjects(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopN, bool& bOutIsError);

	/**
	 * Break down the contents of reassembled huge objects by component, per top-level object type.
	 * Answers "what inside the huge <type> is taking the space". Requires trace_open include_net=true.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopTypesN       Max object types returned, sorted by total bits.
	 * @param TopComponentsN  Max components per type, sorted by bits.
	 * @param Depth           Descendant depth to aggregate relative to the object event:
	 *                        1 = direct-child components (default), 2 = properties inside those
	 *                        components (the property-level drill), etc. Clamped to >= 1.
	 * @return JSON: {net_trace_version, mode, connection_index, packet_count,
	 *               logical_huge_objects, types:[{name, huge_instance_count, total_bytes,
	 *               components:[{name, bytes, count, pct}]}]}.
	 */
	FString TraceNetHugeObjectBreakdown(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, int32 TopTypesN, int32 TopComponentsN, int32 Depth, bool& bOutIsError);

	/**
	 * Time-binned timeline of net events whose type name matches a substring filter, for one
	 * connection+mode. Lets callers split phases (e.g. loading vs gameplay). Requires
	 * trace_open include_net=true.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param Filter          Case-insensitive substring on event-type name (empty = all).
	 * @param BinSeconds      Time window size in seconds (default 5).
	 * @param TopTypesN       Max matching event types returned, sorted by bits.
	 * @return JSON: {net_trace_version, mode, connection_index, packet_count, filter,
	 *               bin_seconds, start_time, end_time, total_count, total_bytes,
	 *               types:[{name, instance_count, total_bytes, max_bytes}],
	 *               bins:[{start, count, bytes, bytes_per_sec}]}.
	 */
	FString TraceNetEventTimeline(const FInsightsTraceSession& Session, int32 ConnectionIndex, const FString& Mode, const FString& Filter, double BinSeconds, int32 TopTypesN, bool& bOutIsError);

	/**
	 * Return session metadata: build, platform, branch, changelist, configuration,
	 * duration.
	 *
	 * @return JSON: {platform, app_name, project_name, branch, build_version,
	 *               command_line, changelist, configuration, target_type,
	 *               trace_duration_seconds, first_frame_s, last_frame_s, covered_s}
	 *               (coverage fields as in TraceOpen).
	 */
	FString TraceSessionInfo(const FInsightsTraceSession& Session, bool& bOutIsError);

	/**
	 * One-shot dashboard: frame count, FPS summary, hitch count, top 5 timers,
	 * counter/timer totals.
	 *
	 * @param HitchThresholdMs Frame time above which a frame counts as a hitch.
	 * @return JSON: {duration_seconds, first_frame_s, last_frame_s, covered_s
	 *               (as in TraceOpen), platform, configuration, frame_count,
	 *               counter_count, timer_count, top_timers:[...]}. When
	 *               frame_count > 0, also {fps:{avg,min,max}, hitch_threshold_ms,
	 *               hitch_count, hitch_pct, frame_time_ms:{p50,p95,p99}}. When the trace
	 *               carries Verse samples the session did not analyze, also
	 *               {verse_samples_present, verse_hint}.
	 */
	FString TraceOverview(const FInsightsTraceSession& Session, double HitchThresholdMs, bool& bOutIsError);

	/**
	 * Top-N CPU timers with aggregated stats.
	 *
	 * @param TopN   Maximum timers to return.
	 * @param SortBy One of total_inclusive, total_exclusive, max_inclusive,
	 *               avg_inclusive, count.
	 * @param Filter Optional substring filter on timer name.
	 * @return JSON: {total_timers, returned, sort_by, filter, timers:[{name,
	 *               count, total_inclusive_ms, avg_inclusive_ms, max_inclusive_ms,
	 *               median_inclusive_ms, total_exclusive_ms}]}.
	 */
	FString TraceTimingSummary(const FInsightsTraceSession& Session, int32 TopN, const FString& SortBy, const FString& Filter, bool& bOutIsError);

	/**
	 * Frame-time distribution and hitch detection for one frame type.
	 *
	 * @param FrameType        "game" (default) or "render".
	 * @param HitchThresholdMs Frame time above which a frame counts as a hitch.
	 * @return JSON: {frame_type, frame_count, min_ms, max_ms, avg_ms, p50_ms, p95_ms,
	 *               p99_ms, avg_fps, hitch_threshold_ms, hitch_count, hitch_pct}. No field
	 *               is omitted -- an empty frame set reports zeroed statistics.
	 */
	FString TraceFrameSummary(const FInsightsTraceSession& Session, const FString& FrameType, double HitchThresholdMs, bool& bOutIsError);

	/**
	 * Butterfly view: callers and/or callees of a named timer.
	 *
	 * @param TimerName Exact timer name, or substring if no exact match.
	 * @param Direction "callers", "callees", or "both".
	 * @param TopN      Maximum entries per section.
	 * @return JSON: {timer, direction, top_n, callers:[{name, count,
	 *               total_inclusive_ms, avg_inclusive_ms}], callees:[same]}.
	 */
	FString TraceTimingCalltree(const FInsightsTraceSession& Session, const FString& TimerName, const FString& Direction, int32 TopN, bool& bOutIsError);

	/**
	 * Top timers active in a specific frame or frame range.
	 *
	 * @param FrameIndex     Single frame index when bHasFrameIndex.
	 * @param StartFrame     Range start when bHasRange.
	 * @param EndFrame       Range end (inclusive) when bHasRange.
	 * @param FrameType      "game" (default) or "render".
	 * @param TopN           Maximum timers to return.
	 * @param bHasFrameIndex Caller provided frame_index.
	 * @param bHasRange      Caller provided start_frame/end_frame.
	 * @return JSON: {frame_type, start_frame, end_frame, window_duration_ms,
	 *               timers:[...]}, with the frames as given: a frame past the trace's
	 *               frames is an error that names the valid range, never clamped. The
	 *               caller rejects negative and inverted indices.
	 */
	FString TraceFrameDetails(const FInsightsTraceSession& Session, int32 FrameIndex, int32 StartFrame, int32 EndFrame, const FString& FrameType, int32 TopN, bool bHasFrameIndex, bool bHasRange, bool& bOutIsError);

	/**
	 * Analyze hitches: find timers that dominate frames exceeding the threshold.
	 *
	 * @param HitchThresholdMs Frame time above which a frame counts as a hitch.
	 * @param FrameType        "game" (default) or "render".
	 * @param TopN             Maximum timers to return.
	 * @return JSON: {hitch_threshold_ms, frame_type, total_frames, hitch_count,
	 *               hitch_pct, worst_frame:{index,duration_ms}|null,
	 *               top_timers:[...], worst_frame_top_timers:[...]}.
	 */
	FString TraceHitchAnalysis(const FInsightsTraceSession& Session, double HitchThresholdMs, const FString& FrameType, int32 TopN, bool& bOutIsError);

	/**
	 * Compare two frame ranges. Timers sorted by absolute delta descending;
	 * positive delta means range B is slower than range A.
	 *
	 * @param SessionA    The trace range A is taken from, and SessionIdA its id.
	 * @param SessionB    The trace range B is taken from: SessionA itself, or another loaded trace,
	 *                    in which case timers are matched by name (timer ids are per trace), the
	 *                    timers of one name add up, a timer without a name matches nothing and is
	 *                    listed as Timer_<id> (<session id>), and the result carries both ids.
	 * @param RangeAStart First range, inclusive start.
	 * @param RangeAEnd   First range, inclusive end.
	 * @param RangeBStart Second range, inclusive start.
	 * @param RangeBEnd   Second range, inclusive end. A range past its trace's frames is an
	 *                    error that names the range and the valid frames, never clamped; the
	 *                    caller rejects negative and inverted ranges.
	 * @param FrameType   "game" (default) or "render".
	 * @param TopN        Maximum timers to return.
	 * @return JSON: {[session_id_a, session_id_b,] frame_type, range_a:{start,end,frame_count,duration_ms},
	 *               range_b:{same}, timers:[{name, total_a_ms, total_b_ms,
	 *               delta_ms, avg_a_ms, avg_b_ms}]}.
	 */
	FString TraceCompareFrames(const FInsightsTraceSession& SessionA, const FString& SessionIdA, const FInsightsTraceSession& SessionB, const FString& SessionIdB, int32 RangeAStart, int32 RangeAEnd, int32 RangeBStart, int32 RangeBEnd, const FString& FrameType, int32 TopN, bool& bOutIsError);

	/**
	 * Time-series values for a counter, LTTB-downsampled to fit context.
	 *
	 * @param CounterName Counter name substring. First match with samples wins;
	 *                    falls back to first name match if none has samples.
	 * @param MaxSamples  Target sample count after downsampling.
	 * @return JSON: {name, group, is_float, total_samples, returned_samples,
	 *               times:[], values:[]}. On counter not found, the error JSON
	 *               also carries {available_count, sample_names:[]} as a hint.
	 */
	FString TraceCounterValues(const FInsightsTraceSession& Session, const FString& CounterName, int32 MaxSamples, bool& bOutIsError);

	/**
	 * Trace regions (named time spans) read from the session's retained region records,
	 * routed through the shared FRegionAnalyzer at load. An unterminated region reports
	 * end_s and duration_s as -1.0 -- the sentinel the CLI `region` record uses, never a
	 * computed value.
	 *
	 * @param StartTime    Window start in seconds; negative = unbounded. Regions OVERLAPPING
	 *                     [StartTime, EndTime] are returned; an unterminated region is treated
	 *                     as extending to the end of the trace for the overlap test.
	 * @param EndTime      Window end in seconds; negative = unbounded.
	 * @param NameFilter   Case-insensitive substring on region name; empty matches all.
	 * @param TopN         Maximum regions (or groups) to return after sorting; 0 or less: all.
	 * @param SortBy       "begin_time" (ascending) or "duration" (descending, the unterminated
	 *                     regions last; groups by total_s).
	 * @param bGroupByName One row per region name instead of one per region: count, how many
	 *                     are unterminated, the total and longest duration, the first begin.
	 * @return JSON: {start_time, end_time, name_filter, sort_by, group_by_name, total_regions,
	 *               matched, returned, regions:[{name, begin_s, end_s, duration_s}]} or, grouped,
	 *               {..., groups:[{name, count, unterminated, total_s, max_s, first_begin_s}]}.
	 *               matched counts the regions that passed the window and name filters, before
	 *               the cap.
	 */
	FString TraceRegions(const FInsightsTraceSession& Session, double StartTime, double EndTime, const FString& NameFilter, int32 TopN, const FString& SortBy, bool bGroupByName, bool& bOutIsError);

	/**
	 * Time-ordered CSV frame numbers decoded from the "Frame" timer's CBOR breadcrumb by
	 * the shared decoder at load -- per frame, no scope key: the CLI csv_frame_number
	 * record's shape. Requires the trace to have been opened with include_csv_frames=true.
	 *
	 * @param StartTime  Window start in seconds; negative = unbounded. Pairs whose time
	 *                   falls INSIDE [StartTime, EndTime] are returned (a point sequence,
	 *                   so no overlap semantics -- contrast trace_regions).
	 * @param EndTime    Window end in seconds; negative = unbounded.
	 * @param MaxSamples LTTB downsample target -- the same capping convention as
	 *                   trace_counter_values (default 500 from the tool schema). At or
	 *                   below the target the full in-window sequence is returned.
	 * @return JSON: {start_time, end_time, total_samples, returned_samples, times:[],
	 *               csv_frames:[]}. Errors: trace not loaded; opened without
	 *               include_csv_frames; trace carries no frame-number data.
	 */
	FString TraceCsvFrames(const FInsightsTraceSession& Session, double StartTime, double EndTime, int32 MaxSamples, bool& bOutIsError);

	/**
	 * GPU busy, wait and idle time of each GPU queue over a time window, from the GpuWork and
	 * GpuWait intervals. Intervals that start in [StartTime, EndTime) count whole.
	 * In a short window busy + wait can be more than the range; idle is then 0.
	 *
	 * @param StartTime  Window start in seconds; negative = the first interval start on any queue.
	 * @param EndTime    Window end in seconds; negative = the range ends at the last interval end
	 *                   on any queue, and no interval start is left out.
	 *                   The range is clamped to the GPU data (the first interval start to the last
	 *                   interval end, on any queue). A window that would end before it starts, or
	 *                   one fully outside the GPU data, is empty (end = start = the nearest data edge).
	 * @return JSON: {range:{start_s, end_s, range_ms}, queue_count, queues:[{name, gpu, type,
	 *               index, work_count, zero_length_work_count, busy_ms, wait_ms, idle_ms,
	 *               busy_pct, wait_pct, idle_pct, avg_busy_ms_per_frame}], warnings}. warnings only
	 *               for GPU data with no GPU time (all values 0): queues without GPU scopes, or no interval
	 *               kept (all in frame 0, or events dropped while loading), with the trace_open warning
	 *               about them, and for dropped events the trace_open warnings that say why.
	 *               Errors: trace not loaded; opened without include_gpu; no GPU queue.
	 */
	FString TraceGpuQueues(const FInsightsTraceSession& Session, double StartTime, double EndTime, bool& bOutIsError);

	/**
	 * GPU time per GPU frame: the union of the frame's GpuWork intervals across queues, and the busiest
	 * queue's busy time. Distributions, frames over budget, per-queue busy and wait time, worst frames.
	 *
	 * @param BudgetMs     GPU budget per frame in ms; a frame counts over budget when its time is above it.
	 * @param bBudgetGiven False when BudgetMs is the default: the answer then warns about it.
	 * @param StartTime    Only frames whose start is at or after this time, in seconds; negative = no limit.
	 * @param EndTime      Only frames whose start is before this time, in seconds; negative = no limit.
	 * @param TopN         Worst frames to list (by union, highest first), 0 or more.
	 * @return JSON: {metric, gpu_frame_count, first_frame_s, last_frame_s, gpu_time_ms, max_queue_busy_ms,
	 *               idle_ms, budget_ms, budget_source, over_budget_count, over_budget_pct,
	 *               max_queue_over_budget_count, max_queue_over_budget_pct, queues:[{name,
	 *               frames_with_work, busy_ms, wait_ms}], top_n, worst_frames:[{gpu_frame, start_s,
	 *               gpu_time_ms, max_queue_busy_ms, span_ms, busy_ms:{<queue>}, wait_ms:{<queue>}}],
	 *               warnings}. Distributions are {min, avg, p50, p95, p99, max}; idle_ms has only
	 *               {min, avg, p50}. With no frame in the range: no first_frame_s, last_frame_s or
	 *               distributions. warnings only when there is at least one.
	 *               Errors: trace not loaded; opened without include_gpu; no GPU queue; no GpuWork (for
	 *               queues without any GPU scope or with no interval kept, the trace_open warning about
	 *               them, and for dropped events the trace_open warnings that say why, joined).
	 */
	FString TraceGpuFrameSummary(const FInsightsTraceSession& Session, double BudgetMs, bool bBudgetGiven, double StartTime, double EndTime, int32 TopN, bool& bOutIsError);

	/**
	 * Whole-trace GPU summary: which GPU data the trace has, the queues' busy time, GPU frame time
	 * stats and frames over budget, and the names of the per-queue GPU counters.
	 *
	 * @param BudgetMs     GPU budget per frame in ms; a frame counts over budget when its time is above it.
	 * @param bBudgetGiven False when BudgetMs is the default: the answer then warns about it.
	 * @return JSON: {gpu_data, configuration, capabilities:{gpu_work, gpu_wait, breadcrumbs,
	 *               rdg_pass_name_scopes, draw_scopes}, queues:[{name, avg_busy_ms_per_frame, busy_pct}],
	 *               gpu_frame_count, first_frame_s, last_frame_s, metric, gpu_time_ms,
	 *               max_queue_busy_ms, budget_ms, budget_source, over_budget_count, over_budget_pct,
	 *               max_queue_over_budget_count, max_queue_over_budget_pct, gpu_counters, warnings}.
	 *               queues and the frame values are the same as trace_gpu_queues and
	 *               trace_gpu_frame_summary with no time arguments. With no GPU queue: only
	 *               {gpu_data:"none", warnings}, not an error; warnings: that there is no GPU data,
	 *               then those of trace_open. gpu_data is "empty" for queues without
	 *               GPU scopes (FGpuData::HasNoGpuScopes), else "available". warnings: those of the
	 *               frame values, then those of trace_open. With no GpuWork: no frame values,
	 *               from gpu_frame_count to max_queue_over_budget_pct. With no frame: no first_frame_s,
	 *               last_frame_s or distributions. warnings only when there is at least one.
	 *               Errors: trace not loaded; opened without include_gpu.
	 */
	FString TraceGpuOverview(const FInsightsTraceSession& Session, double BudgetMs, bool bBudgetGiven, bool& bOutIsError);

	/**
	 * Log message counts by verbosity and top categories.
	 *
	 * @param MinVerbosity Minimum verbosity level to include (e.g. "warning").
	 * @return JSON: {total_messages, by_verbosity:{Fatal, Error, Warning,
	 *               Display, Log, Verbose, VeryVerbose}, min_verbosity,
	 *               filtered_count, top_categories:[{category, count}]}.
	 *               by_verbosity always emits all seven levels (zero for absent).
	 */
	FString TraceLogSummary(const FInsightsTraceSession& Session, const FString& MinVerbosity, bool& bOutIsError);

	/**
	 * Filtered list of log messages.
	 *
	 * @param MinVerbosity Minimum verbosity level to include.
	 * @param Category     Optional category substring filter; "<uncategorized>" matches the
	 *                     messages without a category, as TraceLogSummary labels them.
	 * @param StartTime    Optional start time in seconds (negative = no filter).
	 * @param EndTime      Optional end time in seconds (negative = no filter).
	 * @param MaxMessages  Maximum messages to return.
	 * @return JSON: {min_verbosity, category, start_time, end_time,
	 *               total_matched, returned, messages:[{time, verbosity,
	 *               category, message}]}. time has microsecond precision, as the CLI's log
	 *               records do, so the two can be joined.
	 */
	FString TraceLogMessages(const FInsightsTraceSession& Session, const FString& MinVerbosity, const FString& Category, double StartTime, double EndTime, int32 MaxMessages, bool& bOutIsError);

	/**
	 * Memory-channel sanity check.
	 *
	 * @return JSON: {has_memory_data, alloc_event_count, free_event_count,
	 *               peak_total_bytes, peak_live_allocations, peak_total_bytes_time,
	 *               tag_count, root_heaps:[], tag_paths:[]}.
	 *               Error if trace not loaded, not in memory mode, or no memory data.
	 */
	FString TraceMemoryOverview(const FInsightsTraceSession& Session, bool& bOutIsError);

	/**
	 * Summary of the UObject snapshots in the trace: object and class counts, and the memory those
	 * objects account for, summed across snapshots. Requires trace_open with include_objects=true.
	 */
	FString TraceObjectOverview(const FInsightsTraceSession& Session, bool& bOutIsError);

	/**
	 * Per-class instance counts and memory, summed across the trace's UObject snapshots, ranked.
	 * Requires trace_open with include_objects=true.
	 */
	FString TraceObjectClasses(const FInsightsTraceSession& Session, int32 TopN, const FString& SortBy, const FString& NameFilter, bool& bOutIsError);

	/**
	 * Named individual objects that account for memory in the trace's UObject snapshots, ranked.
	 * Requires trace_open with include_objects=true.
	 */
	FString TraceObjectInstances(const FInsightsTraceSession& Session, int32 TopN, const FString& SortBy, const FString& ClassFilter, const FString& NameFilter, bool& bOutIsError);

	/**
	 * Memory-bytes-over-time. LTTB-downsampled to MaxSamples.
	 *
	 * @param Metric     "max_total_bytes" (default) or "max_live_allocs".
	 * @param MaxSamples Downsample target (default 500).
	 * @param TagFilter  Optional case-insensitive substring on tag full path, identical
	 *                   to TraceMemoryGrowth's TagFilter and the CLI -memtag. Empty = no
	 *                   filtering; non-empty narrows the series to matching allocations
	 *                   (tag-scoped running totals on the same bucket grid) and echoes a
	 *                   tag_filter result key.
	 * @param bIncludeAllocs, bIncludeHeaps, bIncludeSwaps
	 *     Allocation kinds to count: regular allocations, heap blocks, swap entries
	 *     (defaults true / false / false; all false is an error). The unfiltered series
	 *     counts regular allocations only, so asking for heaps or swaps computes the series
	 *     from an allocation query, like a tag filter.
	 */
	FString TraceMemoryTimeline(const FInsightsTraceSession& Session, const FString& Metric, int32 MaxSamples, const FString& TagFilter,
		bool bIncludeAllocs, bool bIncludeHeaps, bool bIncludeSwaps, bool& bOutIsError);

	/**
	 * Allocation query over [time_a, time_b] (+ optional time_c/time_d), grouped by LLM
	 * tag with per-allocation callstack frames. Rule defaults to "AaBf" (growth) but any
	 * IAllocationsProvider::EQueryRule name may be passed (e.g. "AaBCf" for leaks).
	 *
	 * @param bIncludeAllocs, bIncludeHeaps, bIncludeSwaps
	 *     Allocation kinds to count: regular allocations, heap blocks, swap entries
	 *     (defaults true / false / false, as in Insights' Investigation view; all false is
	 *     an error). A heap block contains the allocations made inside it and a swap entry
	 *     is a page of an allocation, so combining kinds counts those bytes twice.
	 */
	FString TraceMemoryGrowth(const FInsightsTraceSession& Session,
		const FString& Rule,
		double TimeA, double TimeB, double TimeC, double TimeD,
		const FString& TagFilter,
		bool bIncludeAllocs, bool bIncludeHeaps, bool bIncludeSwaps,
		int32 TopTagsN, int32 TopCallstacksPerTagN, int32 TimeoutMs,
		bool& bOutIsError);

	/**
	 * Per-package resident memory at a single instant, matching the Insights Memory
	 * "Asset (Package)" view: live allocations at Time (rule aAf), heap/swap excluded,
	 * grouped by each allocation's innermost Asset-metadata Package.
	 *
	 * Complements the tag-based tools: LLM tags cannot attribute memory to a plugin, but
	 * plugin content lives under /PluginName/..., so PackageFilter sums a plugin's cost.
	 * Needs the assetmetadata channel in the capture as well as include_memory=true.
	 *
	 * @param Time          Instant in seconds to report residency at.
	 * @param PackageFilter Optional case-sensitive substring on the package path; empty = all.
	 * @param TopN          Max packages returned, sorted by bytes desc (default 50 when <= 0).
	 * @param TimeoutMs     Hard timeout for the async query (default 60000 when <= 0).
	 */
	FString TraceMemoryByPackage(const FInsightsTraceSession& Session, double Time, const FString& PackageFilter, int32 TopN, int32 TimeoutMs, bool& bOutIsError);

	/** trace_memory_by_package's range arguments, as parsed, before the sample grid is built. */
	struct FPackageSeriesRequest
	{
		/** Range start in seconds; negative means the trace start. */
		double TimeStart = -1.0;

		/** Range end in seconds; negative means the trace end. */
		double TimeEnd = -1.0;

		/** Grid step in seconds. Non-positive falls back to SampleCount, then to a 1s default. */
		double SampleStep = 0.0;

		/** Evenly spaced sample count, consulted only when SampleStep is non-positive. */
		int32 SampleCount = 0;

		/** Exact sample times. Non-empty replaces the grid entirely. */
		TArray<double> ExplicitTimes;

		/** Case-sensitive substring on the package path; empty matches every package. */
		FString PackageFilter;

		/** "package" (default) or "mount" to collapse each path to its leading element. */
		FString GroupBy;

		/** "auto" (default), or "lifetime"/"sampled" to force one enumeration strategy. */
		FString Mode;

		/** Groups summarised in the result; non-positive uses the default. */
		int32 TopN = 0;

		/** Of those, how many carry a per-sample curve; non-positive uses the default 25. */
		int32 SeriesTopN = 0;

		/** Hard timeout for the whole sweep in ms; non-positive uses the default. */
		int32 TimeoutMs = 0;
	};

	/**
	 * The same measurement as TraceMemoryByPackage, evaluated across a time range and
	 * returned as one curve per group instead of one value per call.
	 *
	 * Builds the sample grid and hands it to FInsightsTraceSession::RunPackageMemorySeriesQuery,
	 * whose lifetime pass costs the same whatever the sample count.
	 *
	 * @return JSON: {package_filter, group_by, mode, sample_count, time_start, time_end,
	 *               peak_time, peak_bytes, peak_mb, group_count, scanned_alloc_count,
	 *               matched_alloc_count, elapsed_ms, times:[], total_bytes:[],
	 *               total_alloc_counts:[], warnings:[], groups:[{name, peak_bytes, peak_mb,
	 *               peak_time, peak_alloc_count, has_series, bytes:[]}]}. Groups past
	 *               SeriesTopN omit bytes[] but still carry an exact peak.
	 */
	FString TraceMemoryByPackageSeries(const FInsightsTraceSession& Session, const FPackageSeriesRequest& Request, bool& bOutIsError);

	/**
	 * Async-loading requests from the LoadTimeProfiler provider over a time window -- the
	 * raw data behind Unreal Insights' Asset Loading "Requests" panel. Requires the trace
	 * to have been opened with include_asset_loading=true.
	 *
	 * @param StartTime Window start in seconds (negative = trace start). Requests that were in
	 *                  flight at any time within [StartTime, EndTime] are returned; a request
	 *                  that never finished is in flight until the end of the trace.
	 * @param EndTime   Window end in seconds (negative = trace end).
	 * @param TopN      Max rows after sorting (<= 0 means no limit).
	 * @param SortBy    start_time (default, ascending), serialized_size, duration, or
	 *                  package_count (these three descending; under duration the requests that
	 *                  never finished come last).
	 * @param PackageNameFilter Optional substring; keep only requests with a package whose
	 *                  name contains it, and limit each request's packages[] to matches.
	 * @param MaxPackagesPerRequest Cap on packages[] entries per request (<= 0 omits the field).
	 * @return JSON: {start_time, end_time, sort_by, package_name_filter, total_matched,
	 *               returned, requests:[{id, name, start_time, duration_ms, unterminated,
	 *               package_count, serialized_size, first_package, packages:[{name,
	 *               serialized_size}]}]}. A request that never finished has duration_ms -1
	 *               and unterminated true (as trace_regions reports an open region).
	 */
	FString TraceAssetLoadRequests(const FInsightsTraceSession& Session,
		double StartTime, double EndTime, int32 TopN, const FString& SortBy,
		const FString& PackageNameFilter, int32 MaxPackagesPerRequest,
		bool& bOutIsError);

	/**
	 * Export raw per-event records from the session's currently-open trace by spawning
	 * this same executable as a one-shot CLI child process, with the child's stdout
	 * redirected (raw bytes) into OutputFile. The child IS the CLI byte contract, so no
	 * second emitter exists here.
	 *
	 * @param CliFlags   Pre-validated CLI flag tokens (e.g. "-logger=Counters"); the
	 *                   caller owns argument->flag mapping and rejection of unmapped args.
	 * @param OutputPath Path OutputFile was opened at; echoed in the summary/error JSON.
	 * @param OutputFile Open handle the child's stdout bytes are streamed into; closed
	 *                   before returning so the reported file is complete on success.
	 * @param bOutIsError Set to true on failure (spawn failure, write failure, or a
	 *                   non-zero child exit -- propagated with the child's exit code and
	 *                   stderr diagnostics, never swallowed).
	 * @return JSON: {status, output_path, record_count, bytes_written, exit_code} on
	 *         success; {error, exit_code, stderr, output_path} when the child fails.
	 *         record_count counts newline-terminated lines (JSONL: one record per line;
	 *         CSV: header + rows).
	 */
	FString TraceExportStream(const FInsightsTraceSession& Session,
		const TArray<FString>& CliFlags,
		const FString& OutputPath,
		TUniquePtr<IFileHandle> OutputFile,
		bool& bOutIsError);

	/**
	 * Free a trace session and the memory it holds. Succeeds with nothing to close.
	 *
	 * @param Session      The trace the call works on, or null when there is none.
	 * @param SessionId    Its id; empty when Session is null.
	 * @param CloseSession Frees the session.
	 * @return JSON: {status:"closed", session_id, file, memory_before_bytes, memory_after_bytes, released_bytes},
	 *         or {status:"not_loaded", message, memory_bytes} when there was no trace to close. Memory is the
	 *         process's resident memory (working set on Windows), so in the daemon it includes the
	 *         traces of other conversations.
	 */
	FString TraceClose(const FInsightsTraceSession* Session, const FString& SessionId, TFunctionRef<void()> CloseSession);

	/**
	 * Report the server's version and build, its process, and the trace the call works on.
	 *
	 * @param Session         The trace the call works on, or null when there is none.
	 * @param SessionId       Its id; empty when Session is null.
	 * @param ModeName        "single-process" or "daemon".
	 * @param NumLoadedTraces Traces loaded in the process, of every workspace.
	 * @return JSON: {name, version, protocol_version, changelist, branch, configuration, executable,
	 *         executable_time (UTC, ISO 8601; null if unknown), build_id, mode, process_id, memory_used_bytes,
	 *         memory_peak_bytes, loaded_traces, session_id, trace_file (both null without a trace)}.
	 */
	FString ServerInfo(const FInsightsTraceSession* Session, const FString& SessionId, const TCHAR* ModeName, int32 NumLoadedTraces);

	/**
	 * List loaded traces.
	 *
	 * @param Listings       The traces, in session-id order, with their ids and which one is the caller's current trace.
	 * @param WorkspaceKey   The caller's workspace key, reported as given (empty when the client sent none).
	 * @param bAllWorkspaces Whether the list spans every workspace.
	 * @return JSON: {sessions:[{session_id, file, current, workspace, opened_seconds_ago, project_name, platform,
	 *         duration_seconds, first_frame_s, last_frame_s, covered_s, include_memory, include_asset_loading,
	 *         include_net, include_csv_frames, include_objects, include_verse, include_gpu}], count, all_workspaces,
	 *         workspace, current_session_id (null when the caller has no current trace)}.
	 */
	FString TraceSessions(const TArray<FMcpSessionListing>& Listings, const FString& WorkspaceKey, bool bAllWorkspaces);

} // namespace McpTools
