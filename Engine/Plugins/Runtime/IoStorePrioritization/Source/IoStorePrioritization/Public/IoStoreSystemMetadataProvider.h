// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IoStorePrioritizationSystem.h"

namespace UE::IoStore
{

/**
 * System-level metadata provider.
 *
 * Provides global system metrics that don't depend on world or asset state:
 * - Memory.AvailableMB - Available physical memory in megabytes
 * - Network.ConnectionType - Network connection type (WiFi, Cellular, Wired, etc.)
 *
 * Example rules:
 *   "Memory.AvailableMB < 500"  - Throttle when low on memory
 *   "Network.ConnectionType == Cellular" - Lower quality on cellular
 *
 * Dependencies: Platform APIs only (no CoreUObject, no World)
 * Lifetime: Created during FIoStorePrioritizationSystem::Initialize()
 */
class FIoStoreSystemMetadataProvider : public IIoStoreMetadataProvider
{
public:
	/** Default constructor */
	FIoStoreSystemMetadataProvider() = default;

	/** Virtual destructor */
	virtual ~FIoStoreSystemMetadataProvider() = default;

	// IIoStoreMetadataProvider interface

	/** System provider doesn't provide player context */
	virtual TMap<FName, FIoStorePriorityValue> GetPlayerContext() const override
	{
		return TMap<FName, FIoStorePriorityValue>();
	}

	/** System provider doesn't provide asset context */
	virtual TMap<FName, FIoStorePriorityValue> GetAssetContext(const FIoChunkId& ChunkId) const override
	{
		return TMap<FName, FIoStorePriorityValue>();
	}

	/**
	 * Get system context metadata.
	 * Returns current memory and network status.
	 */
	virtual TMap<FName, FIoStorePriorityValue> GetSystemContext() const override;

private:
	/**
	 * Detect current network connection type.
	 * Returns FName: "WiFi", "Cellular", "Wired", or "Unknown"
	 */
	FName DetectNetworkConnectionType() const;
};

} // namespace UE::IoStore
