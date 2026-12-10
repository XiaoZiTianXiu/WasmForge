// Copyright Epic Games, Inc. All Rights Reserved.

#include "DerivedDataCache.h"
#include "DerivedDataCacheInterface.h"

#include "AnalyticsEventAttribute.h"
#include "Async/AsyncWork.h"
#include "Async/InheritedContext.h"
#include "Async/Mutex.h"
#include "Async/TaskGraphInterfaces.h"
#include "Async/UniqueLock.h"
#include "Containers/Map.h"
#include "DDCCleanup.h"
#include "DerivedDataCache.h"
#include "DerivedDataCacheMaintainer.h"
#include "DerivedDataCachePrivate.h"
#include "DerivedDataCacheUsageStats.h"
#include "DerivedDataPluginInterface.h"
#include "DerivedDataPrivate.h"
#include "DerivedDataRequest.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataThreadPoolTask.h"
#include "Experimental/ZenServerInterface.h"
#include "HAL/ThreadSafeCounter.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CookStats.h"
#include "Stats/Stats.h"
#include "Stats/StatsMisc.h"
#include <atomic>

DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Gets"),       STAT_DDC_NumGets,       STATGROUP_DDC);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Puts"),       STAT_DDC_NumPuts,       STATGROUP_DDC);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Build"),      STAT_DDC_NumBuilds,     STATGROUP_DDC);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Exists"),     STAT_DDC_NumExist,      STATGROUP_DDC);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Sync Get Time"),  STAT_DDC_SyncGetTime,   STATGROUP_DDC);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("ASync Wait Time"),STAT_DDC_ASyncWaitTime, STATGROUP_DDC);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Sync Put Time"),  STAT_DDC_PutTime,       STATGROUP_DDC);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Sync Build Time"),STAT_DDC_SyncBuildTime, STATGROUP_DDC);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Exists Time"),    STAT_DDC_ExistTime,     STATGROUP_DDC);

//#define DDC_SCOPE_CYCLE_COUNTER(x) QUICK_SCOPE_CYCLE_COUNTER(STAT_ ## x)
#define DDC_SCOPE_CYCLE_COUNTER(x) TRACE_CPUPROFILER_EVENT_SCOPE(x);

#if ENABLE_COOK_STATS
#include "DerivedDataCacheUsageStats.h"
namespace UE::DerivedData::CookStats
{
	// Use to prevent potential divide by zero issues
	inline double SafeDivide(const int64 Numerator, const int64 Denominator)
	{
		return Denominator != 0 ? (double)Numerator / (double)Denominator : 0.0;
	}

