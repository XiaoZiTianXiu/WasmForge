// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ParameterCollectionBufferStore.h: Engine-internal storage for Material
	Parameter Collection uniform buffers.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "RHI.h"

/**
 * Reference-countable store of shared Material Parameter Collection uniform buffers, keyed by collection
 * StateId.  One store is embedded in each FScene (so per-world instance data can diverge), and one global
 * store (GDefaultParameterCollectionBufferStore) serves resources that have no scene.
 *
 * Within a store, all resources of a StateId share a single uniform buffer with a stable identity
 * (created once, updated in place) - required because cached FMeshDrawCommands bake a raw
 * FRHIUniformBuffer* at build time and are not rebuilt for MPC changes.
 *
 * Threading: the mutators (UpdateBuffer/AddRef/Release/RetainOnly) run on the render thread, but
 * FindBuffer is called from parallel rendering task threads during mesh draw command generation, so
 * the entry map is guarded by an FRWLock (shared reads, exclusive writes).
 *
 * Two lifetime modes:
 *  - Per-scene stores are reconciled: RetainOnly() (called from FScene::UpdateParameterCollections) removes
 *    entries whose StateId no longer has a live instance in the world.  Nothing detaches at resource-destroy
 *    time, so a torn-down scene's store is never touched (an instance and its FScene are destroyed in
 *    unordered GC passes).
 *  - The global default store is reference counted: AddRef()/Release() by a collection's DefaultResource.
 */
class FMaterialParameterCollectionBufferStore
{
public:
	/** Create the buffer for Id if absent (stable identity), else update its contents in place. Returns the shared buffer. */
	ENGINE_API FRHIUniformBuffer* UpdateBuffer(const FGuid& Id, const TArray<FVector4f>& Data, bool bCreating, const FName& CollectionName);

	/** Look up the current buffer for Id, or null. */
	ENGINE_API FRHIUniformBuffer* FindBuffer(const FGuid& Id) const;

	/** Reference-count mode (global default store): take/drop a reference to the entry for Id. */
	ENGINE_API void AddRef(const FGuid& Id);
	ENGINE_API void Release(const FGuid& Id);

	/** Reconcile mode (per-scene store): remove every entry whose StateId is not in KeepIds. */
	ENGINE_API void RetainOnly(const TSet<FGuid>& KeepIds);

	/** Number of registered collection buffers. */
	ENGINE_API int32 Num() const;

	/** Human-readable list of the registered collections (StateId + owner name), for diagnostics. */
	ENGINE_API FString GetRegisteredCollectionsDebugString() const;

private:
	struct FEntry
	{
		FUniformBufferRHIRef UniformBuffer;
		FUniformBufferLayoutRHIRef Layout;
		int32 RefCount = 0;

		/** Collection's object name, kept for diagnostics / debugger inspection. */
		FName CollectionName;
	};

	TMap<FGuid, FEntry> Entries;
	mutable FRWLock EntriesLock;

	/** Release an entry's buffer, then its layout, on the RHI thread (the buffer holds a raw pointer to the layout). */
	static void FreeEntry(FEntry&& Entry);
};

// Store used when rendering a collection with no FScene present (holds each collection's DefaultResource buffer).
extern ENGINE_API FMaterialParameterCollectionBufferStore GDefaultParameterCollectionBufferStore;

#if WITH_EDITOR
// Editor-only: a shared, max-size, zero-filled uniform buffer bound when a material references a collection StateId
// that has no registered buffer (e.g. a not-yet-refreshed proxy after a layout edit). Binding this instead of null
// keeps the draw well-formed (renders zeros) rather than crashing. Sized to the maximum allowed collection storage
// so a shader's indexed reads stay in bounds. Created lazily on the rendering thread.
extern ENGINE_API FRHIUniformBuffer* GetFallbackParameterCollectionBuffer();
#endif
