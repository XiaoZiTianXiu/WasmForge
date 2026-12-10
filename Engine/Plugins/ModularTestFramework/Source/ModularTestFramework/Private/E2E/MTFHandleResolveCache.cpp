// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFHandleResolveCache.h"

#include "E2E/MTFE2ELog.h"
#include "Engine/World.h"
#include "UObject/Object.h"

namespace UE::MTF::Private
{
	FMTFHandleResolveCache& FMTFHandleResolveCache::Get()
	{
		static FMTFHandleResolveCache Instance;
		return Instance;
	}

	UObject* FMTFHandleResolveCache::Lookup(const FSoftObjectPath& Path, UWorld* TargetWorld)
	{
		if (Path.IsNull() || TargetWorld == nullptr)
		{
			return nullptr;
		}

		FScopeLock Lock(&Mutex);

		FResolveCacheKey Key;
		Key.Path = Path;
		Key.World = TargetWorld;

		FCachedResolution* Entry = ByKey.Find(Key);
		if (Entry == nullptr)
		{
			return nullptr;
		}

		UObject* Resolved = Entry->WeakObj.Get();
		if (Resolved == nullptr)
		{
			ByKey.Remove(Key);
			return nullptr;
		}

		return Resolved;
	}

	void FMTFHandleResolveCache::Cache(const FSoftObjectPath& Path, UObject* Obj)
	{
		if (Path.IsNull() || Obj == nullptr)
		{
			return;
		}

		UWorld* ObjWorld = Obj->GetWorld();
		if (ObjWorld == nullptr)
		{
			UE_LOGF(LogMTFE2EProc, Verbose, "FMTFHandleResolveCache::Cache: skip null-world subobject path=%ls", *Path.ToString());
			return;
		}

		FScopeLock Lock(&Mutex);

		// Bounds map growth across world-travel within a test run; entries whose UWorld weak ptr has gone null never get queried again and would otherwise accumulate until the explicit Clear().
		EvictDeadWorldEntriesUnderLock();

		FResolveCacheKey Key;
		Key.Path = Path;
		Key.World = ObjWorld;

		FCachedResolution& Entry = ByKey.FindOrAdd(Key);
		Entry.WeakObj = Obj;
	}

	void FMTFHandleResolveCache::Clear()
	{
		FScopeLock Lock(&Mutex);
		ByKey.Reset();
	}

	void FMTFHandleResolveCache::EvictDeadWorldEntriesUnderLock()
	{
		for (TMap<FResolveCacheKey, FCachedResolution>::TIterator It = ByKey.CreateIterator(); It; ++It)
		{
			if (It.Key().World.Get() == nullptr)
			{
				It.RemoveCurrent();
			}
		}
	}
}
