// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IO/IoChunkId.h"
#include "HAL/CriticalSection.h"
#include "IoStorePriorityExpressionEvaluator.h"

namespace UE::IoStore
{

/**
 * Generic per-chunk metadata entry. Stores arbitrary key/value metadata for a chunk.
 * Any keys/values set via AddChunkMetadata() are stored here without filtering.
 */
struct FChunkMetadata
{
	/** Arbitrary metadata key/value pairs */
	TMap<FName, FIoStorePriorityValue> Values;

	/** Timestamp of last update (for stale entry purging) */
	double LastUpdateTime = 0.0;
};

/**
 * Global registry mapping FIoChunkId to arbitrary per-chunk metadata.
 *
 * Thread-safe singleton. Writers (streaming threads) set key/value pairs;
 * readers (prioritization tick) read the map for rule evaluation.
 *
 * Lifetime: Entries registered when streaming starts, removed when streaming completes.
 * A stale-entry purge is available as a safety net.
 */
class FIoStoreAssetMetadataRegistry
{
public:
	/**
	 * Set a numeric metadata value for a chunk. Creates the entry if missing.
	 * Thread-safe.
	 */
	IOSTOREPRIORITIZATION_API void SetMetadata(const FIoChunkId& ChunkId, FName Key, double Value);

	/**
	 * Set an FName metadata value for a chunk. Creates the entry if missing.
	 * Thread-safe.
	 */
	IOSTOREPRIORITIZATION_API void SetMetadata(const FIoChunkId& ChunkId, FName Key, FName Value);

	/**
	 * Batch-set multiple metadata values for a chunk under a single lock acquisition.
	 * Thread-safe. Empty Key entries are skipped.
	 */
	IOSTOREPRIORITIZATION_API void SetMetadataBatch(const FIoChunkId& ChunkId, TConstArrayView<TPair<FName, FIoStorePriorityValue>> Values);

	/**
	 * Copy all metadata for a ChunkId into OutValues. Thread-safe.
	 * @return True if metadata found for this ChunkId.
	 */
	IOSTOREPRIORITIZATION_API bool GetMetadata(const FIoChunkId& ChunkId, TMap<FName, FIoStorePriorityValue>& OutValues) const;

	/** Remove all metadata for a ChunkId. Thread-safe. */
	IOSTOREPRIORITIZATION_API void RemoveChunk(const FIoChunkId& ChunkId);

	/**
	 * Remove entries whose LastUpdateTime is older than MaxAgeSeconds.
	 * Safety net against missed cleanup.
	 */
	IOSTOREPRIORITIZATION_API int32 PurgeStaleEntries(double MaxAgeSeconds = 60.0);

	/** Number of registered entries (for debugging/monitoring). */
	IOSTOREPRIORITIZATION_API int32 GetEntryCount() const;

	/** Clear all entries. */
	IOSTOREPRIORITIZATION_API void Clear();

	/** Singleton accessor. */
	IOSTOREPRIORITIZATION_API static FIoStoreAssetMetadataRegistry& Get();

	/**
	 * Recent entries snapshot for debug display, sorted by LastUpdateTime descending.
	 * @param MaxEntries 0 for all entries.
	 */
	struct FRecentEntry
	{
		FIoChunkId ChunkId;
		TMap<FName, FIoStorePriorityValue> Values;
		double LastUpdateTime = 0.0;
	};
	IOSTOREPRIORITIZATION_API TArray<FRecentEntry> GetRecentEntries(int32 MaxEntries = 0) const;

private:
	FIoStoreAssetMetadataRegistry() = default;
	FIoStoreAssetMetadataRegistry(const FIoStoreAssetMetadataRegistry&) = delete;
	FIoStoreAssetMetadataRegistry& operator=(const FIoStoreAssetMetadataRegistry&) = delete;

	mutable FRWLock RegistryLock;
	TMap<FIoChunkId, FChunkMetadata> ChunkMetadataMap;
};

} // namespace UE::IoStore
