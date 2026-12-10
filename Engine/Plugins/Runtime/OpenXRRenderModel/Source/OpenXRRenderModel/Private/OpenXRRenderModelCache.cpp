// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelCache.h"
#include "Engine/StaticMesh.h"

void FOpenXRRenderModelCache::Add(const FOpenXRRenderModelCacheKey& Key, FOpenXRRenderModelCacheValue&& Value)
{
	Entries.Add(Key, MoveTemp(Value));
}

const FOpenXRRenderModelCacheValue* FOpenXRRenderModelCache::Find(const FOpenXRRenderModelCacheKey& Key) const
{
	return Entries.Find(Key);
}

int32 FOpenXRRenderModelCache::DrainAll()
{
	const int32 N = Entries.Num();
	Entries.Empty();
	return N;
}

void FOpenXRRenderModelCache::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (auto& Pair : Entries)
	{
		Collector.AddReferencedObject(Pair.Value.Mesh);
	}
}
