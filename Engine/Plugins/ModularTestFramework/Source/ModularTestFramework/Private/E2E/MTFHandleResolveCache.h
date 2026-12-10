// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "HAL/CriticalSection.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"

class UObject;
class UWorld;

namespace UE::MTF::Private
{
	// Per-worker (Path, World) -> live UObject map. Survives a re-outered subobject when its original path no longer resolves.
	struct FResolveCacheKey
	{
		FSoftObjectPath Path;
		TWeakObjectPtr<UWorld> World;

		bool operator==(const FResolveCacheKey& Other) const
		{
			return Path == Other.Path && World == Other.World;
		}
	};

	inline uint32 GetTypeHash(const FResolveCacheKey& Key)
	{
		return HashCombine(GetTypeHash(Key.Path), GetTypeHash(Key.World));
	}

	struct FCachedResolution
	{
		TWeakObjectPtr<UObject> WeakObj;
	};

	class FMTFHandleResolveCache
	{
	public:
		static FMTFHandleResolveCache& Get();

		UObject* Lookup(const FSoftObjectPath& Path, UWorld* TargetWorld);
		void Cache(const FSoftObjectPath& Path, UObject* Obj);
		void Clear();

	private:
		FMTFHandleResolveCache() = default;

		void EvictDeadWorldEntriesUnderLock();

		FCriticalSection Mutex;
		TMap<FResolveCacheKey, FCachedResolution> ByKey;
	};
}
