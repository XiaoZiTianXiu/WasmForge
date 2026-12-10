// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"
#include "RuntimeAssetCacheBackend.h"

class FArchive;
class FRuntimeAssetCacheBucket;

/**
 * File system implementation of runtime asset cache backend.
 */
class FRuntimeAssetCacheFilesystemBackend : public FRuntimeAssetCacheBackend
{
public:
	FRuntimeAssetCacheFilesystemBackend();

	/** FRuntimeAssetCacheBackend interface implementation. */
	virtual bool RemoveCacheEntry(FName Bucket, const TCHAR* CacheKey) override;
	virtual bool ClearCache() override;
	virtual bool ClearCache(FName Bucket) override;
	virtual FRuntimeAssetCacheBucket* PreLoadBucket(FName BucketName, int32 BucketSize) override;
protected:
	virtual FArchive* CreateReadArchive(FName Bucket, const TCHAR* CacheKey) override;
	virtual FArchive* CreateWriteArchive(FName Bucket, const TCHAR* CacheKey) override;
	/** End of FRuntimeAssetCacheBackend interface implementation. */

private:

	/** File system path to runtime asset cache. */
	FString PathToRAC;
};
