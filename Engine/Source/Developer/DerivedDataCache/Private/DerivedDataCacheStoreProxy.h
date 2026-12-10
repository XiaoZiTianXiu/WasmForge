// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "DerivedDataCacheStore.h"
#include "Templates/UniquePtr.h"

namespace UE::DerivedData
{

/**
 * Base class for cache store proxies.
 *
 * A cache store proxy is a cache store that modifies the behavior of another cache store.
 * Use a derived class as the owner when constructing the inner cache store.
 */
class FCacheStoreProxy : public ICacheStore, public ICacheStoreOwner
{
public:
	explicit FCacheStoreProxy(ICacheStoreOwner& InOuterOwner)
		: OuterOwner(InOuterOwner)
	{
	}

	FCacheStoreIndex Add(const FSharedString& Name, ICacheStore* CacheStore, ECacheStoreFlags Flags) override
	{
		check(!InnerStore);
		InnerStore.Reset(CacheStore);
		InnerStoreName = Name;
		return OuterOwner.Add(Name, this, Flags);
	}

	void SetFlags(ICacheStore* CacheStore, ECacheStoreFlags Flags) override
	{
		check(CacheStore == InnerStore.Get());
		OuterOwner.SetFlags(this, Flags);
	}

	bool HasAllFlags(ECacheStoreFlags Flags) const override
	{
		return OuterOwner.HasAllFlags(Flags);
	}

	void AddMaintainer(ICacheStoreMaintainer* Maintainer) override
	{
		OuterOwner.AddMaintainer(Maintainer);
	}

	void RemoveMaintainer(ICacheStoreMaintainer* Maintainer) override
	{
		OuterOwner.RemoveMaintainer(Maintainer);
	}

	int32 AddToAsyncTaskCounter(int32 Value) override
	{
		return OuterOwner.AddToAsyncTaskCounter(Value);
	}

	ICacheStoreStats* CreateStats(ICacheStore* CacheStore, ECacheStoreFlags Flags, FStringView Type, FStringView Name, FStringView Path) override
	{
		check(CacheStore == InnerStore.Get());
		return OuterOwner.CreateStats(this, Flags, Type, Name, Path);
	}

	void DestroyStats(ICacheStoreStats* Stats) override
	{
		OuterOwner.DestroyStats(Stats);
	}

	void LegacyStats(FDerivedDataCacheStatsNode& OutNode) const override
	{
		OuterOwner.LegacyStats(OutNode);
	}

	void LegacyResourceStats(TArray<FDerivedDataCacheResourceStat>& OutStats) const override
	{
		OuterOwner.LegacyResourceStats(OutStats);
	}

	bool IsShuttingDown() const override
	{
		return OuterOwner.IsShuttingDown();
	}

	void SetShuttingDown() override
	{
		OuterOwner.SetShuttingDown();
	}

	void WaitForIdle() override
	{
		OuterOwner.WaitForIdle();
	}

	void PostOwnerWaitForIdle() override
	{
		check(InnerStore);
		InnerStore->PostOwnerWaitForIdle();
	}

protected:
	ICacheStore* GetInnerStore() const
	{
		check(InnerStore);
		return InnerStore.Get();
	}

	const FSharedString& GetInnerStoreName() const
	{
		check(InnerStore);
		return InnerStoreName;
	}

	void DestroyInnerStore()
	{
		InnerStore.Reset();
		InnerStoreName.Reset();
	}

private:
	ICacheStoreOwner& OuterOwner;
	TUniquePtr<ICacheStore> InnerStore;
	FSharedString InnerStoreName;
};

} // UE::DerivedData
