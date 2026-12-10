// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/IntPoint.h"
#include "SampleConverter/TmvSharedTilePool.h"
#include "UObject/ObjectMacros.h"

#include "TmvMediaResidency.generated.h"

/** What a physical slot of a shared tile pool holds. */
UENUM(meta = (PythonType))
enum class ETmvMediaTileSlotState : uint8
{
	Free,
	/** In its owner's visible set, so it can't be evicted. */
	Visible,
	/** No longer visible to its owner. The next allocation may take it. */
	Evictable,
};

/** One physical slot of a shared tile pool. Slot N covers bytes [N * SlotBytes, (N + 1) * SlotBytes) of the pool's GPU buffer. */
USTRUCT(meta = (PythonType))
struct FTmvMediaTileSlot
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	ETmvMediaTileSlotState State = ETmvMediaTileSlotState::Free;

	/** Tile coordinates in its owner's mip. (-1, -1) when free. */
	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint Tile = FIntPoint(INDEX_NONE, INDEX_NONE);

	/** Pool owner holding the slot, -1 when free. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 OwnerId = INDEX_NONE;

	/** Position in its state's least-recently-used order, 0 being the most recently used. -1 when free. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 LruRank = INDEX_NONE;
};

/** A GPU buffer whose slots the virtualized mip buffers of one tile format share. */
USTRUCT(meta = (PythonType))
struct FTmvMediaTilePoolInfo
{
	GENERATED_BODY()

	/** Identifies the pool while it lives. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 PoolId = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumSlots = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int64 SlotBytes = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int64 AllocatedBytes = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumOwners = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumVisibleSlots = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumEvictableSlots = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumFreeSlots = 0;

	/** In slot order. Only filled where the function returning the pool says so. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FTmvMediaTileSlot> Slots;
};

/** A virtualized mip buffer in a shared tile pool: the tiles of one mip level of one decoded frame. */
USTRUCT(meta = (PythonType))
struct FTmvMediaMipBufferInfo
{
	GENERATED_BODY()

	/** Identifies the buffer while it lives. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 BufferId = 0;

	/** The shared tile pool holding its tiles. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 PoolId = 0;

	/** Its owner id in the shared tile pool. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 OwnerId = INDEX_NONE;

	/** Media frame of its last tile upload, -1 before the first one. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 FrameId = INDEX_NONE;

	UPROPERTY(meta = (PythonReadOnly))
	int32 MipLevel = 0;

	/** In pixels. */
	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint MipSize = FIntPoint::ZeroValue;

	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint NumTiles = FIntPoint::ZeroValue;

	/** The slots growing on demand would give the mip on its own. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 MaxSlots = 0;
};

/** How the occupied slots of a shared tile pool divide up, seen from one of its mip buffers. */
USTRUCT(meta = (PythonType))
struct FTmvMediaMipBufferOccupancy
{
	GENERATED_BODY()

	/** Slots the mip buffer holds. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumOwnSlots = 0;

	/** Slots the other mip buffers of its frame hold. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumSameFrameSlots = 0;

	/** Slots the other frames hold. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumOtherFrameSlots = 0;

	/** Frames holding slots in the pool, its own included. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumFrames = 0;
};

namespace UE::TmvMediaEditor::Residency
{
	/** Every virtualized mip buffer in a shared tile pool, by frame and then mip level. Buffers that haven't uploaded a frame yet come last. */
	void ListMipBuffers(TArray<FTmvMediaMipBufferInfo>& OutBuffers);

	/** Every shared tile pool. */
	void ListTilePools(TArray<FTmvMediaTilePoolInfo>& OutPools, bool bInWithSlots);

	/** False if there is no shared tile pool with this id. */
	bool FindTilePool(int64 InPoolId, bool bInWithSlots, FTmvMediaTilePoolInfo& OutPool);

	FTmvMediaTilePoolInfo MakeTilePoolInfo(const FTmvSharedTilePool::FDebugSnapshot& InSnapshot, bool bInWithSlots);

	/**
	 * InPool is InBuffer's pool, with its slots. InBuffers are the live mip buffers, which give owners' frames. Frames are
	 * told apart by number only, so the same frame number of two clips counts as one frame.
	 */
	FTmvMediaMipBufferOccupancy ComputeOccupancy(const FTmvMediaMipBufferInfo& InBuffer, const FTmvMediaTilePoolInfo& InPool, TConstArrayView<FTmvMediaMipBufferInfo> InBuffers);

	/**
	 * The buffer of mip InMipLevel with the newest frame. With InMipLevel -1, the finest mip of a texture InTextureWidth
	 * wide, or of any width if InTextureWidth is 0. Null if none matches. Buffers don't know their texture, so textures of
	 * the same width can't be told apart.
	 */
	const FTmvMediaMipBufferInfo* FindNewestBuffer(TConstArrayView<FTmvMediaMipBufferInfo> InBuffers, int32 InMipLevel, int32 InTextureWidth);
}
