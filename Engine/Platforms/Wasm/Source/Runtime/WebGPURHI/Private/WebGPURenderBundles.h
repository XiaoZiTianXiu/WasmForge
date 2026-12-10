// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Render bundles (r.WebGPU.RenderBundles): the draw commands of an open render pass are recorded as a segment of plain words
// instead of being encoded at once. A segment ends at any pass-level command (viewport, scissor, stencil reference, blend
// constant, occlusion query, indirect draw, the pass's end). A segment seen again within two frames is recorded once into a
// GPURenderBundle; from then on it replays with one executeBundles, which the implementation validates once instead of per
// command. Other segments are encoded into the pass as they were recorded (the same commands, only later). Off, every call
// below goes straight to the pass.
//
// Bundles fix their dynamic offsets and buffer offsets, so they repeat only when those repeat from frame to frame: single-frame
// uniform buffers take stable per-layout slots for that (r.WebGPU.StableUniformSlots, WebGPUBindGroups.cpp).

#pragma once

#include "WebGPUContext.h"

namespace UE::WebGPU
{
	/** r.WebGPU.RenderBundles, read at each pass's begin */
	bool RenderBundlesEnabled();

	/**
	 * Executor: a render pass began on Exec().Pass. Recording runs for it when bEligible (the switch is on and the pass's
	 * attachments are those the pipelines are made for) and, for a pass that attaches depth or stencil read-only, when
	 * r.WebGPU.RenderBundles.ReadOnlyPasses allows it (1, or -1 once the device check found a bundle's read-only flags
	 * honoured). While it is -1, the first eligible pass on a device starts that check (once per device; 0 and 1 start
	 * none). The bundle encoder takes the pass's formats and read-only flags
	 */
	void BundlePassBegan(bool bEligible, bool bDepthReadOnly, bool bStencilReadOnly, const FString& PassName);
	/** Executor: the open pass ends (before wgpuRenderPassEncoderEnd): its segment is encoded and recording stops */
	void BundlePassEnding();
	/** Executor: a pass-level command follows: the open segment is encoded first */
	void BundleBreak();
	/** Executor: the open pass records segments (stencil reference and blend constant then follow BundleDrawBegin) */
	bool BundlePassRecording();

	/**
	 * Executor, at the start of every draw's state (PrepareDraw, the pass open): applies the stencil reference and blend constant
	 * the draw runs under when they changed (a segment break)
	 */
	void BundleDrawBegin();

	/** Executor: the draw that follows is encoded straight into the pass (indirect draws); the segment before it is encoded first */
	struct FBundleDirectScope
	{
		FBundleDirectScope();
		~FBundleDirectScope();
	};

	// The draw path's commands: into the open segment while one records, otherwise into the pass
	void PassSetPipeline(WGPURenderPipeline Pipeline);
	/** bCacheable false: the group is released at the next submit (not from the bind-group cache), so no bundle may keep it */
	void PassSetBindGroup(uint32 GroupIndex, WGPUBindGroup BindGroup, size_t OffsetCount, const uint32* Offsets, bool bCacheable);
	void PassSetVertexBuffer(uint32 Slot, WGPUBuffer Buffer, uint64 Offset, uint64 Size);
	void PassSetIndexBuffer(WGPUBuffer Buffer, WGPUIndexFormat Format, uint64 Offset, uint64 Size);
	void PassDraw(uint32 VertexCount, uint32 InstanceCount, uint32 FirstVertex, uint32 FirstInstance);
	void PassDrawIndexed(uint32 IndexCount, uint32 InstanceCount, uint32 FirstIndex, int32 BaseVertex, uint32 FirstInstance);

	/** Executor: a pipeline, bind group, buffer, view or sampler handle is being released: bundles that use it are dropped */
	void ForgetBundlesUsing(const void* Handle);
	/** Executor, right after a queue submit: releases the bundles dropped before it */
	void BundlesAfterSubmit();
	/** Executor, at each RHI frame end: ages and evicts unused bundles */
	void BundlesFrameEnd();

	/** WebGPUCommands.cpp: forgets what the open pass has bound (a bundle's execution clears it) */
	void ResetPassBindingState();

	/**
	 * WebGPUCommands.cpp: what the open pass has bound as far as the draw path's redundant-set filter knows (a later draw skips
	 * setting what this holds). A segment starts with it as its preamble: a bundle replays the preamble first (a bundle starts
	 * with nothing bound), direct encoding skips it (the pass has it)
	 */
	struct FPassBindingState
	{
		WGPURenderPipeline Pipeline = nullptr;
		WGPUBindGroup Groups[2] = {};
		bool bGroupCacheable[2] = { true, true };
		TArray<uint32, TInlineAllocator<8>> Offsets[2];
		struct FVertex { WGPUBuffer Buffer = nullptr; uint64 Offset = 0; } Vertex[MaxStreams + 1];
		WGPUBuffer Index = nullptr;
		WGPUIndexFormat IndexFormat = WGPUIndexFormat_Undefined;
		uint64 IndexOffset = 0;
	};
	void GetPassBindingState(FPassBindingState& Out);

	/**
	 * The RHI's console-line helper. The line is logged at Display, so the log file gets it wherever LogWebGPU logs Display.
	 * - Web: one text line on the browser's console in every build, or one JSON record under -stdout -JsonStdOut when
	 *   LogWebGPU logs Display. With engine stdio, a Display line of an active category reaches the console once by every
	 *   route (GWarn's echo without -stdout, the -stdout device with it); where none prints it (Test and Shipping without
	 *   logging, LogWebGPU set below Display, no engine stdio) it is printed to the console directly, in the log line's form.
	 * - Other platforms: one Display log line, which reaches a console only where LogWebGPU logs Display.
	 * Any thread
	 */
	void PrintConsoleLine(const FString& Line);
}
