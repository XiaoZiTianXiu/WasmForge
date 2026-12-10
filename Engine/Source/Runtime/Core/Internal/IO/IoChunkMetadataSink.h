// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "IO/IoChunkId.h"
#include "IO/IoStoreChunkMetadata.h"  // FChunkMetadataValue / FChunkMetadataEntry
#include "UObject/NameTypes.h"

// This header is engine-internal. The public free functions in
// Core/Public/IO/IoStoreChunkMetadata.h forward to whatever sink is currently
// registered via Set(). Producers (game/engine streaming code) should use
// the public free functions; only an implementer (typically a plugin) should
// include this header.

/**
 * Engine-internal interface for a chunk-metadata backing store.
 *
 * Decoupled from IIoDispatcherPrioritizer so the storage strategy can evolve
 * independently of the priority evaluation strategy.
 */
class IIoChunkMetadataSink
{
public:
	virtual ~IIoChunkMetadataSink() = default;

	/** Add or update a batch of metadata entries for a chunk. */
	virtual void AddChunkMetadata(const FIoChunkId& ChunkId, TConstArrayView<FChunkMetadataEntry> Metadata) = 0;

	/** Remove all metadata for a chunk. */
	virtual void RemoveChunkMetadata(const FIoChunkId& ChunkId) = 0;

	/**
	 * Copy all metadata currently registered for a chunk into OutValues.
	 * Returns true if metadata was found, false otherwise.
	 */
	virtual bool GetChunkMetadata(const FIoChunkId& ChunkId, TMap<FName, FChunkMetadataValue>& OutValues) const = 0;

	/** Get the registered sink, or nullptr if none. Thread-safe (atomic load). */
	static CORE_API IIoChunkMetadataSink* Get();

	/**
	 * Register a sink instance. Pass nullptr to clear.
	 * Logs a warning if called when another instance is already registered.
	 */
	static CORE_API void Set(IIoChunkMetadataSink* InSink);
};
