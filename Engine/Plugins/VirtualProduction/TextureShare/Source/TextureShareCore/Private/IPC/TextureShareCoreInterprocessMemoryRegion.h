// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"

/**
 * IPC Shared Memory
 */
class FTextureShareCoreInterprocessMemoryRegion
{
public:
	FTextureShareCoreInterprocessMemoryRegion(const FString& InSharedMemoryRegionName);
	~FTextureShareCoreInterprocessMemoryRegion();

	// Initialize shared memory resources
	bool Initialize();

	struct FTextureShareCoreInterprocessMemory* GetInterprocessMemory() const;

private:
	bool CleanupInterprocessObjects() const;
	void ReleaseInterprocessObjects();

public:
	const FString SharedMemoryRegionName;

private:
	void* PlatformMemoryRegion = nullptr;
};
