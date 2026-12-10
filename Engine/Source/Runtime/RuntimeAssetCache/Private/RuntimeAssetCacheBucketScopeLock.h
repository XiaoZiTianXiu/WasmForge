// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RuntimeAssetCacheBucket.h"

/*
 * Scope lock guarding RuntimeAssetCache bucket metadata critical section.
 **/
class FRuntimeAssetCacheBucketScopeLock
{
public:
	FRuntimeAssetCacheBucketScopeLock(FRuntimeAssetCacheBucket& InBucket)
		: Bucket(InBucket)
	{
		Bucket.MetadataCriticalSection.Lock();
	}

	~FRuntimeAssetCacheBucketScopeLock()
	{
		Bucket.MetadataCriticalSection.Unlock();
	}

private:
	/** Bucket to protect. */
	FRuntimeAssetCacheBucket& Bucket;
};
