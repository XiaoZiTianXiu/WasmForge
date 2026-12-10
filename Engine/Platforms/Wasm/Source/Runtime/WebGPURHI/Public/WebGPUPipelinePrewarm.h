// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Pipeline prewarm and record. The game's Wasm driver reads a
// recorded list (-WebGPUPipelineRecord makes the RHI keep one) and, as soon as the shader library is open, asks for each
// render pipeline here, so the browser compiles them during the map load instead of at their first draws.

#pragma once

#include "CoreMinimal.h"
#include "RHIResources.h"

/** One recorded render pipeline, rebuilt by the game: the shaders (from the shader library by hash), the states and the
 *  vertex declaration (RHICreate*), and the pass it was drawn in */
struct FWebGPUPrewarmDesc
{
	FGraphicsPipelineStateInitializer Init;    // BoundShaderState, BlendState, RasterizerState, DepthStencilState, PrimitiveType
	/** WGPUTextureFormat values, as recorded, but for the targets the record marks as the back buffer ("bb"), which the game's
	 *  replay gives this device's back-buffer format (WebGPUBackBufferFormat) */
	TArray<uint32, TInlineAllocator<8>> ColorFormats;
	uint32 DepthFormat = 0;                    // WGPUTextureFormat, 0 for none
	uint32 SampleCount = 1;
	uint32 Signatures[2] = { 0, 0 };           // the recorded bind-group layout signatures (vertex, pixel)
	/** The recorded layouts' entries, 12 integers each (WebGPUPipelines.cpp LayoutEntryWords): a stage whose layout built
	 *  with nothing bound differs from the record (bound depth or unfilterable textures) is made from these instead. A
	 *  line whose recorded layout is stale on this device is skipped instead (WebGPUPipelines.cpp StaleRecordedLayout: a
	 *  multisampled float entry, dynamic offsets other than this device's, checked entry by entry, or more storage buffers
	 *  than it allows per stage) */
	TArray<uint32> LayoutWords[2];
	/** Each stage's storage texture formats as recorded ("storage" in the warm-list line: (binding, WGPUTextureFormat)
	 *  pairs); they pick the module variant, as for compute. Empty for a list recorded before them */
	TArray<TPair<uint32, uint32>> StorageFormats[2];
	/** A pipeline from the engine's PSO cache (.upipelinecache), which holds no bind-group layouts: each stage takes the layout
	 *  its shader gives with nothing bound, and Signatures, LayoutWords and StorageFormats are not read. A draw that binds
	 *  otherwise (depth or unfilterable textures) has another key and makes its own pipeline, so such an entry can only waste
	 *  a compile, never change a draw. A stage with a storage texture (whose format only a binding gives) skips the entry */
	bool bUnboundLayouts = false;
};

#define WEBGPU_HAS_UNBOUND_PREWARM 1   // FWebGPUPrewarmDesc::bUnboundLayouts and WebGPUTextureFormatFor

/** The WGPUTextureFormat (as uint32) the RHI gives a texture of this pixel format and these creation flags (TexCreate_SRGB
 *  picks the sRGB format where there is one), so a PSO cache's render target and depth formats name the pass formats a draw
 *  has; 0 (undefined) for PF_Unknown and formats the device has no texture format for */
WEBGPURHI_API uint32 WebGPUTextureFormatFor(EPixelFormat Format, ETextureCreateFlags Flags);

/** Queues the pipeline's async creation on the executor (counted in r.WebGPU.PendingPipelines while it compiles). Skipped,
 *  for the reasons WebGPUPipelines.cpp's prewarm checks in turn and counted in WebGPUPrewarmStats' skipped count, when it
 *  cannot be made as recorded on this device: among them a recorded layout stale on this device (LayoutWords) */
WEBGPURHI_API void WebGPUPrewarmRenderPipeline(const FWebGPUPrewarmDesc& Desc);

#define WEBGPU_HAS_COMPUTE_PREWARM 1   // the game's driver builds its compute replay only against an engine with this

/** One recorded compute pipeline: the shader (from the shader library by hash), its bind
 *  group's signature and layout entries (12 integers each) and the storage texture formats it was dispatched with */
struct FWebGPUComputePrewarmDesc
{
	FComputeShaderRHIRef Shader;
	uint32 Signature = 0;
	/** The recorded layout's entries: a line whose layout is stale on this device is skipped, by the rule
	 *  FWebGPUPrewarmDesc::LayoutWords gives */
	TArray<uint32> LayoutWords;
	TArray<TPair<uint32, uint32>> StorageFormats;   // (binding, WGPUTextureFormat)
};

