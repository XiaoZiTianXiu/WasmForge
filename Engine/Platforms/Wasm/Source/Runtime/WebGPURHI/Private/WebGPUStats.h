// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Draw submission counters and the submission levers' switches.
//
// -WebGPUStats=N logs a WEBGPU_FRAME line every N render frames with per-frame means: draws, wgpu calls by kind, bind
// groups created and reused, ring and uniform buffer traffic, the executor's time in draw closures, and the latency from
// each queue submit to its onSubmittedWorkDone callback. Off (no counting, no timing) without the switch.
//
// -WebGPUSubmit=<list> picks the levers (comma-separated; default "all"): ring (one queue write per ring chunk at submit
// instead of one per allocation), state (skip vertex and index buffer and bind group sets that change nothing), bgcache
// (bind groups cached across draws and frames, uniform bindings on dynamic offsets), ubring (single-frame uniform buffers in
// one ring instead of a buffer each; needs bgcache for its bind groups to last), ubinplace (a multi-frame uniform buffer's
// update written in place when no draw of the submission being recorded binds it), srt (resources bound through uniform
// buffers read from the buffers' tables at bind time, not copied into the stage's binding maps each draw), fold (stream
// sources and shader parameters travel inside the next draw's or dispatch's closure: one closure a draw, not about eight),
// merge (a render pass that only loads the attachments the open pass has, with nothing in between, continues that pass: the
// HUD's back-buffer passes were one load and store of the whole target each), ubbatch (the uniform ring's slots written
// since the last submit go up in one queue write per contiguous run, at the submit: they were one write each), vbarena
// (small volatile vertex and index buffers, FBatchedElements' MeshElements, are ranges of one arena buffer whose written
// range goes up in one queue write at the submit: each was a buffer created, written and destroyed every frame), pipekey
// (a draw whose pipeline key inputs match the last draw's reuses its key, skipping the key's CRCs), stageskip (a stage
// whose shader and bound sources are those of its last draw reuses that draw's group and bind group, re-reading only the
// dynamic offsets; -WebGPUStageCheck also builds it and logs a difference), qarena (WebGPUPrivate.h:
// executor closures stored in place, not heap-allocated), ubsame (a uniform buffer update with the
// constants it already holds writes nothing).
// "none" is the old path.

#pragma once

#include "WebGPUContext.h"
#include <atomic>

namespace UE::WebGPU
{
	enum class EStat : uint8
	{
		// Executor (browser main thread)
		Draws, DrawsSkipped, Dispatches, Passes, Submits,
		BindGroupsCreated, BindGroupsReused, BindGroupSets, BindGroupSetsSkipped,
		PipelineSets, VertexBufferSets, VertexBufferSetsSkipped, IndexBufferSets, IndexBufferSetsSkipped,
		RingAllocs, RingBytes, RingWrites,
		UniformBuffersCreated, UniformBuffersInPlace, UniformBuffersSame, UniformBufferBytes, BufferWrites, ZeroStandins, PaddedCopies,
		DrawMicros, GroupMicros,
		PassesDrawless, ClearsFolded, ClearPasses,   // lazy clear
		ComputePasses, DispatchesMerged, DispatchesIndirect, DrawsIndirect,   // compute pass merge (Dawn validates each indirect call with its own dispatch)
		GatherCopies, GatherBytes,   // arrays copied into the gather binding of compute stages over the storage buffer limit
		// Render thread
		Commands, ShaderParameterCalls, UniformBufferFills, PassesMerged, StageSame, StageSameButOffsets, StageBuilt, StageSkipped,
		BuffersCreated, TexturesCreated, ViewsCreated, SubmitResources, SubmitResourcesMax,
		SubmitViewSubresources, SubmitTextureSubresources, Scopes, ScopeViewSubresources, StagingCopies,
		IndirectPasses, IndirectPassArgBuffers,
		// Render bundles and stable uniform slots (executor; WebGPURenderBundles.h, WebGPUBindGroups.cpp)
		BundleSegments, BundleDirectDraws, BundleDraws, BundleExecutes, BundlesCreated, BundlesDropped,
		SlotAllocs, SlotFallbacks, SlotReplaced, SlotWritesSkipped, SlotBytes, SlotWrites,
		// Depth-stencil copies that draws sample (executor; WebGPUDepthAspectCopy.h): copies made, their bytes, and stand-in
		// bindings put into built bind groups for a texture the open pass writes as its depth target (a built group can serve
		// many draws), and forced passes kept apart from the open pass only because their own begin refreshes the copy
		DepthCopies, DepthCopyBytes, DepthStandIns, ForcedMergesRefused,
		Num
	};

