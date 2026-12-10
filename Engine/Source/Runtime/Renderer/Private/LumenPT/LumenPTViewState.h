// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RendererInterface.h"
#include "RenderGraphResources.h"

class FLumenPTWorldCacheState
{
public:
	TRefCountPtr<FRDGPooledBuffer> CacheHashTable;
	TRefCountPtr<FRDGPooledBuffer> CacheHeader;
	TRefCountPtr<FRDGPooledBuffer> CacheData;
	TRefCountPtr<FRDGPooledBuffer> CacheMaterial;
	TRefCountPtr<FRDGPooledBuffer> CacheLighting;
	TRefCountPtr<FRDGPooledBuffer> CacheDebugData;

	uint32 MaxCacheEntries = 0;
	EPixelFormat CacheLightingFormat = PF_Unknown;
	FVector3d UpdateOrigin = FVector3d(0.0, 0.0, 0.0);

	void SafeRelease()
	{
		CacheHashTable.SafeRelease();
		CacheHeader.SafeRelease();
		CacheData.SafeRelease();
		CacheMaterial.SafeRelease();
		CacheLighting.SafeRelease();
		CacheDebugData.SafeRelease();

		MaxCacheEntries = 0;
		CacheLightingFormat = PF_Unknown;
		UpdateOrigin = FVector3d(0.0, 0.0, 0.0);
	}

	uint64 GetGPUSizeBytes(bool bLogSizes) const;
};

class FLumenPTViewState
{
public:
	FLumenPTWorldCacheState WorldCache;

	void SafeRelease()
	{
		WorldCache.SafeRelease();
	}

	uint64 GetGPUSizeBytes(bool bLogSizes) const;
};