	// AddCookStats cannot be a lambda because of false positives in static analysis.
	// See https://developercommunity.visualstudio.com/content/problem/576913/c6244-regression-in-new-lambda-processorpermissive.html
	static void AddCookStats(FCookStatsManager::AddStatFuncRef AddStat)
	{
		FDerivedDataCacheInterface& Cache = GetDerivedDataCacheRef();

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		TSharedRef<FDerivedDataCacheStatsNode> RootNode = Cache.GatherUsageStats();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		{
			const FString StatName(TEXT("DDC.Usage"));
			for (const auto& UsageStatPair : RootNode->ToLegacyUsageMap())
			{
				UsageStatPair.Value.LogStats(AddStat, StatName, UsageStatPair.Key);
			}
		}

		TArray<TSharedRef<const FDerivedDataCacheStatsNode>> Nodes;
		RootNode->ForEachDescendant([&Nodes](TSharedRef<const FDerivedDataCacheStatsNode> Node)
		{
			if (Node->Children.IsEmpty())
			{
				Nodes.Add(Node);
			}
		});

		// Now lets add some summary data to that applies some crazy knowledge of how we set up our DDC. The goal 
		// is to print out the global hit rate, and the hit rate of the local and shared DDC.
		// This is done by adding up the total get/miss calls the root node receives.
		// Then we find the FileSystem nodes that correspond to the local and shared cache using some hacky logic to detect a "network drive".
		// If the DDC graph ever contains more than one local or remote filesystem, this will only find one of them.
		{
			const TSharedRef<const FDerivedDataCacheStatsNode>* LocalNode = Nodes.FindByPredicate([](TSharedRef<const FDerivedDataCacheStatsNode> Node) { return Node->GetCacheType() == TEXT("File System") && Node->IsLocal(); });
			const TSharedRef<const FDerivedDataCacheStatsNode>* SharedNode = Nodes.FindByPredicate([](TSharedRef<const FDerivedDataCacheStatsNode> Node) { return Node->GetCacheType() == TEXT("File System") && !Node->IsLocal(); });
			const TSharedRef<const FDerivedDataCacheStatsNode>* CloudNode = Nodes.FindByPredicate([](TSharedRef<const FDerivedDataCacheStatsNode> Node) { return Node->GetCacheType() == TEXT("Unreal Cloud DDC"); });
			const TSharedRef<const FDerivedDataCacheStatsNode>* ZenLocalNode = Nodes.FindByPredicate([](TSharedRef<const FDerivedDataCacheStatsNode> Node) { return Node->GetCacheType() == TEXT("Zen") && Node->IsLocal(); });
			const TSharedRef<const FDerivedDataCacheStatsNode>* ZenRemoteNode = Nodes.FindByPredicate([](TSharedRef<const FDerivedDataCacheStatsNode> Node) { return (Node->GetCacheType() == TEXT("Zen") || Node->GetCacheType() == TEXT("Horde")) && !Node->IsLocal(); });

			const FDerivedDataCacheUsageStats& RootStats = RootNode->UsageStats.CreateConstIterator().Value();
			
			int64 LocalGetHits = 0;
			int64 LocalGetMisses = 0;
			FDerivedDataCacheSpeedStats LocalSpeedStats;
			if (LocalNode)
			{
				const FDerivedDataCacheUsageStats& UsageStats = (*LocalNode)->UsageStats.CreateConstIterator().Value();
				LocalGetHits += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
				LocalGetMisses += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
				LocalSpeedStats = (*LocalNode)->SpeedStats;
			}
			
			int64 ZenLocalGetHits = 0;
			int64 ZenLocalGetMisses = 0;
			FDerivedDataCacheSpeedStats ZenLocalSpeedStats;
			if (ZenLocalNode)
			{
				const FDerivedDataCacheUsageStats& UsageStats = (*ZenLocalNode)->UsageStats.CreateConstIterator().Value();
				ZenLocalGetHits += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
				ZenLocalGetMisses += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
				ZenLocalSpeedStats = (*ZenLocalNode)->SpeedStats;

				LocalGetHits = ZenLocalGetHits;
				LocalGetMisses = ZenLocalGetMisses;
				LocalSpeedStats = ZenLocalSpeedStats;
			}			

			const int64 ZenLocalGetTotal = ZenLocalGetHits + ZenLocalGetMisses;	
			const int64 LocalGetTotal = LocalGetHits + LocalGetMisses;

			int64 SharedGetHits = 0;
			int64 SharedGetMisses = 0;
			FDerivedDataCacheSpeedStats SharedSpeedStats;
			if (SharedNode)
			{
				// The shared DDC is only queried if the local one misses (or there isn't one). So it's hit rate is technically 
				const FDerivedDataCacheUsageStats& UsageStats = (*SharedNode)->UsageStats.CreateConstIterator().Value();
				SharedGetHits += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
				SharedGetMisses += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
				SharedSpeedStats = (*SharedNode)->SpeedStats;
			}
			const int64 SharedGetTotal = SharedGetHits + SharedGetMisses;

			int64 ZenRemoteGetHits = 0;
			int64 ZenRemoteGetMisses = 0;
			FDerivedDataCacheSpeedStats ZenRemoteSpeedStats;
			if (ZenRemoteNode)
			{
				const FDerivedDataCacheUsageStats& UsageStats = (*ZenRemoteNode)->UsageStats.CreateConstIterator().Value();
				ZenRemoteGetHits += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
				ZenRemoteGetMisses += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
				ZenRemoteSpeedStats = (*ZenRemoteNode)->SpeedStats;
			}
			const int64 ZenRemoteGetTotal = ZenRemoteGetHits + ZenRemoteGetMisses;

			int64 CloudGetHits = 0;
			int64 CloudGetMisses = 0;
			FDerivedDataCacheSpeedStats CloudSpeedStats;
			if (CloudNode)
			{
				const FDerivedDataCacheUsageStats& UsageStats = (*CloudNode)->UsageStats.CreateConstIterator().Value();
				CloudGetHits += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
				CloudGetMisses += UsageStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
				CloudSpeedStats = (*CloudNode)->SpeedStats;
			}
			const int64 CloudGetTotal = CloudGetHits + CloudGetMisses;

			const int64 RootGetHits = RootStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
			const int64 RootGetMisses = RootStats.GetStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
			const int64 RootGetTotal = RootGetHits + RootGetMisses;

			const int64 RootPutHits = RootStats.PutStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Hit, FCookStats::CallStats::EStatType::Counter);
			const int64 RootPutMisses = RootStats.PutStats.GetAccumulatedValueAnyThread(FCookStats::CallStats::EHitOrMiss::Miss, FCookStats::CallStats::EStatType::Counter);
			const int64 RootPutTotal = RootPutHits + RootPutMisses;

			AddStat(TEXT("DDC.Summary"), FCookStatsManager::CreateKeyValueArray(
				TEXT("BackEnd"), Cache.GetGraphName(),
				TEXT("HasLocalCache"), LocalNode || ZenLocalNode,
				TEXT("HasSharedCache"), SharedNode || ZenRemoteNode,
				TEXT("HasCloudCache"), !!CloudNode,
				TEXT("HasZenCache"), ZenLocalNode || ZenRemoteNode,
				TEXT("TotalGetHits"), RootGetHits,
				TEXT("TotalGetMisses"), RootGetMisses,
				TEXT("TotalGets"), RootGetTotal,
				TEXT("TotalGetHitPct"), SafeDivide(RootGetHits, RootGetTotal),
				TEXT("GetMissPct"), SafeDivide(RootGetMisses, RootGetTotal),
				TEXT("TotalPutHits"), RootPutHits,
				TEXT("TotalPutMisses"), RootPutMisses,
				TEXT("TotalPuts"), RootPutTotal,	
				TEXT("TotalPutHitPct"), SafeDivide(RootPutHits, RootPutTotal),	
				TEXT("PutMissPct"), SafeDivide(RootPutMisses, RootPutTotal),
				TEXT("LocalGetHits"), LocalGetHits,
				TEXT("LocalGetMisses"), LocalGetMisses,
				TEXT("LocalGetTotal"), LocalGetTotal,
				TEXT("LocalGetHitPct"), SafeDivide(LocalGetHits, LocalGetTotal),
				TEXT("SharedGetHits"), SharedGetHits,
				TEXT("SharedGetTotal"), SharedGetTotal,
				TEXT("SharedGetHitPct"), SafeDivide(SharedGetHits, SharedGetTotal),
				TEXT("ZenLocalGetHits"), ZenLocalGetHits,
				TEXT("ZenLocalGetTotal"), ZenLocalGetTotal,
				TEXT("ZenLocalGetHitPct"), SafeDivide(ZenLocalGetHits, ZenLocalGetTotal),
				TEXT("ZenRemoteGetHits"), ZenRemoteGetHits,
				TEXT("ZenRemoteGetTotal"), ZenRemoteGetTotal,
				TEXT("ZenRemoteGetHitPct"), SafeDivide(ZenRemoteGetHits, ZenRemoteGetTotal),
				TEXT("ZenRemoteReadSpeed"), ZenRemoteSpeedStats.ReadSpeedMBs,
				TEXT("ZenRemoteWriteSpeed"), ZenRemoteSpeedStats.WriteSpeedMBs,
				TEXT("ZenRemoteLatency"), ZenRemoteSpeedStats.LatencyMS,
				TEXT("CloudGetHits"), CloudGetHits,
				TEXT("CloudGetTotal"), CloudGetTotal,
				TEXT("CloudGetHitPct"), SafeDivide(CloudGetHits, CloudGetTotal),
				TEXT("LocalLatency"), LocalSpeedStats.LatencyMS,
				TEXT("LocalReadSpeed"), LocalSpeedStats.ReadSpeedMBs,
				TEXT("LocalWriteSpeed"), LocalSpeedStats.WriteSpeedMBs,
				TEXT("SharedLatency"), SharedSpeedStats.LatencyMS,
				TEXT("SharedReadSpeed"), SharedSpeedStats.ReadSpeedMBs,
				TEXT("SharedWriteSpeed"), SharedSpeedStats.WriteSpeedMBs,
				TEXT("CloudLatency"), CloudSpeedStats.LatencyMS,
				TEXT("CloudReadSpeed"), CloudSpeedStats.ReadSpeedMBs,
				TEXT("CloudWriteSpeed"), CloudSpeedStats.WriteSpeedMBs
			));
		}
	}

	FCookStatsManager::FAutoRegisterCallback RegisterCookStats(AddCookStats);
}
#endif

