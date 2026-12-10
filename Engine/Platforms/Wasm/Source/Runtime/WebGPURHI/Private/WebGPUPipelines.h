// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The pipeline cache: the key, the cache, async creation, statistics and the pipeline log, behind
// two calls the draw and dispatch paths make.

#pragma once

#include "WebGPUBindGroups.h"

namespace UE::WebGPU
{
	struct FCachedPipeline
	{
		WGPURenderPipeline Render = nullptr;
		WGPUComputePipeline Compute = nullptr;
		WGPUBindGroupLayout Layouts[2] = { nullptr, nullptr };
		bool bNeedsZeroStream = false;
		uint32 UsedStreamMask = 0;   // the vertex streams the pipeline's layout reads: a draw binds only these
		bool bPending = false;   // an async render pipeline still compiling (its draws are skipped)
		bool bWanted = false;    // a draw was skipped while it compiled (WebGPUWantedRenderPipelines counts these)
		bool bPrewarm = false;   // UE 5.9: made by the prewarm (a failure leaves the cache instead of blocking the draw)
		bool bUnboundPrewarm = false;   // made by a prewarm with unbound layouts (a PSO cache entry): counted once a draw uses it
		bool bDrawn = false;            // a draw has used it (set for bPrewarm pipelines only: WebGPUPrewarmStats counts them)
		bool bFailed = false;    // its creation failed validation, or it was never created (a compute shader over the device's
		                         // workgroup size limits): its draws and dispatches are skipped (WebGPUPipelines.cpp MarkFailed)
		bool bSyncRecorded = false;   // -WebGPUPipelineRecord: a record of it carries "sync" (a use that could not wait for it)
		uint32 RecordedBackBufferTargets = 0;   // -WebGPUPipelineRecord: the back-buffer targets its records marked ("bb")
	};

	/** The render pipeline for the context's graphics state and pass, from the cache or created now (async: Cached->bPending
	 *  until it compiles; the caller skips the draw meanwhile) */
	FCachedPipeline* FindOrCreateRenderPipeline(const FGraphicsPipelineStateInitializer& Init, FWebGPUShaderData* VS, FWebGPUShaderData* PS, const FStageGroup (&Groups)[2],
		WGPUIndexFormat StripIndexFormat = WGPUIndexFormat_Undefined);   // An indexed draw's index format (strip topology needs it)

	/** Executor: the open render pass's draws must not be skipped (it draws into a cube texture: the one-time sky and reflection
	 *  captures keep what they render; or the engine times it with timestamp queries, as the GPU benchmark does), so their
	 *  pipelines are made synchronously; automation tests are treated the same way */
	extern bool GPassMustDraw;

	/** Executor: the open render pass draws into a cube texture (GPassMustDraw's reason that holds on any player's machine, which a
	 *  pipeline record marks as "sync") */
	extern bool GPassKeptFrame;

	/** Executor: open kept-work scopes (GRHIKeptWorkScopeHook, RHI.h: a scene capture rendered once); their draws must not be
	 *  skipped either */
	extern int32 GKeptWorkDepth;

	/** GRHIKeptWorkScopeHook while this RHI runs: counts the scope on the executor, in the order of the context's commands */
	void KeptWorkScopeHook(bool bBegin);

	/** The compute pipeline for a shader and its bind group layout */
	FCachedPipeline* FindOrCreateComputePipeline(FWebGPUShaderData* CS, const FStageGroup& Group);
}
