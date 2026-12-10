// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Timestamp and occlusion queries.

#pragma once

#include "WebGPUContext.h"

namespace UE::WebGPU
{
	/**
	 * GPU time per pass from WebGPU's pass timestamp writes (the timestamp-query feature;
	 * Chrome quantizes the values to 100 us unless its developer features are on). Each submission's passes get slot pairs in
	 * one query set shared by every submission (written from slot 0, checked once before any pass writes it) and are resolved
	 * into a readback buffer from a small pool; the values are read back with an async map, and a WEBGPU_GPU line every N render
	 * frames gives GPU ms per frame and the passes that cost most. A submission finding no free readback buffer, or the query
	 * set not checked yet, goes untimed; a query set the browser cannot back turns pass timing off (and dynamic resolution).
	 * The GPU ms per frame (gpu_ms) are the time covered by the frame's usable passes (a begin other than 0 and an end after
	 * it), so time that several passes' spans share counts once. A WEBGPU_SPANS line after each WEBGPU_GPU line gives the same
	 * frames as the sum of the passes' begin-to-end times (span_ms, the value published before; above gpu_ms where spans
	 * overlap or a begin was not written) and the part of gpu_ms that lies before the latest pass end kept for the last closed
	 * frame that had a usable pass (overlap_ms). A frame keeps at most 8,192 usable passes, and one with more is untimed.
	 * A pass that begins no later than the first pass of the frame before is not timed by its own begin (on an Intel Arc A770
	 * in Chrome and Edge the begin timestamp kept one value while the end advanced, UE-413256): its frame, and the frame before
	 * when that one read the same begin, are untimed. After 3 such frames in a row (logged once) the RHI stops using begin
	 * timestamps: each timed submission opens with an empty anchor pass and a pass is timed from the latest end timestamp
	 * before it in its submission to its own end. -WebGPUTestStuckBeginTimestamp (not Shipping) makes every begin read the
	 * first begin read back, to test it.
	 */
	bool TimestampsEnabled();

	/** Any thread: whether -WebGPUTimestamps or a GPU frame time request asked for them (TimestampsEnabled also needs the device's feature and a query set not proven unusable, executor only) */
	bool TimestampsRequested();

	/** Any thread: whether the WEBGPU_GPU line was asked for (passes are named only then) */
	bool TimestampLogRequested();

	/** Executor, at a pass's begin: the timestamp writes for it, or nullptr when not timing */
	const WGPUPassTimestampWrites* NextPassTimestamps(const TCHAR* Name);

	/** Executor, before the context's encoder finishes: resolves this submission's timestamps into its readback buffer */
	void ResolveTimestamps(WGPUCommandEncoder Encoder);

	/** Executor, after the context's submit: maps the readback buffer; logs the line every N frames */
	void OnTimestampsSubmitted();
	/** Executor: render frame Frame was presented; timestamp sets submitted after it belong to Frame + 1 */
	void OnFramePresented(uint64 Frame);

	/**
	 * -WebGPUGPUTime keeps the pass timestamps on without the WEBGPU_GPU line; it, r.WebGPU.GPUFrameTime (1 by default, every tier) or
	 * r.DynamicRes.OperationMode above 0 requests a GPU frame time (it does not depend on GSupportsTimestampRenderQueries).
	 * LastGPUFrameMs gives the value last published: the time covered by the usable passes read back for one frame (overlapping spans count once; 0 if
	 * sets were read back and none of their passes is usable; the dynamic resolution heuristic's estimate is then infinite, which sends it towards its
	 * upper limit). A frame publishes when the first readback of a later frame closes it while a GPU frame time is requested, unless one of its
	 * submissions went untimed, it has more usable passes than MaxFrameSpans, a pass of it has a stale begin (TimestampsEnabled), or it began in an
	 * ended timing epoch; then, and for a frame without any
	 * timed pass, the last value stays. Passes whose timestamps are lost unseen (for example a failed readback, a pass past MaxTimedPasses, passes before
	 * timing was on) are left out: the frame publishes what was read. Any thread; negative until a frame publishes (from the start and after timing
	 * restarts), while no GPU frame time is requested, and once the query set proves unusable. Read by RHIEndFrame for the GPU profiler (FFrameTime).
	 */
	bool GPUFrameTimeRequested();
	double LastGPUFrameMs();

	/**
	 * The engine's timestamp queries (RQT_AbsoluteTime; GSupportsTimestampRenderQueries is set on the desktop tier when the
	 * device has the timestamp-query feature, WebGPUDevice.cpp; the GPU frame time above does not use them). WebGPU writes timestamps only at pass boundaries: a query ended outside a render pass is an
	 * empty compute pass that writes its beginning timestamp, and one ended inside a render pass takes the timestamp written
	 * right after that pass. Each submission's timestamps are resolved before the submit and read back with an async map, as
	 * for the occlusion queries; the values (nanoseconds) land in the queries in microseconds, the engine's unit.
	 */
	bool EngineTimestampsSupported();

	/** Executor: writes the query's timestamp at this point of the command stream (Generation is the query's end it belongs to) */
	void EndTimestampQuery(FWebGPURenderQuery* Query, uint32 Generation);

	/** Executor (WebGPUCommands.cpp): whether the engine's render pass is open, begun or still lazy */
	bool InsideRenderPass();

	/** Executor, right after a render pass ended (WebGPUCommands.cpp): writes the timestamps of the queries ended inside it */
	void OnRenderPassClosed(WGPUCommandEncoder Encoder);

	/** Executor, at the engine's render pass end: whether a timestamp query was ended inside the pass (its timestamp waits) */
	bool TimestampsPendingInPass();

	/** Executor, at RHI shutdown (before the device is released): the timestamp sets and their query references */
	void ReleaseTimestampQueries();

	/**
	 * Executor, at a render pass's begin: whether the engine is measuring with timestamp queries (one ended in this
	 * submission or still being read back). Such a pass draws everything, also while its pipelines compile.
	 */
	bool TimestampMeasurementOpen();

	/**
	 * Occlusion queries on WebGPU occlusion query sets (r.AllowOcclusionQueries). A render pass gets this submission's set
	 * once the engine has made an occlusion query; each query takes a slot of it, the set is resolved before the submit and
	 * read back with an async map, and the result lands in the query. RHIGetRenderQueryResult never blocks (the browser
	 * cannot): a result not back yet is "no result", which the renderer treats as visible. Browsers return the results 4-6
	 * frames after the submit, so the renderer buffers up to 8 frames of queries on this platform.
	 */

	/** Executor, at a render pass's begin: the occlusion query set for it, or nullptr */
	WGPUQuerySet NextPassOcclusionSet();

	/** Executor, at a render pass's end */
	void OnRenderPassEnded();

	/** Executor: begin and end one occlusion query in the open pass (Generation is the query's begin it belongs to) */
	void BeginOcclusionQuery(FWebGPURenderQuery* Query, uint32 Generation);
	/** Executor: begins a render pass that is still lazy (WebGPUCommands.cpp) */
	void BeginPendingLazyPass();
	void EndOcclusionQuery(FWebGPURenderQuery* Query);

	/** Executor, before the context's encoder finishes, and after its submit (like the timestamps) */
	void ResolveOcclusion(WGPUCommandEncoder Encoder);
	void OnOcclusionSubmitted();
	/** Executor, at RHI shutdown (before the device is released): the occlusion sets and their query references */
	void ReleaseOcclusionQueries();

	/** Executor, with the -WebGPUStats line: a WEBGPU_OCCLUSION line with this window's query counters, per frame */
	void ReportOcclusion(uint32 Frame, uint32 Frames);
}
