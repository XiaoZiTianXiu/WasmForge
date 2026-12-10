// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FRuntimeAssetCacheInterface;

/** Forward declarations. */
class FRuntimeAssetCacheInterface;

RUNTIMEASSETCACHE_API FRuntimeAssetCacheInterface& GetRuntimeAssetCache();

/**
* Module for the RuntimeAssetCache.
*/
class FRuntimeAssetCacheModuleInterface : public IModuleInterface
{
public:
	/**
	 * Gets runtime asset cache.
	 * @return Runtime asset cache.
	 */
	virtual FRuntimeAssetCacheInterface& GetRuntimeAssetCache() = 0;
};