void GatherDerivedDataCacheSummaryStats(FDerivedDataCacheSummaryStats& DDCSummaryStats);

/** Whether we want to verify the DDC (pass in -VerifyDDC on the command line)*/
bool GVerifyDDC = false;

namespace UE::DerivedData
{

FCachePutResponse FCachePutRequest::MakeResponse(const EStatus Status) const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS;
	return {Name, Record.GetKey(), ApplySkipPolicy(Record, Policy), UserData, Status};
	PRAGMA_ENABLE_DEPRECATION_WARNINGS;
}

FCacheGetResponse FCacheGetRequest::MakeResponse(const EStatus Status) const
{
	return {Name, FCacheRecord(Key), UserData, Status};
}

FCachePutValueResponse FCachePutValueRequest::MakeResponse(const EStatus Status) const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS;
	return {Name, Key, ApplySkipPolicy(Value, Policy), UserData, Status};
	PRAGMA_ENABLE_DEPRECATION_WARNINGS;
}

FCacheGetValueResponse FCacheGetValueRequest::MakeResponse(const EStatus Status) const
{
	return {Name, Key, {}, UserData, Status};
}

FCacheGetChunkResponse FCacheGetChunkRequest::MakeResponse(const EStatus Status) const
{
	return {Name, Key, Id, RawOffset, 0, {}, {}, UserData, Status};
}

} // UE::DerivedData

namespace UE::DerivedData::Private
{

class FLegacyFetchOrBuildTask
{
public:
	FLegacyFetchOrBuildTask(
		ICacheEx& InCache,
		FStringView InDebugContext,
		const TCHAR* InCacheKey,
		FDerivedDataPluginInterface* InDataDeriver,
		EPriority InPriority)
		: Cache(InCache)
		, StoreOwner(InCache.GetCacheStoreOwner())
		, DebugContext(InDebugContext)
		, CacheKey(InCacheKey)
		, DataDeriver(InDataDeriver)
		, Owner(InPriority)
	{
	}

	~FLegacyFetchOrBuildTask()
	{
		Owner.Wait();
		delete DataDeriver;
		DataDeriver = nullptr;
	}

	/** Start an async fetch and build. Call WaitAsync() before accessing any outputs. */
	void StartAsync()
	{
		StoreOwner.AddToAsyncTaskCounter(1);
		BeginGet();
	}

	/** Poll whether an async fetch and build is complete. */
	bool PollAsync() const
	{
		return Owner.Poll();
	}

	/** Wait for an async fetch and build. */
	void WaitAsync()
	{
		Owner.Wait();

		if (bNeedsSyncBuild)
		{
			{
				FRequestBarrier Barrier(Owner);
				ExecuteBuild(Status == EStatus::Ok ? EBuildMode::Verify : EBuildMode::Normal);
			}
			Owner.Wait();
		}
	}

