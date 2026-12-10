// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "IO/IoChunkId.h"
#include "Misc/TVariant.h"
#include "UObject/NameTypes.h"

/**
 * Public producer API for attaching arbitrary key/value metadata to IoStore chunks.
 *
 * Engine, game, and plugin code can call these free functions to register metadata
 * (asset type, LOD level, etc.) that an active prioritization system can use to
 * make priority decisions. If no prioritization system is registered, calls are
 * silent no-ops.
 *
 * The engine-internal interfaces that consume this data (IIoChunkMetadataSink as
 * the registered backing store, IIoDispatcherPrioritizer for priority decisions)
 * live at Core/Internal/IO/IoChunkMetadataSink.h and IoDispatcherPrioritizer.h.
 */

/**
 * Value for a single chunk metadata entry. Holds either a number or an FName.
 */
using FChunkMetadataValue = TVariant<double, FName>;

/** A single key/value metadata pair attached to a chunk. */
struct FChunkMetadataEntry
{
	FName Key;
	FChunkMetadataValue Value;
};

namespace UE::IoStore
{
	/**
	 * Add a batch of metadata key/value pairs to a chunk.
	 * Forwards to the registered metadata sink; no-op if none is registered.
	 * Thread-safe.
	 */
	CORE_API void AddChunkMetadata(const FIoChunkId& ChunkId, TConstArrayView<FChunkMetadataEntry> Metadata);

	/**
	 * Remove all metadata for a chunk.
	 * Thread-safe.
	 */
	CORE_API void RemoveChunkMetadata(const FIoChunkId& ChunkId);

	/**
	 * Read currently-registered metadata for a chunk into OutValues.
	 * Returns true if metadata was found, false otherwise (including when no sink is registered).
	 * Thread-safe.
	 */
	CORE_API bool GetChunkMetadata(const FIoChunkId& ChunkId, TMap<FName, FChunkMetadataValue>& OutValues);
}
