// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IoStorePrioritizationSystem.h"

namespace UE::IoStore
{

/**
 * Composite metadata provider that aggregates multiple child providers.
 *
 * Implements the Composite pattern to combine metadata from multiple sources:
 * - System provider (memory, network)
 * - World provider (player position)
 * - Asset provider (asset type, LOD, size)
 *
 * Merging strategy: Sequential append with last-provider-wins for duplicate keys.
 * Providers are evaluated in registration order.
 *
 * Example:
 *   auto Composite = MakeShared<FCompositeMetadataProvider>();
 *   Composite->AddProvider(MakeShared<FIoStoreSystemMetadataProvider>());
 *   Composite->AddProvider(MakeShared<FIoStoreWorldMetadataProvider>(World));
 *   Composite->AddProvider(MakeShared<FIoStoreAssetMetadataProvider>());
 *   PrioritizationSystem.SetMetadataProvider(Composite);
 */
class FCompositeMetadataProvider : public IIoStoreMetadataProvider
{
public:
	/** Default constructor */
	FCompositeMetadataProvider() = default;

	/** Virtual destructor */
	virtual ~FCompositeMetadataProvider() = default;

	/**
	 * Add a child provider to the composite.
	 * Providers are evaluated in registration order.
	 *
	 * @param Provider The provider to add
	 */
	void AddProvider(TSharedPtr<IIoStoreMetadataProvider> Provider);

	/**
	 * Remove a child provider from the composite.
	 *
	 * @param Provider The provider to remove
	 * @return True if provider was removed, false if not found
	 */
	bool RemoveProvider(TSharedPtr<IIoStoreMetadataProvider> Provider);

	/**
	 * Clear all child providers.
	 */
	void ClearProviders();

	/**
	 * Get number of registered providers.
	 */
	int32 GetProviderCount() const { return Providers.Num(); }

	// IIoStoreMetadataProvider interface

	/**
	 * Get player context metadata by merging all providers.
	 * Later providers override earlier ones for duplicate keys.
	 */
	virtual TMap<FName, FIoStorePriorityValue> GetPlayerContext() const override;

	/**
	 * Get asset context metadata by merging all providers.
	 * Later providers override earlier ones for duplicate keys.
	 */
	virtual TMap<FName, FIoStorePriorityValue> GetAssetContext(const FIoChunkId& ChunkId) const override;

	/**
	 * Get system context metadata by merging all providers.
	 * Later providers override earlier ones for duplicate keys.
	 */
	virtual TMap<FName, FIoStorePriorityValue> GetSystemContext() const override;

private:
	/** Child providers (evaluated in order) */
	TArray<TSharedPtr<IIoStoreMetadataProvider>> Providers;
};

} // namespace UE::IoStore