	/** Execute the fetch and build synchronously. */
	void ExecuteSync()
	{
		StartAsync();
		WaitAsync();
	}

	inline TArray64<uint8>& GetData() { return Data; }
	inline EStatus GetStatus() const { return Status; }
	inline bool GetDataWasBuilt() const { return bDataWasBuilt; }

private:
	enum class EBuildMode { Normal, Verify };
	enum class EBuildThread { Unknown, Caller };

	void BeginGet()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DDC_Get);
		ContinueCounter.store(2, std::memory_order_relaxed);

		INC_DWORD_STAT(STAT_DDC_NumGets);
		STAT(double ThisTime = 0);
		{
			SCOPE_SECONDS_COUNTER(ThisTime);
			FRequestBarrier Barrier(Owner);
			FCacheGetValueRequest Request;
			Request.Name = DebugContext;
			Request.Key = ConvertLegacyCacheKey(CacheKey);
			Cache.GetValue({Request}, Owner,
				[this](FCacheGetValueResponse&& Response)
				{
					const uint64 RawSize = Response.Value.GetRawSize();
					if (Response.Status == EStatus::Ok && (RawSize == 0 || RawSize > MAX_int64))
					{
						Response.Status = EStatus::Error;
					}
					if (Response.Status == EStatus::Ok)
					{
						const FCompositeBuffer RawData = Response.Value.GetData().DecompressToComposite();
						Data.Reset(int64(RawSize));
						for (const FSharedBuffer& Segment : RawData.GetSegments())
						{
							Data.Append(static_cast<const uint8*>(Segment.GetData()), int64(Segment.GetSize()));
						}
						UE_CLOG(Data.Num() != int64(RawSize), LogDerivedDataCache, Display,
							TEXT("Copied %" INT64_FMT " bytes when %" INT64_FMT " bytes were expected for %s from '%s'"),
							Data.Num(), int64(RawSize), *CacheKey, *Response.Name);
					}
					Status = Response.Status;
					if (ContinueCounter.fetch_sub(1, std::memory_order_release) == 1)
					{
						EndGet(EBuildThread::Unknown);
					}
				});
		}
		INC_FLOAT_STAT_BY(STAT_DDC_SyncGetTime, Owner.GetPriority() == EPriority::Blocking ? (float)ThisTime : 0.0f);

		if (Owner.GetPriority() == EPriority::Blocking)
		{
			// Wait here to allow blocking requests to continue on this thread even when the cache needed to
			// switch threads to process the request.
			Owner.Wait();
		}

