// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#ifndef ENABLE_SKINNING_DEBUG_NAME
#define ENABLE_SKINNING_DEBUG_NAME (UE_BUILD_DEBUG | UE_BUILD_DEVELOPMENT)
#endif

class USkinnedAsset;
class UTransformProviderData;

/**
 * Identity of a skinning extension transform allocation. Two primitives sharing
 * the same key share their transform buffer allocation; differing keys produce
 * separate allocations.
 *
 * Identity is (USkinnedAsset, UTransformProviderData) — both are UObjects, so we
 * key on their UniqueIDs. The mesh asset implies skeleton, bone map, storage mode,
 * and Nanite-ness; the provider implies the transform-source pipeline and any
 * provider-instance state. A debug name (mesh asset name) is carried in dev/debug
 * builds for stat output but does not participate in identity.
 */
class FSkinningAssetBatchKey
{
public:
	FSkinningAssetBatchKey() = default;

	/**
	 * Build a key from the inputs available at proxy construction. Centralized so
	 * call sites all produce identical keys without duplicating field-by-field
	 * assignment.
	 */
	static ENGINE_API FSkinningAssetBatchKey Create(const USkinnedAsset* Asset, const UTransformProviderData* Provider);

	uint32 GetAssetUniqueId()    const { return AssetUniqueId; }
	uint32 GetProviderUniqueId() const { return ProviderUniqueId; }

	FName GetDebugName() const
	{
#if ENABLE_SKINNING_DEBUG_NAME
		return DebugName;
#else
		return NAME_None;
#endif
	}

	bool operator==(const FSkinningAssetBatchKey& Other) const
	{
		return AssetUniqueId    == Other.AssetUniqueId
			&& ProviderUniqueId == Other.ProviderUniqueId;
	}

	bool operator!=(const FSkinningAssetBatchKey& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FSkinningAssetBatchKey& Key)
	{
		return HashCombine(Key.AssetUniqueId, Key.ProviderUniqueId);
	}

private:
#if ENABLE_SKINNING_DEBUG_NAME
	FName DebugName;
#endif
	uint32 AssetUniqueId    = 0;
	uint32 ProviderUniqueId = 0;
};

/**
 * Render-thread interface to the skinning scene extension. Exposed via
 * FSceneInterface::GetSkinningSceneExtension so engine and plugin code can
 * mutate batch state without depending on the renderer module.
 *
 * Implemented by FSkinningSceneExtension in the renderer.
 */
class ISkinningSceneExtension
{
public:
	virtual ~ISkinningSceneExtension() = default;

	/** [RenderThread] Register a persistent UniqueAnimationCount override for the given batch key. */
	virtual void RegisterUniqueAnimationCountOverride(const FSkinningAssetBatchKey& Key, uint32 NewCount) = 0;

	/** [RenderThread] Unregisters the persistent UniqueAnimationCount override for the given batch key.*/
	virtual void UnregisterUniqueAnimationCountOverride(const FSkinningAssetBatchKey& Key) {}

	/** [RenderThread] Read the batch's latest UniqueAnimationCount applied since the last extension update. */
	virtual uint32 GetUniqueAnimationCount(const FSkinningAssetBatchKey& Key) const { return 0; }
};
