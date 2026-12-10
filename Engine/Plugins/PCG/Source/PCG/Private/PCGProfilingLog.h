// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGCommon.h"

#if PCG_PROFILING_ENABLED

class IPCGGraphExecutionSource;
enum class EPCGGenerationStatus : uint8;

namespace PCGProfilingLog
{
    bool IsEnabled();

    /** Emits a per-node timing table to the output log when logging is enabled. */
    void LogProfilingData(IPCGGraphExecutionSource* InExecutionSource, EPCGGenerationStatus InStatus);
}

#endif // PCG_PROFILING_ENABLED
