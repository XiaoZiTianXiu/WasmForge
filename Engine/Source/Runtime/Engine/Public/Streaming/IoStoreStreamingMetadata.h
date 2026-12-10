// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IO/IoChunkId.h"
#include "IO/IoStoreChunkMetadata.h"
#include "UObject/NameTypes.h"

/**
 * Engine-side streaming metadata helpers for the IoStore prioritization system.
 *
 * The Core public producer API (UE::IoStore::AddChunkMetadata) is key/value-
 * agnostic. This header holds the domain-specific keys and type names used by
 * the Engine streaming system (texture mips, static mesh LODs, skeletal mesh
 * LODs) and a one-call helper that registers them together.
 */

namespace UE::IoStore::StreamingMetadataKeys
{
	/** Asset type identifier — value is FName ("Texture2D", "StaticMesh", ...). */
	static const FName AssetType    = FName(TEXT("Asset.Type"));
	/** LOD level of THIS chunk being streamed. Value is double. (Lower = higher quality.) */
	static const FName AssetLODLevel = FName(TEXT("Asset.LODLevel"));
	/** Mip level of this chunk (textures only). Value is double. (Lower = higher quality.) */
	static const FName AssetMipLevel = FName(TEXT("Asset.MipLevel"));
	/**
	 * The LOD/mip level the streaming system is trying to REACH for this asset.
	 * Compare against AssetLODLevel/AssetMipLevel to find the final-quality chunks
	 * (e.g. rule: "Asset.MipLevel == Asset.DesiredLODLevel"). Value is double.
	 */
	static const FName AssetDesiredLODLevel = FName(TEXT("Asset.DesiredLODLevel"));
	/** Chunk size in kilobytes. Value is double. */
	static const FName AssetSizeKB  = FName(TEXT("Asset.SizeKB"));
}

namespace UE::IoStore::StreamingAssetTypes
{
	static const FName Texture2D    = FName(TEXT("Texture2D"));
	static const FName StaticMesh   = FName(TEXT("StaticMesh"));
	static const FName SkeletalMesh = FName(TEXT("SkeletalMesh"));
}

namespace UE::IoStore
{
	/**
	 * Register standard streaming asset metadata for a chunk in a single call.
	 * No-op if no prioritization system is registered.
	 * Pass MipLevel = INDEX_NONE for non-texture assets.
	 */
	inline void RegisterStreamingAssetChunk(
		const FIoChunkId& ChunkId,
		FName AssetType,
		int32 LODLevel,
		int32 SizeKB,
		int32 MipLevel = INDEX_NONE,
		int32 DesiredLODLevel = INDEX_NONE)
	{
		if (!ChunkId.IsValid())
		{
			return;
		}

		TArray<FChunkMetadataEntry, TInlineAllocator<5>> Entries;
		Entries.Add({ StreamingMetadataKeys::AssetType,
			FChunkMetadataValue(TInPlaceType<FName>(), AssetType) });
		Entries.Add({ StreamingMetadataKeys::AssetLODLevel,
			FChunkMetadataValue(TInPlaceType<double>(), static_cast<double>(LODLevel)) });
		Entries.Add({ StreamingMetadataKeys::AssetSizeKB,
			FChunkMetadataValue(TInPlaceType<double>(), static_cast<double>(SizeKB)) });
		if (MipLevel != INDEX_NONE)
		{
			Entries.Add({ StreamingMetadataKeys::AssetMipLevel,
				FChunkMetadataValue(TInPlaceType<double>(), static_cast<double>(MipLevel)) });
		}
		if (DesiredLODLevel != INDEX_NONE)
		{
			Entries.Add({ StreamingMetadataKeys::AssetDesiredLODLevel,
				FChunkMetadataValue(TInPlaceType<double>(), static_cast<double>(DesiredLODLevel)) });
		}

		// Public free function — silent no-op if no prioritization system is registered
		UE::IoStore::AddChunkMetadata(ChunkId, Entries);
	}
}
