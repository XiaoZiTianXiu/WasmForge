// Copyright Epic Games, Inc. All Rights Reserved.

#include "DerivedDataCacheStore.h"

#include "Async/UniqueLock.h"
#include "CoreGlobals.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataValue.h"
#include "Features/IModularFeatures.h"
#include "Serialization/CompactBinary.h"

namespace UE::DerivedData
{

FCacheStoreRequestTimer::FCacheStoreRequestTimer(FCacheStoreRequestStats& OutStats)
	: Stats(OutStats)
	, StartTime(FMonotonicTimePoint::Now())
{
}

void FCacheStoreRequestTimer::Stop()
{
	if (StartTime.IsInfinity())
	{
		return;
	}
	const FMonotonicTimePoint EndTime = FMonotonicTimePoint::Now();
	const bool bIsInGameThread = IsInGameThread();
	TUniqueLock Lock(Stats.Mutex.Get());
	(bIsInGameThread ? Stats.MainThreadTime : Stats.OtherThreadTime) += EndTime - StartTime;
	Stats.StartTime = FMath::Min(Stats.StartTime, StartTime);
	Stats.EndTime = FMath::Max(Stats.EndTime, EndTime);
	StartTime = FMonotonicTimePoint::Infinity();
}

void FCacheStoreRequestStats::AddLatency(const FMonotonicTimeSpan InLatency)
{
	if (Latency > InLatency)
	{
		Latency = InLatency;
	}
}

void FCacheStoreRequestStats::AddLogicalRead(const FCacheRecord& Record)
{
	if (const FCbObject& Meta = Record.GetMeta())
	{
		LogicalReadSize += Meta.GetSize();
	}

	for (const FValueWithId& Value : Record.GetValues())
	{
		AddLogicalRead(Value);
	}
}

void FCacheStoreRequestStats::AddLogicalRead(const FValue& Value)
{
	if (Value.HasData())
	{
		LogicalReadSize += Value.GetRawSize();
	}
}

void FCacheStoreRequestStats::AddLogicalWrite(const FValue& Value)
{
	if (Value.HasData())
	{
		LogicalWriteSize += Value.GetRawSize();
	}
}

constexpr static FLazyName CacheStoryFactoryFeatureName = "CacheStoreFactory";

FCacheStoreFactory::FCacheStoreFactory()
{
	IModularFeatures::Get().RegisterModularFeature(CacheStoryFactoryFeatureName, this);
}

FCacheStoreFactory::~FCacheStoreFactory()
{
	IModularFeatures::Get().UnregisterModularFeature(CacheStoryFactoryFeatureName, this);
}

FCacheStoreFactory::FCreateFunction* FCacheStoreFactory::FindFactory(FStringView SearchName)
{
	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	for (FCacheStoreFactory* Factory : ModularFeatures.GetModularFeatureImplementations<FCacheStoreFactory>(CacheStoryFactoryFeatureName))
	{
		if (Factory->Name.Equals(SearchName, ESearchCase::IgnoreCase))
		{
			return Factory->CreateFunction;
		}
	}
	return nullptr;
}

} // UE::DerivedData
