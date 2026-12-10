// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "CsvProfilerToolset.h"
#include "GpuProfilerToolset.h"
#include "MemoryToolset.h"
#include "StatsToolset.h"

#define LOCTEXT_NAMESPACE "FPerfToolsetModule"

class FPerfToolsetModule : public IModuleInterface
{
	void StartupModule()
	{
		UToolsetRegistry::RegisterToolsetClass(UCsvProfilerToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UMemoryToolset::StaticClass());
#if STATS
		UToolsetRegistry::RegisterToolsetClass(UStatsToolset::StaticClass());
#endif
#if WITH_PROFILEGPU
		UToolsetRegistry::RegisterToolsetClass(UGpuProfilerToolset::StaticClass());
#endif
	}

	void ShutdownModule()
	{
#if WITH_PROFILEGPU
		UToolsetRegistry::UnregisterToolsetClass(UGpuProfilerToolset::StaticClass());
#endif
#if STATS
		UToolsetRegistry::UnregisterToolsetClass(UStatsToolset::StaticClass());
#endif
		UToolsetRegistry::UnregisterToolsetClass(UMemoryToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UCsvProfilerToolset::StaticClass());
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FPerfToolsetModule, PerfToolset)
