// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Trace/Config.h"

#if !defined(UE_CONCERT_TRACE_ENABLED)
#	if UE_TRACE_ENABLED && CPUPROFILERTRACE_ENABLED && !UE_BUILD_SHIPPING
#		define UE_CONCERT_TRACE_ENABLED 1
#	else
#		define UE_CONCERT_TRACE_ENABLED 0
#	endif
#endif