/** Queues the compute pipeline's async creation on the executor (r.WebGPU.PendingComputePipelines while it compiles); a
 *  dispatch that needs it before it is ready creates it synchronously (counted as late). Skipped when the shader has no
 *  code or its recorded layout is stale on this device (LayoutWords); the lines skipped for their dynamic offsets are in
 *  WebGPUPrewarmStats' line. A shader over the device's workgroup size limits is not created, and one that fails is not
 *  created again: either is kept marked, its dispatches are skipped, and the first dispatch that needs it tells the page */
WEBGPURHI_API void WebGPUPrewarmComputePipeline(const FWebGPUComputePrewarmDesc& Desc);

/** -WebGPUPipelineRecord: the JSON lines recorded since the last call: one when the RHI first meets a render or compute
 *  pipeline (also a compute pipeline over this device's workgroup limits, which it does not make, for devices that can),
 *  one more for a render pipeline a skippable draw made when a later use cannot wait for it ("sync":1), and a
 *  {"compiled","ms"} timing line when an asynchronous render pipeline finishes compiling */
WEBGPURHI_API void WebGPUTakeRecordedPipelines(TArray<FString>& OutLines);

/** Render prewarms queued, created (a new cache entry) and skipped (WebGPUPrewarmRenderPipeline), and of those created how
 *  many a draw has asked for so far, with the render pipelines draws created themselves ("WebGPU prewarm use"). The log line counts on
 *  their own the render and compute lines skipped for dynamic offsets other than this device's, each once whatever else
 *  skips it, of the lines that have run (all those handed over once WebGPUPendingPrewarms() is 0). It also counts the
 *  entries with unbound layouts (bUnboundLayouts): queued, created, skipped for a storage texture, and how many of the
 *  pipelines they created a draw has used so far (the rest were compiled for nothing); and the compute prewarms (queued,
 *  created, ready before their dispatch, late, skipped) */
WEBGPURHI_API void WebGPUPrewarmStats(int32& OutQueued, int32& OutCreated, int32& OutSkipped);

/** Render and compute pipelines still compiling asynchronously, readable from any thread. The cvars
 *  r.WebGPU.PendingPipelines and r.WebGPU.PendingComputePipelines are references the RHI writes directly, so a game-thread
 *  GetInt() returns their registration value (0), not the count: a game-side reader gets 0 */
#define WEBGPU_HAS_PENDING_COUNTS 1
WEBGPURHI_API int32 WebGPUPendingRenderPipelines();
WEBGPURHI_API int32 WebGPUPendingComputePipelines();
/** Prewarms handed over (WebGPUPrewarmRenderPipeline, WebGPUPrewarmComputePipeline) that have not run yet: on their way to
 *  the executor, waiting for a slot (r.WebGPU.PrewarmMaxInFlight) or running; readable from any thread. Read before the two
 *  pending counts: with all three at 0, every prewarm handed over has run, its pipeline has compiled and WebGPUPrewarmStats
 *  counts it (a prewarm's work and each creation callback lower their count last, after the counts and the cache entry
 *  they fill) */
#define WEBGPU_HAS_PENDING_PREWARMS 1
WEBGPURHI_API int32 WebGPUPendingPrewarms();

/** Render pipelines still compiling that a draw has asked for (and skipped); prewarm compiles nobody has drawn yet are
 *  not among them. The loading cover waits for these instead of every pending one */
#define WEBGPU_HAS_WANTED_COUNTS 1
WEBGPURHI_API int32 WebGPUWantedRenderPipelines();
/** Draws skipped so far because their pipeline was still compiling (the game counts those after the cover's lift) */
WEBGPURHI_API int32 WebGPUDrawsSkippedPending();
/** The RHI's blocking waits since the last summary (a count and ms for each EWebGPUWait kind, then the executor, lag and
 *  drain fields, as FWebGPUWaitStats::TakeSummary prints them), as the viewport's "end drawing viewport" lines print them; taking it
 *  resets them. For the game's start-up diagnostics (the cold gap before the loading movie finishes) */
#define WEBGPU_HAS_WAIT_SUMMARY 1
WEBGPURHI_API FString WebGPUTakeWaitSummary();
/** The WGPUTextureFormat of the back buffer (the browser's preferred canvas format, rgba8unorm on Linux Chrome; bgra8unorm with
 *  -WebGPUCanvasBGRA and natively), so a warm list recorded with one format maps its back-buffer
 *  pipelines to the running one: a record marks the targets that were the back buffer ("bb", a mask by target index) and
 *  WasmPipelinePrewarm.cpp gives them this format. Its first call can wait for the executor: not from the executor */
#define WEBGPU_HAS_BACKBUFFER_FORMAT 1
WEBGPURHI_API uint32 WebGPUBackBufferFormat();