		if (ContinueCounter.fetch_sub(1, std::memory_order_acquire) == 1)
		{
			FRequestBarrier Barrier(Owner);
			EndGet(EBuildThread::Caller);
		}
	}

	void EndGet(EBuildThread BuildThread)
	{
		if (Status == EStatus::Ok && GVerifyDDC && DataDeriver && DataDeriver->IsDeterministic())
		{
			BeginBuild(EBuildMode::Verify, BuildThread);
		}
		else if (Status == EStatus::Error && DataDeriver)
		{
			bDataWasBuilt = true;
			BeginBuild(EBuildMode::Normal, BuildThread);
		}
		else
		{
			EndTask();
		}
	}

	void BeginBuild(EBuildMode BuildMode, EBuildThread BuildThread)
	{
		if (DataDeriver->IsBuildThreadsafe())
		{
			Owner.LaunchTask(*DebugContext, [this, BuildMode] { ExecuteBuild(BuildMode); });
		}
		else if (BuildThread == EBuildThread::Caller)
		{
			ExecuteBuild(BuildMode);
		}
		else
		{
			bNeedsSyncBuild = true;
		}
	}

	void ExecuteBuild(EBuildMode BuildMode)
	{
		if (Owner.IsCanceled())
		{
			Status = EStatus::Canceled;
			EndTask();
			return;
		}

		TArray64<uint8> BuildData;

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DDC_Build);

			INC_DWORD_STAT(STAT_DDC_NumBuilds);
			STAT(double ThisTime = 0);
			{
				SCOPE_SECONDS_COUNTER(ThisTime);
				TArray<uint8> Data32;
				Status = DataDeriver->Build(Data32) ? EStatus::Ok : EStatus::Error;
				BuildData = TArray64<uint8>(MoveTemp(Data32));
			}
			INC_FLOAT_STAT_BY(STAT_DDC_SyncBuildTime, Owner.GetPriority() == EPriority::Blocking || bNeedsSyncBuild ? (float)ThisTime : 0.0f);
		}

		EndBuild(BuildMode, MoveTemp(BuildData));
	}

	void EndBuild(EBuildMode BuildMode, TArray64<uint8>&& BuildData)
	{
		if (Status == EStatus::Ok && BuildMode == EBuildMode::Verify)
		{
			const bool bMatchesInSize = Data.Num() == BuildData.Num();
			bool bDifferentMemory = !bMatchesInSize;
			int64 DifferentOffset = 0;
			if (bMatchesInSize)
			{
				for (int64 Index = 0, Count = Data.Num(); Index < Count; ++Index)
				{
					if (Data[Index] != BuildData[Index])
					{
						bDifferentMemory = true;
						DifferentOffset = Index;
						break;
					}
				}
			}

			if (!bMatchesInSize || bDifferentMemory)
			{
				FString ErrMsg = FString::Printf(TEXT("There is a mismatch between the DDC data and the generated data for plugin (%s) for asset (%s). BytesInDDC:%" INT64_FMT ", BytesGenerated:%" INT64_FMT ", bDifferentMemory:%d, Offset:%" INT64_FMT),
					DataDeriver->GetPluginName(), *DataDeriver->GetDebugContextString(), Data.Num(), BuildData.Num(), bDifferentMemory, DifferentOffset);
				ensureMsgf(false, TEXT("%s"), *ErrMsg);
				UE_LOGF(LogDerivedDataCache, Error, "%ls", *ErrMsg);
			}
		}

		delete DataDeriver;
		DataDeriver = nullptr;

		if (Status == EStatus::Ok && BuildMode == EBuildMode::Normal)
		{
			Data = MoveTemp(BuildData);
			BeginAsyncPut();
		}

		EndTask();
	}

	void BeginAsyncPut()
	{
		check(Data.Num());

		TRACE_CPUPROFILER_EVENT_SCOPE(DDC_Put);

		INC_DWORD_STAT(STAT_DDC_NumPuts);
		STAT(double ThisTime = 0);
		{
			SCOPE_SECONDS_COUNTER(ThisTime);
			FCachePutValueRequest Request;
			Request.Name = DebugContext;
			Request.Key = ConvertLegacyCacheKey(CacheKey);
			Request.Value = FValue::Compress(FSharedBuffer::Clone(Data.GetData(), Data.Num()));
			FRequestOwner AsyncOwner(EPriority::Normal);
			Cache.PutValue({Request}, AsyncOwner, [](auto&&) {});
			AsyncOwner.KeepAlive();
		}
		INC_FLOAT_STAT_BY(STAT_DDC_PutTime, Owner.GetPriority() == EPriority::Blocking ? (float)ThisTime : 0.0f);
	}

	void EndTask()
	{
		if (Status != EStatus::Ok)
		{
			Data.Empty();
		}
		StoreOwner.AddToAsyncTaskCounter(-1);
	}

	ICache& Cache;
	ICacheStoreOwner& StoreOwner;
	FSharedString DebugContext;
	FString CacheKey;
	FDerivedDataPluginInterface* DataDeriver;
	FRequestOwner Owner;
	TArray64<uint8> Data;
	EStatus Status = EStatus::Error;
	bool bNeedsSyncBuild = false;
	bool bDataWasBuilt = false;

	/** Counter to control where to continue execution from. Avoids confusing scoping of timers. */
	std::atomic<uint8> ContinueCounter = 0;
};

const TCHAR* GetDefaultCacheGraphName();
ICacheEx* CreateStaticCache(FSharedString& OutGraphName);

/**
 * Implementation of the derived data cache
 * This API is fully threadsafe
**/
class FDerivedDataCache final : public FDerivedDataCacheInterface, public IDDCCleanup
{
public:
	/** Constructor, called once to cereate a singleton **/
	FDerivedDataCache()
		: CurrentHandle(19248) // we will skip some potential handles to catch errors
	{
		Cache = CreateStaticCache(GraphName);
		Owner = &Cache->GetCacheStoreOwner();

		GVerifyDDC = FParse::Param(FCommandLine::Get(), TEXT("VerifyDDC"));

		UE_CLOGF(GVerifyDDC, LogDerivedDataCache, Display, "Items retrieved from the DDC will be verified (-VerifyDDC)");
	}

	/** Destructor, flushes all sync tasks **/
	~FDerivedDataCache()
	{
		WaitForQuiescence(true);
		FScopeLock ScopeLock(&SynchronizationObject);
		PendingTasks.Empty();
		delete Cache;
	}

