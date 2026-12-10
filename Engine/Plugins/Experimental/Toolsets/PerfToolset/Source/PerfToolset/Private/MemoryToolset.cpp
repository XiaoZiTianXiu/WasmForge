// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MemoryToolset.h"

#include "HAL/PlatformMemory.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MemoryToolset)

FProcessMemoryStats::FProcessMemoryStats(const FPlatformMemoryStats& Stats)
	: UsedPhysicalBytes(static_cast<int64>(Stats.UsedPhysical))
	, PeakUsedPhysicalBytes(static_cast<int64>(Stats.PeakUsedPhysical))
	, UsedVirtualBytes(static_cast<int64>(Stats.UsedVirtual))
	, PeakUsedVirtualBytes(static_cast<int64>(Stats.PeakUsedVirtual))
	, AvailablePhysicalBytes(static_cast<int64>(Stats.AvailablePhysical))
	, TotalPhysicalBytes(static_cast<int64>(Stats.TotalPhysical))
{
}

FProcessMemoryStats UMemoryToolset::GetProcessMemory()
{
	return FProcessMemoryStats(FPlatformMemory::GetStats());
}
