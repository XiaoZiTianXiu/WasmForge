// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IoStorePrioritizationSystem.h"

namespace UE::IoStore
{

/**
 * Asset-level metadata provider.
 *
 * Provides asset-specific context by querying the global FIoStoreAssetMetadataRegistry:
 *
 * Phase 1 (current):
 * - Asset.Type - Asset type ("Texture2D", "StaticMesh", etc.)
 * - Asset.LODLevel - Current LOD being streamed (0 = highest quality)
 * - Asset.MipLevel - Current mip being streamed (textures only)
 * - Asset.SizeKB - Chunk size in kilobytes
 *
 * Phase 2 (future):
 * - Asset.Distance - Pre-calculated distance to player camera
 * - Asset.IsOnScreen - Pre-calculated visibility flag
 * - Asset.InstanceCount - Number of mesh instances using this asset
 *
 * Example rules:
 *   "Asset.Type == Texture2D"             - Prioritize textures
 *   "Asset.LODLevel <= 2"                 - Prioritize high-quality LODs
 *   "Asset.SizeKB > 1000"                 - Throttle large assets
 *   "Asset.Type == StaticMesh && Asset.LODLevel == 0" - Highest quality meshes
 *
 * Dependencies: FIoStoreAssetMetadataRegistry (global singleton)
 * Lifetime: Per-world, created in FRenderAssetStreamingManager
 *
 * Data source: Registry populated by streaming hooks (GetMips, StreamIn)
 */
class FIoStoreAssetMetadataProvider : public IIoStoreMetadataProvider
{
public:
	/** Default constructor */
	FIoStoreAssetMetadataProvider() = default;

	/** Virtual destructor */
	virtual ~FIoStoreAssetMetadataProvider() = default;

	// IIoStoreMetadataProvider interface

	/** Asset provider doesn't provide player context */
	virtual TMap<FName, FIoStorePriorityValue> GetPlayerContext() const override
	{
		return TMap<FName, FIoStorePriorityValue>();
	}

	/**
	 * Get asset context metadata for a specific ChunkId.
	 * Queries global registry for asset type, LOD, size information.
	 *
	 * @param ChunkId The chunk to query metadata for
	 * @return Asset metadata map (empty if ChunkId not registered)
	 */
	virtual TMap<FName, FIoStorePriorityValue> GetAssetContext(const FIoChunkId& ChunkId) const override;

	/** Asset provider doesn't provide system context */
	virtual TMap<FName, FIoStorePriorityValue> GetSystemContext() const override
	{
		return TMap<FName, FIoStorePriorityValue>();
	}
};

} // namespace UE::IoStore
