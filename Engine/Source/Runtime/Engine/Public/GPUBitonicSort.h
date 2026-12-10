// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	GPUBitonicSort.h: Interface for bitonic sorting buffers on the GPU.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "RHI.h"

struct FGPUSortBuffers;

/**
 * Sort a buffer on the GPU using a bitonic merge sort.
 *
 * @param RHICmdList    The command list used to issue dispatches.
 * @param SortBuffers   The buffer to sort including required views and a ping-pong location of appropriate size.
 * @param Count         How many items in the buffer need to be sorted.
 * @param FeatureLevel  The current feature level.
 * @returns The index of the buffer containing sorted results.
 */
ENGINE_API int32 BitonicSortGPUBuffers(
	FRHICommandList& RHICmdList,
	FGPUSortBuffers SortBuffers,
	int32 BufferIndex,
	int32 Count,
	ERHIFeatureLevel::Type FeatureLevel);

/**
 * Whether this device can run the bitonic sort: it needs RW texture buffers, and its groups are 512 threads wide
 * (BITONIC_THREAD_COUNT), more than some devices allow per workgroup (GMaxWorkGroupInvocations, 256 on many phone GPUs).
 */
ENGINE_API bool CanUseBitonicSort();
