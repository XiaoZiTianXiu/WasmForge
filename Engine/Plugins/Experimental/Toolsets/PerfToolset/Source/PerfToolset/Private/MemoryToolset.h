// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MemoryToolset.generated.h"

struct FPlatformMemoryStats;

/** Memory use of the running process and the machine's physical memory, in bytes. */
USTRUCT(BlueprintType)
struct FProcessMemoryStats
{
	GENERATED_BODY()

	FProcessMemoryStats() = default;
	explicit FProcessMemoryStats(const FPlatformMemoryStats& Stats);

	/** Physical memory used by the process: the working set on Windows, the resident set on Unix, the physical footprint on Apple platforms. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 UsedPhysicalBytes = 0;

	/** Highest UsedPhysicalBytes the platform has recorded; on some platforms only sampled when stats are read, so short spikes can be missed. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 PeakUsedPhysicalBytes = 0;

	/** The part of the working set not shared with other processes. Not reported by the platform memory stats on this branch, so always 0. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 UsedPrivatePhysicalBytes = 0;

	/** Highest UsedPrivatePhysicalBytes. Not reported by the platform memory stats on this branch, so always 0. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 PeakUsedPrivatePhysicalBytes = 0;

	/** Virtual memory used by the process: the commit charge on Windows; on Unix and Apple platforms the whole address space, including reserved but uncommitted ranges. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 UsedVirtualBytes = 0;

	/** Highest UsedVirtualBytes the platform has recorded; on some platforms only sampled when stats are read, so short spikes can be missed. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 PeakUsedVirtualBytes = 0;

	/** Physical memory free for any process on the machine. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 AvailablePhysicalBytes = 0;

	/** Physical memory installed on the machine. */
	UPROPERTY(BlueprintReadOnly, Category = "MemoryToolset")
	int64 TotalPhysicalBytes = 0;
};

/**
 * Memory use of the process this toolset runs in, as the platform reports it. In UEFN that is the editor itself, not the island
 * or its play session: use ValkyrieFortniteToolset.MemoryCalculationToolset for an island's memory, and
 * InsightsToolset.MemorySnapshotToolset for a running client.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMemoryToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Returns the current and peak memory use of the process this toolset runs in; in UEFN, the editor, not the island.
	 * @return The process's memory. For how much memory the process uses, read UsedPrivatePhysicalBytes where it is nonzero
	 *         (Windows, matching Task Manager and stat unit), otherwise UsedPhysicalBytes.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read"), Category = "MemoryToolset")
	static FProcessMemoryStats GetProcessMemory();
};