	virtual bool GetSynchronous(FDerivedDataPluginInterface* DataDeriver, TArray<uint8>& OutData, bool* bDataWasBuilt) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_GetSynchronous);
		check(DataDeriver);
		FString CacheKey = FDerivedDataCache::BuildCacheKey(DataDeriver);
		UE_LOGF(LogDerivedDataCache, VeryVerbose, "GetSynchronous %ls from '%ls'", *CacheKey, *DataDeriver->GetDebugContextString());
		FLegacyFetchOrBuildTask PendingTask(*Cache, DataDeriver->GetDebugContextString(), *CacheKey, DataDeriver, EPriority::Blocking);
		PendingTask.ExecuteSync();
		OutData = TArray<uint8>(MoveTemp(PendingTask.GetData()));
		if (bDataWasBuilt)
		{
			*bDataWasBuilt = PendingTask.GetDataWasBuilt();
		}
		return PendingTask.GetStatus() == EStatus::Ok;
	}

	virtual uint32 GetAsynchronous(FDerivedDataPluginInterface* DataDeriver) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_GetAsynchronous);
		const uint32 Handle = NextHandle();
		FString CacheKey = FDerivedDataCache::BuildCacheKey(DataDeriver);
		UE_LOGF(LogDerivedDataCache, VeryVerbose, "GetAsynchronous %ls from '%ls', Handle %d", *CacheKey, *DataDeriver->GetDebugContextString(), Handle);
		TUniquePtr<FLegacyFetchOrBuildTask> AsyncTask = MakeUnique<FLegacyFetchOrBuildTask>(*Cache, DataDeriver->GetDebugContextString(), *CacheKey, DataDeriver, EPriority::Normal);
		FLegacyFetchOrBuildTask* LocalAsyncTask = AsyncTask.Get();
		FScopeLock ScopeLock(&SynchronizationObject);
		check(!PendingTasks.Contains(Handle));
		PendingTasks.Add(Handle, MoveTemp(AsyncTask));
		LocalAsyncTask->StartAsync();
		check(Handle != 0);
		return Handle;
	}

	virtual bool PollAsynchronousCompletion(uint32 Handle) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_PollAsynchronousCompletion);
		FLegacyFetchOrBuildTask* AsyncTask = nullptr;
		{
			FScopeLock ScopeLock(&SynchronizationObject);
			if (TUniquePtr<FLegacyFetchOrBuildTask>* LocalAsyncTask = PendingTasks.Find(Handle))
			{
				AsyncTask = LocalAsyncTask->Get();
			}
		}
		check(AsyncTask);
		return AsyncTask->PollAsync();
	}

	virtual void WaitAsynchronousCompletion(uint32 Handle) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_WaitAsynchronousCompletion);
		STAT(double ThisTime = 0);
		{
			SCOPE_SECONDS_COUNTER(ThisTime);
			FLegacyFetchOrBuildTask* AsyncTask = nullptr;
			{
				FScopeLock ScopeLock(&SynchronizationObject);
				if (TUniquePtr<FLegacyFetchOrBuildTask>* LocalAsyncTask = PendingTasks.Find(Handle))
				{
					AsyncTask = LocalAsyncTask->Get();
				}
			}
			check(AsyncTask);
			AsyncTask->WaitAsync();
			UE_LOGF(LogDerivedDataCache, Verbose, "WaitAsynchronousCompletion, Handle %d", Handle);
		}
		INC_FLOAT_STAT_BY(STAT_DDC_ASyncWaitTime,(float)ThisTime);
	}

	template <typename DataType>
	bool GetAsynchronousResultsByHandle(uint32 Handle, DataType& OutData, bool* bOutDataWasBuilt)
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_GetAsynchronousResults);
		TUniquePtr<FLegacyFetchOrBuildTask> AsyncTask;
		{
			FScopeLock ScopeLock(&SynchronizationObject);
			PendingTasks.RemoveAndCopyValue(Handle, AsyncTask);
		}
		check(AsyncTask);
		const bool bDataWasBuilt = AsyncTask->GetDataWasBuilt();
		if (bOutDataWasBuilt)
		{
			*bOutDataWasBuilt = bDataWasBuilt;
		}
		if (AsyncTask->GetStatus() != EStatus::Ok)
		{
			UE_LOGF(LogDerivedDataCache, Verbose, "GetAsynchronousResults, bDataWasBuilt: %d, Handle %d, FAILED", (int32)bDataWasBuilt, Handle);
			return false;
		}

		UE_LOGF(LogDerivedDataCache, Verbose, "GetAsynchronousResults, bDataWasBuilt: %d, Handle %d, SUCCESS", (int32)bDataWasBuilt, Handle);
		OutData = DataType(MoveTemp(AsyncTask->GetData()));
		check(OutData.Num());
		return true;
	}

	virtual bool GetAsynchronousResults(uint32 Handle, TArray<uint8>& OutData, bool* bOutDataWasBuilt) override
	{
		return GetAsynchronousResultsByHandle(Handle, OutData, bOutDataWasBuilt);
	}

	virtual bool GetAsynchronousResults(uint32 Handle, TArray64<uint8>& OutData, bool* bOutDataWasBuilt) override
	{
		return GetAsynchronousResultsByHandle(Handle, OutData, bOutDataWasBuilt);
	}

	template <typename DataType>
	bool GetSynchronousByKey(const TCHAR* CacheKey, DataType& OutData, FStringView DebugContext)
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_GetSynchronous_Data);
		UE_LOGF(LogDerivedDataCache, VeryVerbose, "GetSynchronous %ls from '%.*ls'", CacheKey, DebugContext.Len(), DebugContext.GetData());
		FLegacyFetchOrBuildTask PendingTask(*Cache, DebugContext, CacheKey, nullptr, EPriority::Blocking);
		PendingTask.ExecuteSync();
		OutData = DataType(MoveTemp(PendingTask.GetData()));
		return PendingTask.GetStatus() == EStatus::Ok;
	}

	virtual bool GetSynchronous(const TCHAR* CacheKey, TArray<uint8>& OutData, FStringView DebugContext) override
	{
		return GetSynchronousByKey(CacheKey, OutData, DebugContext);
	}

	virtual bool GetSynchronous(const TCHAR* CacheKey, TArray64<uint8>& OutData, FStringView DebugContext) override
	{
		return GetSynchronousByKey(CacheKey, OutData, DebugContext);
	}

	virtual uint32 GetAsynchronous(const TCHAR* CacheKey, FStringView DebugContext) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_GetAsynchronous_Handle);
		const uint32 Handle = NextHandle();
		UE_LOGF(LogDerivedDataCache, VeryVerbose, "GetAsynchronous %ls from '%.*ls', Handle %d", CacheKey, DebugContext.Len(), DebugContext.GetData(), Handle);
		TUniquePtr<FLegacyFetchOrBuildTask> AsyncTask = MakeUnique<FLegacyFetchOrBuildTask>(*Cache, DebugContext, CacheKey, nullptr, EPriority::Normal);
		FLegacyFetchOrBuildTask* LocalAsyncTask = AsyncTask.Get();
		FScopeLock ScopeLock(&SynchronizationObject);
		check(!PendingTasks.Contains(Handle));
		PendingTasks.Add(Handle, MoveTemp(AsyncTask));
		LocalAsyncTask->StartAsync();
		check(Handle != 0);
		return Handle;
	}

	virtual void Put(const TCHAR* CacheKey, TArrayView64<const uint8> Data, FStringView DebugContext, bool bPutEvenIfExists = false) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_Put);
		UE_LOGF(LogDerivedDataCache, VeryVerbose, "Put %ls from '%.*ls'", CacheKey, DebugContext.Len(), DebugContext.GetData());
		STAT(double ThisTime = 0);
		{
			SCOPE_SECONDS_COUNTER(ThisTime);
			FCachePutValueRequest Request;
			Request.Name = DebugContext;
			Request.Key = ConvertLegacyCacheKey(CacheKey);
			Request.Value = FValue::Compress(FSharedBuffer::Clone(MakeMemoryView(Data)));
			Request.Policy = bPutEvenIfExists ? ECachePolicy::Store : ECachePolicy::Default;
			FRequestOwner AsyncOwner(EPriority::Normal);
			Cache->PutValue({Request}, AsyncOwner, [](auto&&) {});
			AsyncOwner.KeepAlive();
		}
		INC_FLOAT_STAT_BY(STAT_DDC_PutTime,(float)ThisTime);
		INC_DWORD_STAT(STAT_DDC_NumPuts);
	}

	virtual void MarkTransient(const TCHAR* CacheKey) override
	{
	}

	virtual bool CachedDataProbablyExists(const TCHAR* CacheKey) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_CachedDataProbablyExists);
		bool bResult;
		INC_DWORD_STAT(STAT_DDC_NumExist);
		STAT(double ThisTime = 0);
		{
			SCOPE_SECONDS_COUNTER(ThisTime);
			FCacheGetValueRequest Request;
			Request.Name = FSharedString(CacheKey);
			Request.Key = ConvertLegacyCacheKey(CacheKey);
			Request.Policy = ECachePolicy::Query | ECachePolicy::SkipData;
			FRequestOwner BlockingOwner(EPriority::Blocking);
			Cache->GetValue({Request}, BlockingOwner,
				[&bResult](FCacheGetValueResponse&& Response) { bResult = Response.Status == EStatus::Ok; });
			BlockingOwner.Wait();
		}
		INC_FLOAT_STAT_BY(STAT_DDC_ExistTime, (float)ThisTime);
		return bResult;
	}

	virtual TBitArray<> CachedDataProbablyExistsBatch(TConstArrayView<FString> CacheKeys) override
	{
		FMutex ResultMutex;
		TBitArray<> Result(false, CacheKeys.Num());
		if (!CacheKeys.IsEmpty())
		{
			DDC_SCOPE_CYCLE_COUNTER(DDC_CachedDataProbablyExistsBatch);
			INC_DWORD_STAT(STAT_DDC_NumExist);
			STAT(double ThisTime = 0);
			{
				SCOPE_SECONDS_COUNTER(ThisTime);
				TArray<FCacheGetValueRequest, TInlineAllocator<8>> Requests;
				int32 Index = 0;
				for (const FString& CacheKey : CacheKeys)
				{
					FCacheGetValueRequest& Request = Requests.AddDefaulted_GetRef();
					Request.Name = FSharedString(CacheKey);
					Request.Key = ConvertLegacyCacheKey(CacheKey);
					Request.Policy = ECachePolicy::Query | ECachePolicy::SkipData;
					Request.UserData = uint64(Index);
					++Index;
				}
				FRequestOwner BlockingOwner(EPriority::Blocking);
				Cache->GetValue(Requests, BlockingOwner,
					[&Result, &ResultMutex](FCacheGetValueResponse&& Response)
					{
						// Lock because it is not safe to write bits in the same word from different threads.
						TUniqueLock Lock(ResultMutex);
						Result[int32(Response.UserData)] = Response.Status == EStatus::Ok;
					});
				BlockingOwner.Wait();
			}
			INC_FLOAT_STAT_BY(STAT_DDC_ExistTime, (float)ThisTime);
		}
		return Result;
	}

	virtual bool AllCachedDataProbablyExists(TConstArrayView<FString> CacheKeys) override
	{
		return CacheKeys.Num() == 0 || CachedDataProbablyExistsBatch(CacheKeys).CountSetBits() == CacheKeys.Num();
	}

	virtual bool TryToPrefetch(TConstArrayView<FString> CacheKeys, FStringView DebugContext) override
	{
		if (!CacheKeys.IsEmpty())
		{
			DDC_SCOPE_CYCLE_COUNTER(DDC_TryToPrefetch);
			UE_LOGF(LogDerivedDataCache, VeryVerbose, "TryToPrefetch %d keys including %ls from '%.*ls'",
			CacheKeys.Num(), *CacheKeys[0], DebugContext.Len(), DebugContext.GetData());
			TArray<FCacheGetValueRequest, TInlineAllocator<8>> Requests;
			int32 Index = 0;
			const FSharedString Name = DebugContext;
			for (const FString& CacheKey : CacheKeys)
			{
				FCacheGetValueRequest& Request = Requests.AddDefaulted_GetRef();
				Request.Name = Name;
				Request.Key = ConvertLegacyCacheKey(CacheKey);
				Request.Policy = ECachePolicy::Default | ECachePolicy::SkipData;
				Request.UserData = uint64(Index);
				++Index;
			}
			std::atomic<bool> bOk = true;
			FRequestOwner BlockingOwner(EPriority::Blocking);
			Cache->GetValue(Requests, BlockingOwner,
				[&bOk](FCacheGetValueResponse&& Response)
				{
					if (Response.Status != EStatus::Ok)
					{
						bOk.store(false, std::memory_order_relaxed);
					}
				});
			BlockingOwner.Wait();
			return bOk.load(std::memory_order_relaxed);
		}
		return true;
	}

	void AddToAsyncCompletionCounter(int32 Addend) override
	{
		Owner->AddToAsyncTaskCounter(Addend);
	}

	bool AnyAsyncRequestsRemaining() const override
	{
		return Owner->AddToAsyncTaskCounter(0) > 0;
	}

	void WaitForQuiescence(bool bShutdown) override
	{
		DDC_SCOPE_CYCLE_COUNTER(DDC_WaitForQuiescence);
		if (bShutdown)
		{
			Owner->SetShuttingDown();
		}
		Owner->WaitForIdle();
	}

	/** Get whether a Shared Data Cache is in use */
	virtual bool GetUsingSharedDDC() const override
	{		
		return false;
	}

	virtual const TCHAR* GetGraphName() const override
	{
		return *GraphName;
	}

	virtual const TCHAR* GetDefaultGraphName() const override
	{
		return GetDefaultCacheGraphName();
	}

	virtual bool IsFinished() const override
	{
		return Cache->GetMaintainer().IsIdle();
	}

	virtual void WaitBetweenDeletes(bool bWait) override
	{
		if (!bWait)
		{
			Cache->GetMaintainer().BoostPriority();
		}
	}

	virtual void GatherUsageStats(TMap<FString, FDerivedDataCacheUsageStats>& UsageStats) override
	{
		GatherUsageStats()->GatherLegacyUsageStats(UsageStats, TEXT(" 0"));
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual TSharedRef<FDerivedDataCacheStatsNode> GatherUsageStats() const override
	{
		TSharedRef<FDerivedDataCacheStatsNode> Stats = MakeShared<FDerivedDataCacheStatsNode>();
		Owner->LegacyStats(Stats.Get());
		return Stats;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	virtual void GatherResourceStats(TArray<FDerivedDataCacheResourceStat>& DDCResourceStats) const override
	{
		Owner->LegacyResourceStats(DDCResourceStats);
	}

	virtual void GatherSummaryStats(FDerivedDataCacheSummaryStats& DDCSummaryStats) const override
	{
		GatherDerivedDataCacheSummaryStats(DDCSummaryStats);
	}

	void GatherVerificationStats(FDerivedDataCacheVerificationStats& OutStats) const override
	{
		Cache->GatherVerifyStats(OutStats);
	}

	/** Get event delegate for data cache notifications */
	PRAGMA_DISABLE_DEPRECATION_WARNINGS;
	virtual FOnDDCNotification& GetDDCNotificationEvent()
	{
		return DDCNotificationEvent;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS;

	ICache* GetCache() const
	{
		return Cache;
	}

protected:
	uint32 NextHandle()
	{
		return (uint32)CurrentHandle.Increment();
	}


private:

	/** 
	 * Internal function to build a cache key out of the plugin name, versions and plugin specific info
	 * @param	DataDeriver	plugin to produce the elements of the cache key.
	 * @return				Assembled cache key
	**/
	static FString BuildCacheKey(FDerivedDataPluginInterface* DataDeriver)
	{
		FString Result = FDerivedDataCacheInterface::BuildCacheKey(DataDeriver->GetPluginName(), DataDeriver->GetVersionString(), *DataDeriver->GetPluginSpecificCacheKeySuffix());
		return Result;
	}

	ICacheEx* Cache = nullptr;
	ICacheStoreOwner* Owner = nullptr;
	FSharedString GraphName;

	/** Counter used to produce unique handles **/
	FThreadSafeCounter			CurrentHandle;
	/** Object used for synchronization via a scoped lock **/
	FCriticalSection			SynchronizationObject;
	/** Map of handle to pending task **/
	TMap<uint32, TUniquePtr<FLegacyFetchOrBuildTask>> PendingTasks;

	PRAGMA_DISABLE_DEPRECATION_WARNINGS;
	/** Cache notification delegate */
	FOnDDCNotification DDCNotificationEvent;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS;
};

void CreateCache(ICache*& OutCache, FDerivedDataCacheInterface*& OutLegacyCache)
{
	LLM_SCOPE_BYTAG(DerivedDataCache);
	FDerivedDataCache* Cache = new FDerivedDataCache;
	OutCache = Cache->GetCache();
	OutLegacyCache = Cache;
}

} // UE::DerivedData::Private
