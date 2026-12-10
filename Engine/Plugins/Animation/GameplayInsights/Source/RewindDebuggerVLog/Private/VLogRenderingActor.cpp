// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VLogRenderingActor.h"
#include "Misc/CoreDelegates.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RewindDebuggerVLogSettings.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerUserSettings.h"
#include "VisualLoggerShaderPipeline.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VLogRenderingActor)

AVLogRenderingActor::AVLogRenderingActor(const FObjectInitializer& ObjectInitializer)
{
	if (HasAnyFlags(RF_ClassDefaultObject) == false)
	{
		UE::VisualLogger::ShaderPipeline::RegisterTimelineSource(*this);
		EndFrameHandle = FCoreDelegates::OnEndFrame.AddUObject(this, &AVLogRenderingActor::OnEndFrame);
	}
}

AVLogRenderingActor::~AVLogRenderingActor()
{
	if (HasAnyFlags(RF_ClassDefaultObject) == false)
	{
		FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
		UE::VisualLogger::ShaderPipeline::UnregisterTimelineSource(*this);
	}
}

void AVLogRenderingActor::OnEndFrame()
{
	DebugShapes.Reset();
}

void AVLogRenderingActor::AddLogEntry(const FVisualLogEntry& Entry)
{
	GetDebugShapes(Entry, false, DebugShapes);
	MarkComponentsRenderStateDirty();
}

void AVLogRenderingActor::IterateDebugShapes(TFunction<void(const FTimelineDebugShapes& Shapes)> Callback)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_RewindDebugger_IterateDebugShapes);

	// Non-destructive: Reset moved to OnEndFrame so every per-frame consumer (multi-viewport "VisLog" dispatches) walks the same snapshot.
	Callback(DebugShapes);
}

bool AVLogRenderingActor::MatchCategoryFilters(const FName& CategoryName, ELogVerbosity::Type Verbosity) const
{
#if UE_DEBUG_RENDERING_ENABLED
	// See RewindDebuggerVLog.cpp::MatchCategoryFilters - the primary "Use display filters" atomic is the
	// process-wide kill-switch for the display side; bypass per-category state entirely when it is false.
	if (!FVisualLogger::IsUsingVerbosityFilterWhenRendering())
	{
		return true;
	}
#endif // UE_DEBUG_RENDERING_ENABLED
	if (const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName))
	{
		return State->bShouldRender && Verbosity <= State->GetRenderingMaxVerbosity();
	}
	return false;
}

