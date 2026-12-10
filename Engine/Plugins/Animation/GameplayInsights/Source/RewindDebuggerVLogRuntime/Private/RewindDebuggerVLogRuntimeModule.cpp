// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerVLogRuntimeModule.h"
#include "Modules/ModuleManager.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
#include "Features/IModularFeatures.h"
#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED

void FRewindDebuggerVLogRuntimeModule::StartupModule()
{
#if UE_DEBUG_RECORDING_ENABLED
	IModularFeatures::Get().RegisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &VLogExtension);
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// FVisualLogger lives in the Engine module and starts with no sinks; this is the canonical registration point.
	// FImmediateRenderSink::DrawLabel routes to UE::DebugDraw::EnqueueLabel (DebugDraw plugin) so the label pool, top-N cull, and drain
	// are owned end-to-end by the DebugDraw plugin - this module only contributes the per-shape macro dispatch.
	IModularFeatures::Get().RegisterModularFeature(IVisualLoggerImmediateRenderSink::GetModularFeatureName(), &ImmediateRenderSink);
#endif // UE_DEBUG_RENDERING_ENABLED
}

void FRewindDebuggerVLogRuntimeModule::ShutdownModule()
{
#if UE_DEBUG_RECORDING_ENABLED
	IModularFeatures::Get().UnregisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &VLogExtension);
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// FVisualLogger outlives this module on shutdown; unregister the sink before our member destructs.
	IModularFeatures::Get().UnregisterModularFeature(IVisualLoggerImmediateRenderSink::GetModularFeatureName(), &ImmediateRenderSink);
#endif // UE_DEBUG_RENDERING_ENABLED
}

IMPLEMENT_MODULE(FRewindDebuggerVLogRuntimeModule, RewindDebuggerVLogRuntime);
