// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"
#include "VisualLoggerRenderingActorBase.h"

#define UE_API LOGVISUALIZER_API

class UCanvas;

/**
 * Shader-pipeline dispatch surface for SVisualLogger replay + RewindDebugger live replay.
 * Stateless namespace functions; CVar + dispatch state live in VisualLoggerShaderPipeline.cpp.
 * FTimelineDebugShapes stays nested on AVisualLoggerRenderingActorBase since both subclasses hold it as a member.
 * Register/Unregister have header-only no-op fallbacks when UE_DEBUG_VISUALIZER_TOOL_ENABLED is off, so call sites stay unconditional.
 */
namespace UE::VisualLogger::ShaderPipeline
{
#if UE_DEBUG_VISUALIZER_TOOL_ENABLED
	/**
	 * True when vislog.UseShaderPipeline is on AND an IDebugDrawShapeSink implementation is registered.
	 * Gates CreateDebugSceneProxy (returns nullptr on hot path) and the per-frame emitter (takes over).
	 */
	UE_API bool IsEnabled();

	/**
	 * True when the current UDebugDrawService::Draw callback is the editor's hit-proxy refresh pass (off-screen hit-ID rasterization on cursor hover).
	 * Every shader-pipeline submission path bails on it so the line/triangle/label pools do not see doubled volume (and the top-N label cull does not flicker).
	 * Canvas->Canvas->IsHitTesting() misses this case (UDebugDrawService::Draw uses a debug canvas with null HitProxyConsumer).
	 * EngineShowFlags.HitProxies on the SceneView's family is the authoritative signal (set by FEditorViewportClient::Draw).
	 * Null Canvas / SceneView / Family returns false (visible draw cycle).
	 */
	UE_API bool IsHitProxyRefreshPass(const UCanvas* Canvas);

	/**
	 * Per-frame emit of one timeline's cached shapes through the IDebugDrawShapeSink modular feature (same sink DrawDebug helpers and FVisualLogger immediate-render use).
	 * No-op when no implementation is registered (DebugDraw plugin unloaded).
	 * Walks every migrated shape array + the LogEntriesPath polyline; Canvas drives the per-label frustum pre-cull.
	 */
	UE_API void EmitTimeline(const AVisualLoggerRenderingActorBase::FTimelineDebugShapes& Shapes, UCanvas* Canvas);

	/**
	 * Opt this actor into the per-frame "VisLog" UDebugDrawService callback that dispatches each registered source through EmitTimeline.
	 * Subclasses call Register in the ctor (after RF_ClassDefaultObject filtering) and Unregister in the dtor.
	 * Explicit lifecycle (vs TObjectIterator) keeps the dispatch list partial-destruction-safe and O(registered sources) per frame.
	 * Game-thread only; UDebugDrawService::Draw and AActor ctor/dtor all run on GT, so no locking.
	 */
	UE_API void RegisterTimelineSource(AVisualLoggerRenderingActorBase& Source);
	UE_API void UnregisterTimelineSource(AVisualLoggerRenderingActorBase& Source);
#else
	// No-op stubs so subclass ctors/dtors can call Register/Unregister without #if guards.
	inline void RegisterTimelineSource(AVisualLoggerRenderingActorBase& /*Source*/) {}
	inline void UnregisterTimelineSource(AVisualLoggerRenderingActorBase& /*Source*/) {}
#endif // UE_DEBUG_VISUALIZER_TOOL_ENABLED
}

#undef UE_API
