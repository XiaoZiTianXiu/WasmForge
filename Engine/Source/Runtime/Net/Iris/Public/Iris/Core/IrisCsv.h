// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProfilingDebugging/CsvProfiler.h"
#include "Iris/IrisConfig.h"
#include "Iris/Core/IrisProfiler.h"

CSV_DECLARE_CATEGORY_MODULE_EXTERN(IRISCORE_API, Iris);

#if UE_NET_IRIS_CSV_STATS
	#define IRIS_CSV_PROFILER_SCOPE(CsvCategory, x) \
	CSV_SCOPED_TIMING_STAT(CsvCategory, x); \
	IRIS_PROFILER_SCOPE(x)
#else
	#define IRIS_CSV_PROFILER_SCOPE(CsvCategory, x) IRIS_PROFILER_SCOPE(x)
#endif

