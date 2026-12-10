// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Trace/Trace.h"

UE_TRACE_CHANNEL_EXTERN(TakeRecorderChannel, TAKERECORDER_API);
#define SCOPED_TAKERECORDER_TRACE(TraceName) TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(TraceName, TakeRecorderChannel)