	struct FSubmitStats
	{
		static bool Enabled() { return Interval() > 0; }
		static int32 Interval();

		static void Add(EStat Stat, uint64 Value = 1)
		{
			if (Enabled())
			{
				Counters[uint8(Stat)].fetch_add(Value, std::memory_order_relaxed);
			}
		}

		/**
		 * Executor: one upload's source and size for the WEBGPU_UPLOADS line (the costliest sources by bytes since the last
		 * line; the name is built only while the counters are on)
		 */
		template <typename TNameFunc>
		static void NoteUpload(TNameFunc&& Name, uint64 Bytes)
		{
			if (Enabled())
			{
				AddUpload(Name(), Bytes);
			}
		}
		static void AddUpload(const FString& Name, uint64 Bytes);

		/** Executor, while the counters are on: a buffer or texture view the submission being recorded uses (counted once a submission) */
		static void NoteResource(const void* Handle)
		{
			if (Handle && Enabled())
			{
				AddResource(Handle);
			}
		}
		static void AddResource(const void* Handle);

		/**
		 * Executor: a texture view's subresource count (its mips x layers x aspects) and its texture's, so the counters can weigh
		 * views the way Dawn tracks them (per subresource, per usage scope)
		 */
		static void RegisterView(const void* View, uint32 ViewSubresources, uint32 TextureSubresources);
		/** Executor, counters on: one usage scope (a dispatch, or a render pass at its end) over the views it bound */
		/** Executor, counters on: an indirect draw from this args buffer (Dawn rewrites indirect draws per render pass, one batch per args buffer) */
		static void NoteIndirectDraw(const void* ArgsBuffer);
		/** Executor: the render pass ended; counts it if it held indirect draws */
		static void EndIndirectPass();
		static void BeginScope();
		static void EndScope();

		/** Executor, right after a queue submit: times it to its onSubmittedWorkDone callback */
		static void OnSubmitted();

		/** Executor, at each submit of the context: logs the line every Interval() render frames */
		static void MaybeReport();

		static std::atomic<uint64> Counters[uint8(EStat::Num)];
	};

	/**
	 * Accumulates the scope's microseconds into a counter (only when the counters are on). Times 1 scope in 16 and counts it
	 * 16 times: a clock read is a JS call in the browser, and timing every draw cost more than the draws
	 */
	struct FScopedStatMicros
	{
		static bool Sample(EStat Stat)
		{
			static uint32 Count[uint8(EStat::Num)] = {};   // one per stat: nested scopes of one shared counter split its parity
			return FSubmitStats::Enabled() && (Count[uint8(Stat)]++ & 15) == 0;
		}
		explicit FScopedStatMicros(EStat InStat) : Stat(InStat), Start(Sample(InStat) ? FPlatformTime::Seconds() : 0.0) {}
		~FScopedStatMicros()
		{
			if (Start > 0.0)
			{
				FSubmitStats::Add(Stat, uint64((FPlatformTime::Seconds() - Start) * 1.0e6) * 16);
			}
		}
		EStat Stat;
		double Start;
	};

	/** -WebGPUSubmit levers */
	struct FSubmitLevers
	{
		bool bRingBatch = true;
		bool bStateFilter = true;
		bool bBindGroupCache = true;
		bool bUniformRing = true;
		bool bUniformInPlace = true;
		bool bDirectTables = true;
		bool bFoldState = true;
		bool bMergePasses = true;
		bool bSkipSameUniforms = true;
		bool bBatchUniformRing = true;
		bool bVolatileArena = true;
		bool bPipelineKeyMemo = true;
		bool bClosureLog = true;
		bool bStageSkip = true;   // read by the executor itself (WebGPUDevice.cpp); here for the levers line
		bool bMergeComputePasses = false;   // Consecutive dispatches share one compute pass (off by default: it measured no gain)
		bool bLazyClears = true;   // Passes begin at their first draw; draw-less passes' clears fold into the next load
	};
	const FSubmitLevers& SubmitLevers();
}
