// Copyright Epic Games, Inc. All Rights Reserved.

#include "Algo/Accumulate.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Algo/Compare.h"
#include "Algo/Find.h"
#include "Algo/MinElement.h"
#include "Async/Mutex.h"
#include "Async/SharedLock.h"
#include "Async/SharedMutex.h"
#include "Async/SharedRecursiveMutex.h"
#include "Async/UniqueLock.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/SharedString.h"
#include "Containers/StaticArray.h"
#include "CoreGlobals.h"
#include "DerivedDataCache.h"
#include "DerivedDataCacheKey.h"
#include "DerivedDataCacheKeyFilter.h"
#include "DerivedDataCacheMaintainer.h"
#include "DerivedDataCacheMethod.h"
#include "DerivedDataCachePolicy.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataCacheReplay.h"
#include "DerivedDataCacheStats.h"
#include "DerivedDataCacheStore.h"
#include "DerivedDataCacheUsageStats.h"
#include "DerivedDataPrivate.h"
#include "DerivedDataRequest.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValue.h"
#include "DerivedDataValueId.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformAtomics.h"
#include "HAL/PlatformProcess.h"
#include "IO/IoHash.h"
#include "Logging/StructuredLog.h"
#include "Memory/CompositeBuffer.h"
#include "Memory/SharedBuffer.h"
#include "MemoryCacheStore.h"
#include "Misc/CommandLine.h"
#include "Misc/EnumClassFlags.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"
#include "Misc/StringBuilder.h"
#include "ProfilingDebugging/CookStats.h"
#include "Serialization/Archive.h"
#include "Serialization/CompactBinary.h"
#include "Templates/Invoke.h"
#include "Templates/RefCounting.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include <atomic>
#include <type_traits>

void GatherDerivedDataCacheResourceStats(TArray<FDerivedDataCacheResourceStat>& DDCResourceStats);

namespace UE::DerivedData
{

void CreateMemoryCacheStore(IMemoryCacheStore*& OutCache, const TCHAR* Name, const TCHAR* Config, ICacheStoreOwner& Owner);

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

class FCacheStoreHierarchy final : public ICacheEx, public ICacheStoreOwner, public ICacheStoreMaintainer
{
public:
	explicit FCacheStoreHierarchy(ICacheStoreOwner*& OutOwner, IMemoryCacheStore** OutMemoryCache = nullptr);
	~FCacheStoreHierarchy() final;

	// ICacheStoreOwner Interface

	FCacheStoreIndex Add(const FSharedString& Name, ICacheStore* CacheStore, ECacheStoreFlags Flags) final;
	void SetFlags(ICacheStore* CacheStore, ECacheStoreFlags Flags) final;

	bool HasAllFlags(ECacheStoreFlags Flags) const final;

	void AddMaintainer(ICacheStoreMaintainer* Maintainer) final;
	void RemoveMaintainer(ICacheStoreMaintainer* Maintainer) final;

	int32 AddToAsyncTaskCounter(int32 Value) final;

	ICacheStoreStats* CreateStats(ICacheStore* CacheStore, ECacheStoreFlags Flags, FStringView Type, FStringView Name, FStringView Path) final;
	void DestroyStats(ICacheStoreStats* Stats) final;

	void LegacyStats(FDerivedDataCacheStatsNode& OutNode) const final;
	void LegacyResourceStats(TArray<FDerivedDataCacheResourceStat>& OutStats) const final;

	bool IsShuttingDown() const final { return bShuttingDown.load(std::memory_order_relaxed); }
	void SetShuttingDown() final { bShuttingDown.store(true, std::memory_order_relaxed); }
	void WaitForIdle() final;

	// ICacheStoreMaintainer Interface

	bool IsIdle() const final;
	void BoostPriority() final;

	// ICache Interface

	void Put(
		TConstArrayView<FCachePutRequest> Requests,
		IRequestOwner& Owner,
		FOnCachePutComplete&& OnComplete) final;

	void Get(
		TConstArrayView<FCacheGetRequest> Requests,
		IRequestOwner& Owner,
		FOnCacheGetComplete&& OnComplete) final;

	void PutValue(
		TConstArrayView<FCachePutValueRequest> Requests,
		IRequestOwner& Owner,
		FOnCachePutValueComplete&& OnComplete) final;

	void GetValue(
		TConstArrayView<FCacheGetValueRequest> Requests,
		IRequestOwner& Owner,
		FOnCacheGetValueComplete&& OnComplete) final;

	void GetChunks(
		TConstArrayView<FCacheGetChunkRequest> Requests,
		IRequestOwner& Owner,
		FOnCacheGetChunkComplete&& OnComplete) final;

	ICacheStoreMaintainer& GetMaintainer() final { return *this; }

	// ICacheEx Interface

	ICacheStoreOwner& GetCacheStoreOwner() final { return *this; }

	void StartReplay(
		TNotNull<TUniquePtr<ICacheReplayWriter>> Writer,
		const FCacheKeyFilter& KeyFilter,
		const FCacheMethodFilter& MethodFilter) final;
	TNotNull<TUniquePtr<ICacheReplayWriter>> StopReplay() final;

	void Verify(const FCacheKeyFilter& Filter, ECacheVerifyPolicy Policy, FStringView DumpDirectory) final;
	void GatherVerifyStats(FDerivedDataCacheVerificationStats& OutStats) const final;

	template <typename PutRequestType, typename GetRequestType> struct TBatchParams;
	using FCacheRecordBatchParams = TBatchParams<FCachePutRequest, FCacheGetRequest>;
	using FCacheValueBatchParams = TBatchParams<FCachePutValueRequest, FCacheGetValueRequest>;

private:
	using ERequestOp = ECacheStoreRequestOp;
	using ERequestType = ECacheStoreRequestType;
	using FRequestStats = FCacheStoreRequestStats;
	using FRequestTimer = FCacheStoreRequestTimer;

	// Caller must hold a write lock on CacheStoresLock.
	void UpdateNodeFlags();

	void RecordStats(FCacheBucket Bucket, ERequestType Type, ERequestOp Op, EStatus Status, uint64 LogicalReadSize, uint64 LogicalWriteSize);

	template <typename StateType>
	void WriteReplayBatch(uint32 CapturedReplayEpoch, TConstArrayView<StateType> States, EPriority Priority);

	class FCounterEvent;
	class FDynamicRequestBarrier;

	class FBatchBase;
	template <typename Params> class TPutBatch;
	template <typename Params> class TGetBatch;

	class FGetChunksBatch;

	enum class ECacheStoreNodeFlags : uint32;
	FRIEND_ENUM_CLASS_FLAGS(ECacheStoreNodeFlags);

	[[nodiscard]] static ECachePolicy GetCombinedPolicy(const ECachePolicy Policy) { return Policy; }
	[[nodiscard]] static ECachePolicy GetCombinedPolicy(const FCacheRecordPolicy& Policy) { return Policy.GetRecordPolicy(); }

	[[nodiscard]] static ECachePolicy AddPolicy(ECachePolicy BasePolicy, ECachePolicy Policy) { return BasePolicy | (Policy & ~FCacheValuePolicy::PolicyMask); }
	[[nodiscard]] static ECachePolicy RemovePolicy(ECachePolicy BasePolicy, ECachePolicy Policy) { return BasePolicy & ~Policy; }
	[[nodiscard]] static FCacheRecordPolicy AddPolicy(const FCacheRecordPolicy& BasePolicy, ECachePolicy Policy);
	[[nodiscard]] static FCacheRecordPolicy RemovePolicy(const FCacheRecordPolicy& BasePolicy, ECachePolicy Policy);

	[[nodiscard]] static bool CanQuery(ECachePolicy Policy, ECacheStoreFlags Flags);
	[[nodiscard]] static bool CanStore(ECachePolicy Policy, ECacheStoreFlags Flags);
	[[nodiscard]] static bool CanStoreIfOk(ECachePolicy Policy, ECacheStoreNodeFlags Flags);
	[[nodiscard]] static bool CanQueryIfError(ECachePolicy Policy, ECacheStoreNodeFlags Flags);

	[[nodiscard]] static uint64 MeasureLogicalRecordSize(const FCacheRecord& Record);
	[[nodiscard]] static uint64 MeasureLogicalValueSize(const FValue& Value);

	struct FCacheStoreNode
	{
		inline void SetCacheFlags(ECacheStoreFlags NewCacheFlags)
		{
			using InternalType = std::make_signed_t<std::underlying_type_t<ECacheStoreFlags>>;
			FPlatformAtomics::AtomicStore(reinterpret_cast<InternalType*>(&CacheFlags), static_cast<InternalType>(NewCacheFlags));
		}
		inline ECacheStoreFlags GetCacheFlags() const 
		{
			return (ECacheStoreFlags)static_cast<std::underlying_type_t<ECacheStoreFlags>>(FPlatformAtomics::AtomicRead(reinterpret_cast<const std::make_signed_t<std::underlying_type_t<ECacheStoreFlags>>*>(&CacheFlags)));
		}

		FSharedString Name;
		ICacheStore* Cache{};
		ECacheStoreFlags CacheFlags{};
		ECacheStoreNodeFlags NodeFlags{};
		TArray<FCacheStoreStats*> CacheStats;
	};

	mutable FSharedRecursiveMutex NodesMutex;
	std::atomic<ECacheStoreNodeFlags> CombinedNodeFlags{};
	TArray<FCacheStoreNode, TInlineAllocator<8>> Nodes;
	IMemoryCacheStore* MemoryCache;
	FCacheStats CacheStats;
	std::atomic<int32> AsyncTaskCounter = 0;
	std::atomic<bool> bShuttingDown = false;

	TArray<ICacheStoreMaintainer*> CacheStoreMaintainers;
	mutable FSharedMutex CacheStoreMaintainerMutex;

	FCacheKeyFilter VerifyKeyFilter;
	FSharedString VerifyDumpDirectory;

	TMap<FCacheBucket, FDerivedDataCacheVerificationStat> VerifyStats;
	TSet<FCacheKey> VerifyTestedKeys;

	mutable FSharedMutex VerifyMutex;
	mutable FMutex VerifyStatsMutex;
	FMutex VerifyTestedMutex;

	bool bVerifyPutOnError = false;
	bool bVerifyWarnIfMissing = false;
	bool bVerifyErrorIfDiffers = false;

	/** Optional replay writer. Access must be guarded by ReplayMutex. */
	TUniquePtr<ICacheReplayWriter> ReplayWriter;
	/** Filter that selects which keys are recorded by ReplayWriter. Access must be guarded by ReplayMutex. */
	FCacheKeyFilter ReplayKeyFilter;
	/** Filter that selects which methods are recorded by ReplayWriter. Access must be guarded by ReplayMutex. */
	FCacheMethodFilter ReplayMethodFilter;
	/** Epoch that is even when disabled and odd when enabled. Captured by batches and must match when writing. */
	std::atomic<uint32> ReplayEpoch = 0;
	/** Mutex to guard usage of ReplayWriter and writes to ReplayEpoch. */
	mutable FSharedMutex ReplayMutex;
};

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

class FCacheStoreHierarchy::FCounterEvent
{
public:
	void Reset(int32 NewCount)
	{
		Count.store(NewCount, std::memory_order_relaxed);
	}

	bool Signal()
	{
		return Count.fetch_sub(1, std::memory_order_acq_rel) == 1;
	}

private:
	std::atomic<int32> Count = 0;
};

class FCacheStoreHierarchy::FDynamicRequestBarrier
{
public:
	FDynamicRequestBarrier() = default;
	FDynamicRequestBarrier(const FDynamicRequestBarrier&) = delete;
	FDynamicRequestBarrier& operator=(const FDynamicRequestBarrier&) = delete;

	void Begin(IRequestOwner& NewOwner)
	{
		if (!Owner)
		{
			Owner = &NewOwner;
			Barrier.Emplace(NewOwner, ERequestBarrierFlags::Priority);
		}
		check(Owner == &NewOwner);
	}

private:
	IRequestOwner* Owner = nullptr;
	TOptional<FRequestBarrier> Barrier;
};

class FCacheStoreHierarchy::FBatchBase
{
public:
	virtual ~FBatchBase() = default;

	void AddRef()
	{
		ReferenceCount.fetch_add(1, std::memory_order_relaxed);
	}

	void Release()
	{
		if (ReferenceCount.fetch_sub(1, std::memory_order_acq_rel) == 1)
		{
			delete this;
		}
	}

private:
	std::atomic<int32> ReferenceCount = 0;
};

template <typename PutRequestType, typename GetRequestType>
struct FCacheStoreHierarchy::TBatchParams
{
	using FPutRequest = PutRequestType;
	using FGetRequest = GetRequestType;
	using FPutResponse = decltype(DeclVal<FPutRequest>().MakeResponse(EStatus::Ok));
	using FGetResponse = decltype(DeclVal<FGetRequest>().MakeResponse(EStatus::Ok));
	using FOnPutComplete = TUniqueFunction<void (FPutResponse&& Response)>;
	using FOnGetComplete = TUniqueFunction<void (FGetResponse&& Response)>;
	using PutFunctionType = void (ICacheStore::*)(TConstArrayView<FPutRequest>, IRequestOwner&, FOnPutComplete&&);
	using GetFunctionType = void (ICacheStore::*)(TConstArrayView<FGetRequest>, IRequestOwner&, FOnGetComplete&&);
	static PutFunctionType Put();
	static GetFunctionType Get();
	static bool HasResponseData(const FGetResponse& Response);
	static bool MergeFromResponse(FGetResponse& OutResponse, const FGetResponse& Response);
	static void ModifyPolicyForResponse(decltype(FGetRequest::Policy)& Policy, const FGetResponse& Response) {}
	static FGetResponse FilterResponseByRequest(const FGetResponse& Response, const FGetRequest& Request);
	static FPutRequest MakePutRequest(const FGetResponse& Response, const FGetRequest& Request);
	static FGetRequest MakeGetRequest(const FPutRequest& Request, int32 RequestIndex);
	static uint64 MeasureLogicalSize(const FGetResponse& Response);
	static uint64 MeasureLogicalSize(const FPutRequest& Request);
	static ERequestType GetBatchType();

	static void VerifyUpdateTestsStats(FDerivedDataCacheVerificationStat& Stat, const FPutRequest& Request);
	static void VerifyUpdateMatchedStats(FDerivedDataCacheVerificationStat& Stat, const FPutRequest& Request);
	static void VerifyUpdateNotInCacheStats(FDerivedDataCacheVerificationStat& Stat, const FPutRequest& Request);
	static bool VerifyHasResponseValues(const FGetResponse& Response);
	static bool VerifyMetaEqual(const FPutRequest& Request, const FGetResponse& Response);
	static bool VerifyDataEqual(FCacheStoreHierarchy& Hierarchy, const FPutRequest& Request, const FGetResponse& Response);

	static void VerifyReportChangedValue(
		FCacheStoreHierarchy& Hierarchy,
		const FSharedString& Name,
		const FCacheKey& Key,
		const FValueId& Id,
		const FIoHash& NewRawHash,
		const FIoHash& OldRawHash,
		const FCompositeBuffer& NewRawData,
		const FCompositeBuffer& OldRawData)
	{
		TStringBuilder<32> IdString;
		if (Id.IsValid())
		{
			IdString << TEXT(' ') << Id;
		}

		UE_CLOGF(Hierarchy.bVerifyErrorIfDiffers, LogDerivedDataCache, Error,
			"Verify: Value%ls has hash %ls in the newly generated data and hash %ls in the cache for %ls from '%ls'.",
			*IdString, *WriteToString<48>(NewRawHash), *WriteToString<48>(OldRawHash), *WriteToString<96>(Key), *Name);

		if (Hierarchy.VerifyDumpDirectory.IsEmpty())
		{
			return;
		}

		const auto LogDataToFile = [&Hierarchy, &Name, &Key, &Id, &IdString](const FIoHash& RawHash, const FCompositeBuffer& RawData, FStringView Extension)
		{
			if (!RawData.IsNull())
			{
				TStringBuilder<256> Path(InPlace, Hierarchy.VerifyDumpDirectory);
				Path << Key.Bucket << TEXT('_') << Key.Hash;
				if (Id.IsValid())
				{
					Path << TEXT('_') << Id;
				}
				Path << Extension;
				if (TUniquePtr<FArchive> Ar{IFileManager::Get().CreateFileWriter(*Path, FILEWRITE_Silent)})
				{
					for (const FSharedBuffer& Segment : RawData.GetSegments())
					{
						Ar->Serialize(const_cast<void*>(Segment.GetData()), int64(Segment.GetSize()));
					}
				}
			}
			else
			{
				UE_LOGF(LogDerivedDataCache, Log,
					"Verify: Value%ls does not have data with hash %ls to save to disk for %ls from '%ls'.",
					*IdString, *WriteToString<48>(RawHash), *WriteToString<96>(Key), *Name);
			}
		};

		LogDataToFile(NewRawHash, NewRawData, TEXTVIEW(".verify"));
		LogDataToFile(OldRawHash, OldRawData, TEXTVIEW(".fromcache"));
	}
};

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

enum class FCacheStoreHierarchy::ECacheStoreNodeFlags : uint32
{
	None                    = 0,

	/** This node is preceded by a node that has the Store and Local flags. */
	HasStoreLocalNode       = 1 << 0,
	/** This node is preceded by a node that has the Store and Remote flags. */
	HasStoreRemoteNode      = 1 << 1,
	/** This node is preceded by a node that has the Store and (Local or Remote) flags. */
	HasStoreNode            = HasStoreLocalNode | HasStoreRemoteNode,

	/** This node is followed by a node that has the Query and Local flags. */
	HasQueryLocalNode       = 1 << 2,
	/** This node is followed by a node that has the Query and Remote flags. */
	HasQueryRemoteNode      = 1 << 3,
	/** This node is followed by a node that has the Query and (Local or Remote) flags. */
	HasQueryNode            = HasQueryLocalNode | HasQueryRemoteNode,
};

ENUM_CLASS_FLAGS(FCacheStoreHierarchy::ECacheStoreNodeFlags);

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

FCacheStoreHierarchy::FCacheStoreHierarchy(ICacheStoreOwner*& OutOwner, IMemoryCacheStore** OutMemoryCache)
{
	// Assign OutOwner before creating the memory cache because the memory cache adds itself to this owner.
	OutOwner = this;

	// Create a memory cache used to track in-flight puts. It is the first node added to the hierarchy to ensure
	// gets query it before any persistent cache stores. This ensures concurrent callers have read-after-write
	// visibility on puts that have not finished storing to the rest of the hierarchy.
	CreateMemoryCacheStore(MemoryCache, TEXT("Memory"), TEXT("-LocalOrRemote -ReadOnly -StopGetStore -NoStats"), *this);
	if (OutMemoryCache)
	{
		*OutMemoryCache = MemoryCache;
	}
}

FCacheStoreHierarchy::~FCacheStoreHierarchy()
{
	// Delete nodes separately before Nodes is destroyed because destroying stats depends on it.
	while (!Nodes.IsEmpty())
	{
		const int32 NodeIndex = Nodes.Num() - 1;
		FCacheStoreNode& Node = Nodes[NodeIndex];

		delete Node.Cache;

		if (Nodes.Num() <= NodeIndex)
		{
			// The node removed itself in its destructor.
			continue;
		}

		if (UNLIKELY(!Node.CacheStats.IsEmpty()))
		{
			FCacheStoreStats* Stats = Node.CacheStats[0];
			UE_LOGFMT(LogDerivedDataCache, Fatal,
				"Leaked stats for {Type} cache store '{Name}' with path '{Path}'.",
				Stats->Type, Stats->Name, Stats->Path);
		}

		Nodes.Pop(EAllowShrinking::No);
	}
}

FCacheStoreIndex FCacheStoreHierarchy::Add(const FSharedString& Name, ICacheStore* CacheStore, ECacheStoreFlags Flags)
{
	TUniqueLock Lock(NodesMutex);
	checkf(!Algo::FindBy(Nodes, CacheStore, &FCacheStoreNode::Cache),
		TEXT("Attempting to add a cache store that was previously registered to the hierarchy."));
	ON_SCOPE_EXIT { UpdateNodeFlags(); };
	return {(uint32)Nodes.Emplace(Name, CacheStore, Flags, ECacheStoreNodeFlags::None, TArray<FCacheStoreStats*>{})};
}

void FCacheStoreHierarchy::SetFlags(ICacheStore* CacheStore, ECacheStoreFlags Flags)
{
	// Doing this as a read lock and relying on atomic access to the Nodes' CacheFlags and the hierarchy's CombinedNodeFlags
	// to prevent a partial read/write from two concurrent executions.
	TSharedLock Lock(NodesMutex);
	FCacheStoreNode* Node = Algo::FindBy(Nodes, CacheStore, &FCacheStoreNode::Cache);
	checkf(!!Node, TEXT("Attempting to set flags on a cache store that is not registered to the hierarchy."));
	Node->SetCacheFlags(Flags);
	UpdateNodeFlags();
}

bool FCacheStoreHierarchy::HasAllFlags(ECacheStoreFlags Flags) const
{
	TSharedLock Lock(NodesMutex);
	ECacheStoreFlags CombinedFlags = ECacheStoreFlags::None;
	for (const FCacheStoreNode& Node : Nodes)
	{
		if (Node.Cache != MemoryCache)
		{
			CombinedFlags |= Node.GetCacheFlags();
		}
	}
	return EnumHasAllFlags(CombinedFlags, Flags);
}

void FCacheStoreHierarchy::AddMaintainer(ICacheStoreMaintainer* Maintainer)
{
	TUniqueLock Lock(CacheStoreMaintainerMutex);
	CacheStoreMaintainers.Add(Maintainer);
}

void FCacheStoreHierarchy::RemoveMaintainer(ICacheStoreMaintainer* Maintainer)
{
	TUniqueLock Lock(CacheStoreMaintainerMutex);
	CacheStoreMaintainers.Remove(Maintainer);
}

bool FCacheStoreHierarchy::IsIdle() const
{
	TSharedLock Lock(CacheStoreMaintainerMutex);
	return Algo::AllOf(CacheStoreMaintainers, &ICacheStoreMaintainer::IsIdle);
}

void FCacheStoreHierarchy::BoostPriority()
{
	TSharedLock Lock(CacheStoreMaintainerMutex);
	for (ICacheStoreMaintainer* Maintainer : CacheStoreMaintainers)
	{
		Maintainer->BoostPriority();
	}
}

int32 FCacheStoreHierarchy::AddToAsyncTaskCounter(int32 Value)
{
	return AsyncTaskCounter.fetch_add(Value);
}

void FCacheStoreHierarchy::UpdateNodeFlags()
{
	ECacheStoreNodeFlags OriginalCombinedFlags = CombinedNodeFlags.load();

	ECacheStoreNodeFlags StoreFlags = ECacheStoreNodeFlags::None;
	for (int32 Index = 0, Count = Nodes.Num(); Index < Count; ++Index)
	{
		FCacheStoreNode& Node = Nodes[Index];
		Node.NodeFlags = StoreFlags;
		ECacheStoreFlags CacheFlags = Node.GetCacheFlags();
		if (EnumHasAllFlags(CacheFlags, ECacheStoreFlags::Store | ECacheStoreFlags::Local))
		{
			StoreFlags |= ECacheStoreNodeFlags::HasStoreLocalNode;
		}
		if (EnumHasAllFlags(CacheFlags, ECacheStoreFlags::Store | ECacheStoreFlags::Remote))
		{
			StoreFlags |= ECacheStoreNodeFlags::HasStoreRemoteNode;
		}
	}

	ECacheStoreNodeFlags QueryFlags = ECacheStoreNodeFlags::None;
	for (int32 Index = Nodes.Num() - 1; Index >= 0; --Index)
	{
		FCacheStoreNode& Node = Nodes[Index];
		Node.NodeFlags |= QueryFlags;
		ECacheStoreFlags CacheFlags = Node.GetCacheFlags();
		if (EnumHasAllFlags(CacheFlags, ECacheStoreFlags::Query | ECacheStoreFlags::Local))
		{
			QueryFlags |= ECacheStoreNodeFlags::HasQueryLocalNode;
		}
		if (EnumHasAllFlags(CacheFlags, ECacheStoreFlags::Query | ECacheStoreFlags::Remote))
		{
			QueryFlags |= ECacheStoreNodeFlags::HasQueryRemoteNode;
		}
	}

	if (!CombinedNodeFlags.compare_exchange_strong(OriginalCombinedFlags, StoreFlags | QueryFlags))
	{
		UpdateNodeFlags();
	}
}

ICacheStoreStats* FCacheStoreHierarchy::CreateStats(ICacheStore* CacheStore, ECacheStoreFlags Flags, FStringView Type, FStringView Name, FStringView Path)
{
	TUniqueLock Lock(NodesMutex);
	for (FCacheStoreNode& Node : Nodes)
	{
		if (Node.Cache == CacheStore)
		{
			TUniquePtr<FCacheStoreStats> StoreStats(new FCacheStoreStats(CacheStats, Flags, Type, Name, Path));
			Node.CacheStats.Emplace(StoreStats.Get());

			TUniqueLock StatsLock(CacheStats.Mutex);
			CacheStats.StoreStats.Emplace(MoveTemp(StoreStats));

			return Node.CacheStats.Last();
		}
	}
	for (;;)
	{
		UE_LOGFMT(LogDerivedDataCache, Fatal,
			"Failed to find {Type} cache store '{Name}' with path '{Path}' when creating stats.", Type, Name, Path);
	}
}

void FCacheStoreHierarchy::DestroyStats(ICacheStoreStats* Stats)
{
	TUniqueLock Lock(NodesMutex);
	for (FCacheStoreNode& Node : Nodes)
	{
		if (Node.CacheStats.RemoveSingle((FCacheStoreStats*)Stats))
		{
			TUniqueLock StatsLock(CacheStats.Mutex);
			CacheStats.StoreStats.RemoveAll([Stats](TUniquePtr<FCacheStoreStats>& Match)
			{
				return Match.Get() == (FCacheStoreStats*)Stats;
			});
			return;
		}
	}
	UE_LOGFMT(LogDerivedDataCache, Fatal,
		"Failed to find {Type} cache store '{Name}' with path '{Path}' when destroying stats.",
		Stats->GetType(), Stats->GetName(), Stats->GetPath());
}

void FCacheStoreHierarchy::LegacyResourceStats(TArray<FDerivedDataCacheResourceStat>& OutStats) const
{
#if ENABLE_COOK_STATS
	using FCallStats = FCookStats::CallStats;
	using EHitOrMiss = FCallStats::EHitOrMiss;
	using EStatType = FCallStats::EStatType;

	TArray<const FCacheBucketStats*, TInlineAllocator<64>> Buckets;
	{
		TUniqueLock StatsLock(CacheStats.Mutex);
		for (const TUniquePtr<FCacheBucketStats>& Bucket : CacheStats.BucketStats)
		{
			Buckets.Add(Bucket.Get());
		}
	}

	TMap<FString, int32> BucketNameToIndex;

	for (const FCacheBucketStats* BucketStats : Buckets)
	{
		TUniqueLock Lock(BucketStats->Mutex);

		TStringBuilder<64> DisplayName;
		BucketStats->Bucket.ToDisplayName(DisplayName);
		FString BucketName(DisplayName);

		int32 Index;
		if (const int32* IndexPtr = BucketNameToIndex.Find(BucketName))
		{
			Index = *IndexPtr;
		}
		else
		{
			Index = OutStats.Emplace(BucketName);
			BucketNameToIndex.Add(BucketName, Index);
		}

		const int64 BuildCycles =
			BucketStats->GetStats.GetAccumulatedValueAnyThread(EHitOrMiss::Miss, EStatType::Cycles) +
			BucketStats->PutStats.GetAccumulatedValueAnyThread(EHitOrMiss::Hit, EStatType::Cycles);
		OutStats[Index] += FDerivedDataCacheResourceStat(BucketName, /*bIsGameThreadTime*/ false,
			double(BucketStats->GetStats.GetAccumulatedValueAnyThread(EHitOrMiss::Hit, EStatType::Cycles)) * FPlatformTime::GetSecondsPerCycle(),
			double(BucketStats->GetStats.GetAccumulatedValueAnyThread(EHitOrMiss::Hit, EStatType::Bytes)) / 1024.0 / 1024.0,
			BucketStats->GetStats.GetAccumulatedValueAnyThread(EHitOrMiss::Hit, EStatType::Counter),
			double(BuildCycles) * FPlatformTime::GetSecondsPerCycle(),
			double(BucketStats->PutStats.GetAccumulatedValueAnyThread(EHitOrMiss::Miss, EStatType::Bytes)) / 1024.0 / 1024.0,
			BucketStats->PutStats.GetAccumulatedValueAnyThread(EHitOrMiss::Hit, EStatType::Counter));

		const int64 MainThreadCycles =
			BucketStats->GetStats.GetAccumulatedValue(EHitOrMiss::Hit, EStatType::Cycles, /*bIsInGameThread*/ true) +
			BucketStats->GetStats.GetAccumulatedValue(EHitOrMiss::Miss, EStatType::Cycles, /*bIsInGameThread*/ true) +
			BucketStats->PutStats.GetAccumulatedValue(EHitOrMiss::Hit, EStatType::Cycles, /*bIsInGameThread*/ true) +
			BucketStats->PutStats.GetAccumulatedValue(EHitOrMiss::Miss, EStatType::Cycles, /*bIsInGameThread*/ true);
		OutStats[Index].GameThreadTimeSec += double(MainThreadCycles) * FPlatformTime::GetSecondsPerCycle();
	}

	// Add in build times from the legacy stats because those are not captured by ICacheStats.
	TArray<FDerivedDataCacheResourceStat> ResourceStats;
	GatherDerivedDataCacheResourceStats(ResourceStats);

	TMultiMap<FString, int32> LegacyNameToIndex;
	for (auto It = ResourceStats.CreateConstIterator(); It; ++It)
	{
		if (int32 ParenIndex; It->AssetType.FindChar(TEXT('('), ParenIndex))
		{
			LegacyNameToIndex.Add(It->AssetType.Left(ParenIndex - 1), It.GetIndex());
		}
		else
		{
			LegacyNameToIndex.Add(It->AssetType, It.GetIndex());
		}
	}

	for (FDerivedDataCacheResourceStat& Stat : OutStats)
	{
		double ResourceBuildTimeSec = 0.0;
		double ResourceGameThreadTimeSec = 0.0;

		TArray<int32, TInlineAllocator<4>> ResourceStatsForType;
		LegacyNameToIndex.MultiFind(Stat.AssetType, ResourceStatsForType);
		for (int32 Index : ResourceStatsForType)
		{
			const FDerivedDataCacheResourceStat& ResourceStat = ResourceStats[Index];
			ResourceBuildTimeSec += ResourceStat.BuildTimeSec;
			ResourceGameThreadTimeSec += ResourceStat.GameThreadTimeSec;
		}

		Stat.BuildTimeSec += ResourceBuildTimeSec;
		if (Stat.GameThreadTimeSec < ResourceGameThreadTimeSec)
		{
			// Add the game thread time that was tracked in excess of the cache.
			// This is an approximation of the build time.
			Stat.GameThreadTimeSec += ResourceGameThreadTimeSec - Stat.GameThreadTimeSec;
		}
	}
#endif
}

void FCacheStoreHierarchy::WaitForIdle()
{
	const double StartTime = FPlatformTime::Seconds();
	double LastPrint = StartTime;
	while (const int32 Counter = AsyncTaskCounter.load(std::memory_order_relaxed))
	{
		check(Counter > 0);
		FPlatformProcess::Sleep(0.1f);
		const double CurrentTime = FPlatformTime::Seconds();
		if (CurrentTime - LastPrint > 5.0)
		{
			UE_LOGFMT(LogDerivedDataCache, Log, "Waited {WaitTime}s for Derived Data Dache to finish {TaskCount} tasks...",
				int32(CurrentTime - StartTime), Counter);
			LastPrint = CurrentTime;
		}
	}

	TSharedLock Lock(NodesMutex);
	for (FCacheStoreNode& Node : Nodes)
	{
		Node.Cache->PostOwnerWaitForIdle();
	}
}

FCacheRecordPolicy FCacheStoreHierarchy::AddPolicy(const FCacheRecordPolicy& BasePolicy, ECachePolicy Policy)
{
	return BasePolicy.Transform([Policy](ECachePolicy P) { return P | Policy; });
}

FCacheRecordPolicy FCacheStoreHierarchy::RemovePolicy(const FCacheRecordPolicy& BasePolicy, ECachePolicy Policy)
{
	return BasePolicy.Transform([Policy](ECachePolicy P) { return P & ~Policy; });
}

bool FCacheStoreHierarchy::CanQuery(const ECachePolicy Policy, const ECacheStoreFlags Flags)
{
	const ECacheStoreFlags LocationFlags =
		(EnumHasAnyFlags(Policy, ECachePolicy::QueryLocal) ? ECacheStoreFlags::Local : ECacheStoreFlags::None) |
		(EnumHasAnyFlags(Policy, ECachePolicy::QueryRemote) ? ECacheStoreFlags::Remote : ECacheStoreFlags::None);
	return EnumHasAnyFlags(Flags, LocationFlags) && EnumHasAnyFlags(Flags, ECacheStoreFlags::Query);
}

bool FCacheStoreHierarchy::CanStore(const ECachePolicy Policy, const ECacheStoreFlags Flags)
{
	const ECacheStoreFlags LocationFlags =
		(EnumHasAnyFlags(Policy, ECachePolicy::StoreLocal) ? ECacheStoreFlags::Local : ECacheStoreFlags::None) |
		(EnumHasAnyFlags(Policy, ECachePolicy::StoreRemote) ? ECacheStoreFlags::Remote : ECacheStoreFlags::None);
	return EnumHasAnyFlags(Flags, LocationFlags) && EnumHasAnyFlags(Flags, ECacheStoreFlags::Store);
}

bool FCacheStoreHierarchy::CanStoreIfOk(const ECachePolicy Policy, const ECacheStoreNodeFlags Flags)
{
	const ECacheStoreNodeFlags LocationFlags =
		(EnumHasAnyFlags(Policy, ECachePolicy::StoreLocal) ? ECacheStoreNodeFlags::HasStoreLocalNode : ECacheStoreNodeFlags::None) |
		(EnumHasAnyFlags(Policy, ECachePolicy::StoreRemote) ? ECacheStoreNodeFlags::HasStoreRemoteNode : ECacheStoreNodeFlags::None);
	return EnumHasAnyFlags(Flags, LocationFlags);
}

bool FCacheStoreHierarchy::CanQueryIfError(const ECachePolicy Policy, const ECacheStoreNodeFlags Flags)
{
	const ECacheStoreNodeFlags LocationFlags =
		(EnumHasAnyFlags(Policy, ECachePolicy::QueryLocal) ? ECacheStoreNodeFlags::HasQueryLocalNode : ECacheStoreNodeFlags::None) |
		(EnumHasAnyFlags(Policy, ECachePolicy::QueryRemote) ? ECacheStoreNodeFlags::HasQueryRemoteNode : ECacheStoreNodeFlags::None);
	return EnumHasAnyFlags(Flags, LocationFlags);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static uint64 GetValuesTotalSize(const TConstArrayView<FValueWithId>& Values)
{
	uint64 TotalSize = 0;
	for (const FValueWithId& Value : Values)
	{
		TotalSize += Value.GetRawSize();
	}
	return TotalSize;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

template <typename Params>
class FCacheStoreHierarchy::TPutBatch final : public FBatchBase, public Params
{
	using FPutRequest = typename Params::FPutRequest;
	using FGetRequest = typename Params::FGetRequest;
	using FPutResponse = typename Params::FPutResponse;
	using FGetResponse = typename Params::FGetResponse;
	using FOnPutComplete = typename Params::FOnPutComplete;
	using FOnGetComplete = typename Params::FOnGetComplete;
	using Params::Put;
	using Params::Get;
	using Params::MakeGetRequest;
	using Params::MeasureLogicalSize;
	using Params::GetBatchType;

public:
	static void Begin(
		FCacheStoreHierarchy& Hierarchy,
		TConstArrayView<FPutRequest> Requests,
		IRequestOwner& Owner,
		int32 StartNodeIndex,
		FOnPutComplete&& OnComplete);

private:
	struct FState
	{
		const FPutRequest Request;
		FPutResponse Response;
		bool bOk = false;
		bool bStop = false;
		bool bFinished = false;
	};

	TPutBatch(
		FCacheStoreHierarchy& InHierarchy,
		const TConstArrayView<FPutRequest> InRequests,
		IRequestOwner& InOwner,
		int32 InStartNodeIndex,
		FOnPutComplete&& InOnComplete)
		: Hierarchy(InHierarchy)
		, BatchOwner(InOwner)
		, OnComplete(MoveTemp(InOnComplete))
		, AsyncOwner(FPlatformMath::Min(InOwner.GetPriority(), EPriority::Highest))
		, NodePutIndex(InStartNodeIndex)
	{
		AsyncOwner.KeepAlive();

		States.Reserve(InRequests.Num());
		for (const FPutRequest& Request : InRequests)
		{
			States.Add({Request, Request.MakeResponse(EStatus::Error)});
		}

		if (ReplayEpoch = Hierarchy.ReplayEpoch.load(std::memory_order_acquire); ReplayEpoch & 1)
		{
			ReplayRemaining.store(InRequests.Num(), std::memory_order_relaxed);
		}
	}

	void DispatchRequests();

	bool DispatchGetRequests();
	void CompleteGetRequest(FGetResponse&& Response);

	bool DispatchPutRequests();
	void CompletePutRequest(FPutResponse&& Response);

	void FinishRequest(const FState& State);

	struct FVerifyState
	{
		TArray<FPutRequest> ForwardRequests;
		TArray<FPutRequest> VerifyRequests;
		FOnPutComplete OnComplete;
		int32 ActiveRequests = 0;
		FMutex Mutex;
	};

	static void BeginVerify(
		FCacheStoreHierarchy& Hierarchy,
		TDynamicSharedLock<FSharedMutex>& VerifyLock,
		TConstArrayView<FPutRequest> Requests,
		IRequestOwner& Owner,
		FOnPutComplete&& OnComplete);

	static void VerifyGetMetaComplete(FCacheStoreHierarchy& Hierarchy, IRequestOwner& Owner, FVerifyState* State, FGetResponse&& Response);
	static void VerifyGetDataComplete(FCacheStoreHierarchy& Hierarchy, IRequestOwner& Owner, FVerifyState* State, FGetResponse&& Response);
	static void VerifyGetComplete(FCacheStoreHierarchy& Hierarchy, IRequestOwner& Owner, FVerifyState* State);

	FCacheStoreHierarchy& Hierarchy;
	IRequestOwner& BatchOwner;
	FOnPutComplete OnComplete;

	FRequestOwner AsyncOwner;
	TArray<FState> States;
	FCounterEvent RemainingRequestCount;
	int32 NodeGetIndex = -1;
	int32 NodePutIndex = 0;

	uint32 ReplayEpoch = 0;
	std::atomic<int32> ReplayRemaining = 0;
};

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::Begin(
	FCacheStoreHierarchy& InHierarchy,
	const TConstArrayView<FPutRequest> InRequests,
	IRequestOwner& InOwner,
	const int32 InStartNodeIndex,
	FOnPutComplete&& InOnComplete)
{
	if (InStartNodeIndex == 0)
	{
		TDynamicSharedLock VerifyLock(InHierarchy.VerifyMutex);
		if (InHierarchy.VerifyKeyFilter)
		{
			return BeginVerify(InHierarchy, VerifyLock, InRequests, InOwner, MoveTemp(InOnComplete));
		}
	}

	if (InRequests.IsEmpty() || !EnumHasAnyFlags(InHierarchy.CombinedNodeFlags.load(), ECacheStoreNodeFlags::HasStoreNode))
	{
		return CompleteWithStatus(InRequests, InOnComplete, EStatus::Error);
	}

	TRefCountPtr<TPutBatch> State = new TPutBatch(InHierarchy, InRequests, InOwner, InStartNodeIndex, MoveTemp(InOnComplete));
	State->DispatchRequests();
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::DispatchRequests()
{
	TSharedLock Lock(Hierarchy.NodesMutex);
	FDynamicRequestBarrier Barrier;

	for (const int32 NodeCount = Hierarchy.Nodes.Num(); NodePutIndex < NodeCount && !BatchOwner.IsCanceled(); ++NodePutIndex)
	{
		if (DispatchGetRequests() || DispatchPutRequests())
		{
			return;
		}
		Barrier.Begin(BatchOwner);
	}

	for (FState& State : States)
	{
		if (!State.bFinished)
		{
			const EStatus Status = BatchOwner.IsCanceled() ? EStatus::Canceled : (State.bOk ? EStatus::Ok : EStatus::Error);
			State.Response = State.Request.MakeResponse(Status);
			FinishRequest(State);
		}
	}
}

template <typename Params>
bool FCacheStoreHierarchy::TPutBatch<Params>::DispatchGetRequests()
{
	if (NodeGetIndex >= NodePutIndex)
	{
		return false;
	}

	NodeGetIndex = NodePutIndex;

	const FCacheStoreNode& Node = Hierarchy.Nodes[NodeGetIndex];
	ECacheStoreFlags CacheFlags = Node.GetCacheFlags();

	// If it's a writable store, don't bother trying to issue a get request
	if (EnumHasAnyFlags(CacheFlags, ECacheStoreFlags::Store))
	{
		return false;
	}

	if (!EnumHasAnyFlags(CacheFlags, ECacheStoreFlags::StopPutStore))
	{
		return false;
	}

	TArray<FGetRequest, TInlineAllocator<1>> NodeRequests;
	NodeRequests.Reserve(States.Num());

	int32 RequestIndex = 0;
	for (const FState& State : States)
	{
		if (!State.bStop && CanQuery(GetCombinedPolicy(State.Request.Policy), CacheFlags))
		{
			NodeRequests.Add(MakeGetRequest(State.Request, RequestIndex));
		}
		++RequestIndex;
	}

	if (const int32 NodeRequestsCount = NodeRequests.Num())
	{
		Hierarchy.AddToAsyncTaskCounter(NodeRequestsCount);
		RemainingRequestCount.Reset(NodeRequestsCount + 1);
		Invoke(Get(), Node.Cache, NodeRequests, BatchOwner,
			[State = TRefCountPtr(this)](FGetResponse&& Response)
			{
				State->CompleteGetRequest(MoveTemp(Response));
				State->Hierarchy.AddToAsyncTaskCounter(-1);
			});
		return !RemainingRequestCount.Signal();
	}

	return false;
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::CompleteGetRequest(FGetResponse&& Response)
{
	if (Response.Status == EStatus::Ok)
	{
		FState& State = States[int32(Response.UserData)];
		check(!State.bStop);
		State.bStop = true;
		if (!State.bFinished)
		{
			State.bFinished = true;
			State.Response = State.Request.MakeResponse(Response.Status);
			FinishRequest(State);
		}
	}
	if (RemainingRequestCount.Signal())
	{
		DispatchRequests();
	}
}

template <typename Params>
bool FCacheStoreHierarchy::TPutBatch<Params>::DispatchPutRequests()
{
	const FCacheStoreNode& Node = Hierarchy.Nodes[NodePutIndex];
	ECacheStoreFlags CacheFlags = Node.GetCacheFlags();
	if (!EnumHasAnyFlags(CacheFlags, ECacheStoreFlags::Store))
	{
		return false;
	}

	TArray<FPutRequest, TInlineAllocator<1>> NodeRequests;
	TArray<FPutRequest, TInlineAllocator<1>> AsyncNodeRequests;

	const int32 RequestCount = States.Num();
	NodeRequests.Reserve(RequestCount);
	AsyncNodeRequests.Reserve(RequestCount);

	int32 RequestIndex = 0;
	for (const FState& State : States)
	{
		if (!State.bStop && CanStore(GetCombinedPolicy(State.Request.Policy), CacheFlags))
		{
			(State.bFinished ? AsyncNodeRequests : NodeRequests).Add_GetRef(State.Request).UserData = uint64(RequestIndex);
		}
		++RequestIndex;
	}

	if (const int32 AsyncNodeRequestsCount = AsyncNodeRequests.Num())
	{
		FRequestBarrier Barrier(AsyncOwner);
		Hierarchy.AddToAsyncTaskCounter(AsyncNodeRequestsCount);
		Invoke(Put(), Node.Cache, AsyncNodeRequests, AsyncOwner, [State = TRefCountPtr(this)](auto&&)
		{
			State->Hierarchy.AddToAsyncTaskCounter(-1);
		});
	}

	if (const int32 NodeRequestsCount = NodeRequests.Num())
	{
		Hierarchy.AddToAsyncTaskCounter(NodeRequestsCount);
		RemainingRequestCount.Reset(NodeRequestsCount + 1);
		Invoke(Put(), Node.Cache, NodeRequests, BatchOwner,
			[State = TRefCountPtr(this)](FPutResponse&& Response)
			{
				State->CompletePutRequest(MoveTemp(Response));
				State->Hierarchy.AddToAsyncTaskCounter(-1);
			});
		return !RemainingRequestCount.Signal();
	}

	return false;
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::CompletePutRequest(FPutResponse&& Response)
{
	if (Response.Status == EStatus::Ok)
	{
		FState& State = States[int32(Response.UserData)];
		State.bOk = true;
		check(!State.bFinished);
		bool bCanQuery;
		{
			TSharedLock Lock(Hierarchy.NodesMutex);
			bCanQuery = EnumHasAnyFlags(Hierarchy.Nodes[NodePutIndex].GetCacheFlags(), ECacheStoreFlags::Query);
			State.bStop |= EnumHasAnyFlags(Hierarchy.Nodes[NodePutIndex].GetCacheFlags(), ECacheStoreFlags::StopPutStore);
		}
		if (bCanQuery)
		{
			State.bFinished = true;
			Response.UserData = State.Request.UserData;
			State.Response = MoveTemp(Response);
			FinishRequest(State);
		}
	}
	if (RemainingRequestCount.Signal())
	{
		++NodePutIndex;
		DispatchRequests();
	}
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::FinishRequest(const FState& State)
{
	Hierarchy.RecordStats(GetCacheKey(State.Response).Bucket, GetBatchType(), ERequestOp::Put, State.Response.Status, 0, MeasureLogicalSize(State.Request));
	if ((ReplayEpoch & 1) && ReplayRemaining.fetch_sub(1, std::memory_order_acq_rel) == 1)
	{
		Hierarchy.WriteReplayBatch<FState>(ReplayEpoch, States, BatchOwner.GetPriority());
	}
	OnComplete(CopyTemp(State.Response));
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::BeginVerify(
	FCacheStoreHierarchy& Hierarchy,
	TDynamicSharedLock<FSharedMutex>& VerifyLock,
	const TConstArrayView<FPutRequest> Requests,
	IRequestOwner& Owner,
	FOnPutComplete&& OnComplete)
{
	TUniquePtr<FVerifyState> State = MakeUnique<FVerifyState>();
	State->VerifyRequests.Reserve(Requests.Num());
	{
		TUniqueLock TestedLock(Hierarchy.VerifyTestedMutex);
		for (const FPutRequest& Request : Requests)
		{
			const FCacheKey& Key = GetCacheKey(Request);
			bool bForward = EnumHasAnyFlags(GetCachePolicy(Request), ECachePolicy::NonDeterministic) || !Hierarchy.VerifyKeyFilter.IsMatch(Key);
			if (!bForward)
			{
				Hierarchy.VerifyTestedKeys.Add(Key, &bForward);
			}
			(bForward ? State->ForwardRequests : State->VerifyRequests).Add(Request);
			if (!bForward)
			{
				TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
				FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(Key.Bucket);
				Params::VerifyUpdateTestsStats(Stat, Request);
			}
		}
	}

	// VerifyMutex must be unlocked before calling into any function which might invoke the completion callback.
	VerifyLock.Unlock();

	if (State->VerifyRequests.IsEmpty())
	{
		return Begin(Hierarchy, State->ForwardRequests, Owner, /*StartNodeIndex*/ 1, MoveTemp(OnComplete));
	}

	TArray<FGetRequest> GetMetaRequests;
	GetMetaRequests.Reserve(State->VerifyRequests.Num());
	{
		uint64 PutIndex = 0;
		const ECachePolicy GetPolicy = ECachePolicy::Query | ECachePolicy::PartialRecord | ECachePolicy::SkipData;
		for (const FPutRequest& PutRequest : State->VerifyRequests)
		{
			GetMetaRequests.Add({PutRequest.Name, GetCacheKey(PutRequest), GetPolicy, PutIndex++});
		}
	}

	State->OnComplete = MoveTemp(OnComplete);
	State->ActiveRequests = GetMetaRequests.Num();
	TGetBatch<Params>::Begin(Hierarchy, GetMetaRequests, Owner, /*StartNodeIndex*/ 1,
		[&Hierarchy, &Owner, State = State.Release()](FGetResponse&& MetaResponse)
		{
			VerifyGetMetaComplete(Hierarchy, Owner, State, MoveTemp(MetaResponse));
		});
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::VerifyGetMetaComplete(
	FCacheStoreHierarchy& Hierarchy,
	IRequestOwner& Owner,
	FVerifyState* State,
	FGetResponse&& Response)
{
	FPutRequest& Request = State->VerifyRequests[int32(Response.UserData)];

	if (Params::VerifyHasResponseValues(Response))
	{
		if (Params::VerifyMetaEqual(Request, Response))
		{
			UE_LOGF(LogDerivedDataCache, Verbose,
				"Verify: Data in the cache matches newly generated data for %ls from '%ls'.",
				*WriteToString<96>(GetCacheKey(Request)), *Request.Name);
			State->OnComplete(Request.MakeResponse(EStatus::Ok));
			{
				TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
				FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(GetCacheKey(Response).Bucket);
				Params::VerifyUpdateMatchedStats(Stat, Request);
			}
		}
		else
		{
			const ECachePolicy GetPolicy = ECachePolicy::Default | ECachePolicy::PartialRecord;
			const FGetRequest GetDataRequests[]{{Response.Name, GetCacheKey(Response), GetPolicy, Response.UserData}};
			return TGetBatch<Params>::Begin(Hierarchy, GetDataRequests, Owner, /*StartNodeIndex*/ 1,
				[&Hierarchy, &Owner, State](FGetResponse&& DataResponse)
				{
					VerifyGetDataComplete(Hierarchy, Owner, State, MoveTemp(DataResponse));
				});
		}
	}
	else
	{
		UE_CLOGF(Hierarchy.bVerifyWarnIfMissing, LogDerivedDataCache, Display,
			"Verify: Cache did not contain %ls from '%ls'.",
			*WriteToString<96>(GetCacheKey(Request)), *Request.Name);
		{
			TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
			FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(GetCacheKey(Response).Bucket);
			Params::VerifyUpdateNotInCacheStats(Stat, Request);
		}
		TUniqueLock Lock(State->Mutex);
		State->ForwardRequests.Add(MoveTemp(Request));
	}

	VerifyGetComplete(Hierarchy, Owner, State);
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::VerifyGetDataComplete(
	FCacheStoreHierarchy& Hierarchy,
	IRequestOwner& Owner,
	FVerifyState* State,
	FGetResponse&& Response)
{
	FPutRequest& Request = State->VerifyRequests[int32(Response.UserData)];

	if (Params::VerifyHasResponseValues(Response))
	{
		if (Params::VerifyDataEqual(Hierarchy, Request, Response))
		{
			UE_LOGF(LogDerivedDataCache, Verbose,
				"Verify: Data in the cache matches newly generated data for %ls from '%ls'.",
				*WriteToString<96>(GetCacheKey(Request)), *Request.Name);
			State->OnComplete(Request.MakeResponse(EStatus::Ok));
		}
		else if (Hierarchy.bVerifyPutOnError)
		{
			// Ask to overwrite existing entries to potentially eliminate the mismatch.
			UE_LOGF(LogDerivedDataCache, Display,
				"Verify: Writing newly generated data to the cache for %ls from '%ls'.",
				*WriteToString<96>(GetCacheKey(Request)), *Request.Name);
			Request.Policy = RemovePolicy(Request.Policy, ECachePolicy::Query);
			TUniqueLock Lock(State->Mutex);
			State->ForwardRequests.Add(MoveTemp(Request));
		}
		else
		{
			State->OnComplete(Request.MakeResponse(EStatus::Ok));
		}
	}
	else
	{
		UE_CLOGF(Hierarchy.bVerifyWarnIfMissing, LogDerivedDataCache, Display,
			"Verify: Cache did not contain %ls from '%ls'.",
			*WriteToString<96>(GetCacheKey(Request)), *Request.Name);
		{
			TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
			FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(GetCacheKey(Response).Bucket);
			Params::VerifyUpdateNotInCacheStats(Stat, Request);
		}
		TUniqueLock Lock(State->Mutex);
		State->ForwardRequests.Add(MoveTemp(Request));
	}

	VerifyGetComplete(Hierarchy, Owner, State);
}

template <typename Params>
void FCacheStoreHierarchy::TPutBatch<Params>::VerifyGetComplete(
	FCacheStoreHierarchy& Hierarchy,
	IRequestOwner& Owner,
	FVerifyState* State)
{
	if (TUniqueLock Lock(State->Mutex); --State->ActiveRequests > 0)
	{
		return;
	}
	if (!State->ForwardRequests.IsEmpty())
	{
		Begin(Hierarchy, State->ForwardRequests, Owner, /*StartNodeIndex*/ 1, MoveTemp(State->OnComplete));
	}
	delete State;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

template <typename Params>
class FCacheStoreHierarchy::TGetBatch final : public FBatchBase, public Params
{
	using FPutRequest = typename Params::FPutRequest;
	using FGetRequest = typename Params::FGetRequest;
	using FPutResponse = typename Params::FPutResponse;
	using FGetResponse = typename Params::FGetResponse;
	using FOnPutComplete = typename Params::FOnPutComplete;
	using FOnGetComplete = typename Params::FOnGetComplete;
	using Params::Put;
	using Params::Get;
	using Params::HasResponseData;
	using Params::MergeFromResponse;
	using Params::ModifyPolicyForResponse;
	using Params::FilterResponseByRequest;
	using Params::MakePutRequest;
	using Params::MeasureLogicalSize;
	using Params::GetBatchType;

public:
	static void Begin(
		FCacheStoreHierarchy& Hierarchy,
		TConstArrayView<FGetRequest> Requests,
		IRequestOwner& Owner,
		int32 StartNodeIndex,
		FOnGetComplete&& OnComplete);

private:
	struct FState
	{
		const FGetRequest Request;
		FGetResponse Response;
		decltype(FGetRequest::Policy) Policy;
		int32 NodeIndex = 0;
	};

	TGetBatch(
		FCacheStoreHierarchy& InHierarchy,
		const TConstArrayView<FGetRequest> InRequests,
		IRequestOwner& InOwner,
		int32 InStartNodeIndex,
		FOnGetComplete&& InOnComplete)
		: Hierarchy(InHierarchy)
		, OnComplete(MoveTemp(InOnComplete))
		, Owner(InOwner)
		, AsyncOwner(FPlatformMath::Min(InOwner.GetPriority(), EPriority::Highest))
	{
		AsyncOwner.KeepAlive();
		States.Reserve(InRequests.Num());
		for (const FGetRequest& Request : InRequests)
		{
			States.Add({Request, Request.MakeResponse(EStatus::Error), Request.Policy, InStartNodeIndex});
		}

		if (ReplayEpoch = Hierarchy.ReplayEpoch.load(std::memory_order_acquire); ReplayEpoch & 1)
		{
			ReplayRemaining.store(InRequests.Num(), std::memory_order_relaxed);
		}
	}

	void DispatchRequests();
	void CompleteRequest(FGetResponse&& Response);

	void FinishRequest(const FState& State);

	static void BeginVerify(
		FCacheStoreHierarchy& Hierarchy,
		TDynamicSharedLock<FSharedMutex>& VerifyLock,
		TConstArrayView<FGetRequest> Requests,
		IRequestOwner& Owner,
		FOnGetComplete&& OnComplete);

	FCacheStoreHierarchy& Hierarchy;
	FOnGetComplete OnComplete;
	TArray<FState, TInlineAllocator<8>> States;

	IRequestOwner& Owner;
	FRequestOwner AsyncOwner;
	FCounterEvent RemainingRequestCount;

	uint32 ReplayEpoch = 0;
	std::atomic<int32> ReplayRemaining = 0;
};

template <typename Params>
void FCacheStoreHierarchy::TGetBatch<Params>::Begin(
	FCacheStoreHierarchy& InHierarchy,
	const TConstArrayView<FGetRequest> InRequests,
	IRequestOwner& InOwner,
	const int32 StartNodeIndex,
	FOnGetComplete&& InOnComplete)
{
	if (InRequests.IsEmpty() || !EnumHasAnyFlags(InHierarchy.CombinedNodeFlags.load(), ECacheStoreNodeFlags::HasQueryNode))
	{
		return CompleteWithStatus(InRequests, InOnComplete, EStatus::Error);
	}

	if (StartNodeIndex == 0)
	{
		TDynamicSharedLock VerifyLock(InHierarchy.VerifyMutex);
		if (InHierarchy.VerifyKeyFilter)
		{
			return BeginVerify(InHierarchy, VerifyLock, InRequests, InOwner, MoveTemp(InOnComplete));
		}
	}

	TRefCountPtr<TGetBatch> State = new TGetBatch(InHierarchy, InRequests, InOwner, StartNodeIndex, MoveTemp(InOnComplete));
	State->DispatchRequests();
}

template <typename Params>
void FCacheStoreHierarchy::TGetBatch<Params>::BeginVerify(
	FCacheStoreHierarchy& Hierarchy,
	TDynamicSharedLock<FSharedMutex>& VerifyLock,
	const TConstArrayView<FGetRequest> Requests,
	IRequestOwner& Owner,
	FOnGetComplete&& OnComplete)
{
	TArray<FGetRequest, TInlineAllocator<8>> ForwardRequests;
	TArray<FGetRequest, TInlineAllocator<8>> VerifyRequests;
	ForwardRequests.Reserve(Requests.Num());
	VerifyRequests.Reserve(Requests.Num());
	{
		TUniqueLock TestedLock(Hierarchy.VerifyTestedMutex);
		for (const FGetRequest& Request : Requests)
		{
			const FCacheKey& Key = GetCacheKey(Request);
			const bool bForward = EnumHasAnyFlags(GetCachePolicy(Request), ECachePolicy::NonDeterministic) ||
				!Hierarchy.VerifyKeyFilter.IsMatch(Key) || Hierarchy.VerifyTestedKeys.Contains(Key);
			(bForward ? ForwardRequests : VerifyRequests).Add(Request);
		}
	}

	// VerifyMutex must be unlocked before calling into any function which might invoke the completion callback.
	VerifyLock.Unlock();

	CompleteWithStatus(VerifyRequests, OnComplete, EStatus::Error);

	if (ForwardRequests.IsEmpty())
	{
		return;
	}

	TRefCountPtr<TGetBatch> State = new TGetBatch(Hierarchy, ForwardRequests, Owner, /*StartNodeIndex*/ 0, MoveTemp(OnComplete));
	State->DispatchRequests();
}

template <typename Params>
void FCacheStoreHierarchy::TGetBatch<Params>::DispatchRequests()
{
	TSharedLock Lock(Hierarchy.NodesMutex);
	FDynamicRequestBarrier Barrier;

	TArray<FGetRequest, TInlineAllocator<8>> NodeRequests;
	TArray<FPutRequest, TInlineAllocator<8>> AsyncNodeRequests;

	const int32 RequestCount = States.Num();
	NodeRequests.Reserve(RequestCount);
	AsyncNodeRequests.Reserve(RequestCount);

	for (const int32 NodeCount = Hierarchy.Nodes.Num(); !Owner.IsCanceled();)
	{
		const int32 NodeIndex = Algo::MinElementBy(States, &FState::NodeIndex)->NodeIndex;
		if (NodeIndex >= NodeCount)
		{
			break;
		}

		const FCacheStoreNode& Node = Hierarchy.Nodes[NodeIndex];
		ECacheStoreFlags CacheFlags = Node.GetCacheFlags();

		uint64 StateIndex = 0;
		for (FState& State : States)
		{
			ON_SCOPE_EXIT { ++StateIndex; };

			if (NodeIndex < State.NodeIndex)
			{
				continue;
			}

			const FGetRequest& Request = State.Request;
			const FGetResponse& Response = State.Response;
			if (Response.Status == EStatus::Ok)
			{
				if (HasResponseData(Response) && CanStore(GetCombinedPolicy(State.Policy), CacheFlags))
				{
					AsyncNodeRequests.Add(MakePutRequest(Response, State.Request));
					++State.NodeIndex;
				}
				else if (EnumHasAnyFlags(CacheFlags, ECacheStoreFlags::StopGetStore) && CanQuery(GetCombinedPolicy(State.Policy), CacheFlags))
				{
					NodeRequests.Add({Request.Name, Request.Key, AddPolicy(State.Policy, ECachePolicy::SkipData), StateIndex});
				}
				else
				{
					++State.NodeIndex;
				}
			}
			else
			{
				if (const ECachePolicy CombinedPolicy = GetCombinedPolicy(State.Policy); CanQuery(CombinedPolicy, CacheFlags))
				{
					auto Policy = State.Policy;
					if (CanStoreIfOk(CombinedPolicy, Node.NodeFlags))
					{
						Policy = RemovePolicy(Policy, ECachePolicy::SkipData | ECachePolicy::SkipMeta);
					}
					if (CanQueryIfError(CombinedPolicy, Node.NodeFlags))
					{
						Policy = AddPolicy(Policy, ECachePolicy::PartialRecord);
					}
					ModifyPolicyForResponse(Policy, Response);
					NodeRequests.Add({Request.Name, Request.Key, Policy, StateIndex});
				}
				else
				{
					++State.NodeIndex;
				}
			}
		}

		if (const int32 AsyncNodeRequestsCount = AsyncNodeRequests.Num())
		{
			FRequestBarrier AsyncBarrier(AsyncOwner);
			Hierarchy.AddToAsyncTaskCounter(AsyncNodeRequestsCount);
			Invoke(Put(), Node.Cache, AsyncNodeRequests, AsyncOwner, [State = TRefCountPtr(this)](auto&&)
			{
				State->Hierarchy.AddToAsyncTaskCounter(-1);
			});
			AsyncNodeRequests.Reset();
		}

		if (const int32 NodeRequestsCount = NodeRequests.Num())
		{
			Hierarchy.AddToAsyncTaskCounter(NodeRequestsCount);
			RemainingRequestCount.Reset(NodeRequestsCount + 1);
			Invoke(Get(), Node.Cache, NodeRequests, Owner,
				[State = TRefCountPtr(this)](FGetResponse&& Response)
				{
					State->CompleteRequest(MoveTemp(Response));
					State->Hierarchy.AddToAsyncTaskCounter(-1);
				});
			NodeRequests.Reset();
			if (!RemainingRequestCount.Signal())
			{
				return;
			}
		}

		Barrier.Begin(Owner);
	}

	for (FState& State : States)
	{
		if (State.Response.Status != EStatus::Ok)
		{
			FinishRequest(State);
		}
	}
}

template <typename Params>
void FCacheStoreHierarchy::TGetBatch<Params>::CompleteRequest(FGetResponse&& Response)
{
	ON_SCOPE_EXIT
	{
		if (RemainingRequestCount.Signal())
		{
			DispatchRequests();
		}
	};

	FState& State = States[int32(Response.UserData)];
	Response.UserData = State.Request.UserData;
	const EStatus PreviousStatus = State.Response.Status;
	const int32 PreviousNodeIndex = State.NodeIndex;

	// Failure to merge requires dispatching to the same node to try to recover missing values.
	if (!MergeFromResponse(State.Response, Response))
	{
		return;
	}

	TSharedLock Lock(Hierarchy.NodesMutex);

	const FCacheStoreNode& Node = Hierarchy.Nodes[State.NodeIndex];
	const bool bFirstOk = State.Response.Status == EStatus::Ok && PreviousStatus == EStatus::Error;
	const bool bLastQuery = bFirstOk || !CanQueryIfError(GetCombinedPolicy(State.Policy), Node.NodeFlags);

	if (bLastQuery && CanStoreIfOk(GetCombinedPolicy(State.Policy), Node.NodeFlags) && HasResponseData(State.Response))
	{
		// Store any retrieved values to previous writable nodes if Ok or there are no remaining nodes to query.
		FPutRequest PutRequest = MakePutRequest(State.Response, State.Request);
		PutRequest.Policy = RemovePolicy(PutRequest.Policy, ECachePolicy::Query);
		for (int32 PutNodeIndex = 0; PutNodeIndex < PreviousNodeIndex; ++PutNodeIndex)
		{
			const FCacheStoreNode& PutNode = Hierarchy.Nodes[PutNodeIndex];
			if (CanStore(GetCombinedPolicy(State.Policy), PutNode.GetCacheFlags()))
			{
				FRequestBarrier AsyncBarrier(AsyncOwner);
				Hierarchy.AddToAsyncTaskCounter(1);
				Invoke(Put(), PutNode.Cache, MakeArrayView(&PutRequest, 1), AsyncOwner, [&Hierarchy = Hierarchy](auto&&)
				{
					Hierarchy.AddToAsyncTaskCounter(-1);
				});
			}
		}
	}

	if (bFirstOk)
	{
		FinishRequest(State);
	}

	if (Response.Status == EStatus::Ok)
	{
		if (EnumHasAnyFlags(Node.GetCacheFlags(), ECacheStoreFlags::StopGetStore))
		{
			// Never store to later nodes.
			State.Policy = RemovePolicy(State.Policy, ECachePolicy::Default);
		}
		else
		{
			// Never store to later remote nodes.
			// This is a necessary optimization until speculative stores have been optimized.
			State.Policy = RemovePolicy(State.Policy, ECachePolicy::Remote);
		}
	}

	++State.NodeIndex;
}

template <typename Params>
void FCacheStoreHierarchy::TGetBatch<Params>::FinishRequest(const FState& State)
{
	Hierarchy.RecordStats(State.Request.Key.Bucket, GetBatchType(), ERequestOp::Get, State.Response.Status, MeasureLogicalSize(State.Response), 0);
	if ((ReplayEpoch & 1) && ReplayRemaining.fetch_sub(1, std::memory_order_acq_rel) == 1)
	{
		Hierarchy.WriteReplayBatch<FState>(ReplayEpoch, States, Owner.GetPriority());
	}
	// Values may be fetched to populate earlier nodes. Remove values if requested.
	OnComplete(FilterResponseByRequest(State.Response, State.Request));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

template <>
auto FCacheStoreHierarchy::FCacheRecordBatchParams::Put() -> PutFunctionType
{
	return &ICacheStore::Put;
};

template <>
auto FCacheStoreHierarchy::FCacheRecordBatchParams::Get() -> GetFunctionType
{
	return &ICacheStore::Get;
};

template <>
bool FCacheStoreHierarchy::FCacheRecordBatchParams::HasResponseData(const FCacheGetResponse& Response)
{
	return Algo::AnyOf(Response.Record.GetValues(), &FValue::HasData) || Response.Record.GetMeta();
}

template <>
bool FCacheStoreHierarchy::FCacheRecordBatchParams::MergeFromResponse(
	FCacheGetResponse& OutResponse,
	const FCacheGetResponse& Response)
{
	if (OutResponse.Status == EStatus::Ok)
	{
		return true;
	}

	if (Response.Record.GetValues().IsEmpty() && !OutResponse.Record.GetValues().IsEmpty())
	{
		return true;
	}

	const FCacheRecord& NewRecord = Response.Record;
	const FCacheRecord ExistingRecord = MoveTemp(OutResponse.Record);

	OutResponse = Response;

	if (ExistingRecord.GetValues().IsEmpty())
	{
		return true;
	}

	bool bOk = true;
	FCacheRecordBuilder Builder(ExistingRecord.GetKey());
	Builder.SetMeta(CopyTemp(NewRecord.GetMeta() ? NewRecord.GetMeta() : ExistingRecord.GetMeta()));
	for (const FValueWithId& Value : NewRecord.GetValues())
	{
		if (Value.HasData())
		{
			Builder.AddValue(Value);
		}
		else if (const FValueWithId& ExistingValue = ExistingRecord.GetValue(Value.GetId()); ExistingValue && ExistingValue.HasData())
		{
			if (Value == ExistingValue)
			{
				// There is a matching existing value with data. Merge it into the new record.
				Builder.AddValue(ExistingValue);
			}
			else
			{
				// There is an existing value and it differs. Requery the current node for this value.
				Builder.AddValue(Value);
				OutResponse.Status = EStatus::Error;
				bOk = false;
			}
		}
		else
		{
			Builder.AddValue(Value);
		}
	}
	OutResponse.Record = Builder.Build();
	return bOk;
}

template <>
void FCacheStoreHierarchy::FCacheRecordBatchParams::ModifyPolicyForResponse(
	FCacheRecordPolicy& Policy,
	const FCacheGetResponse& Response)
{
	const TConstArrayView<FValueWithId> Values = Response.Record.GetValues();
	if (Values.IsEmpty())
	{
		return;
	}

	FCacheRecordPolicyBuilder Builder(Policy.GetBasePolicy());

	// Skip values that are present in the response.
	for (const FValueWithId& Value : Values)
	{
		if (Value.HasData())
		{
			Builder.AddValuePolicy(Value.GetId(), ECachePolicy::None);
		}
	}

	// Copy any the policy for any other values from the source policy.
	for (const FCacheValuePolicy& ValuePolicy : Policy.GetValuePolicies())
	{
		if (!Response.Record.GetValue(ValuePolicy.Id).HasData())
		{
			Builder.AddValuePolicy(ValuePolicy);
		}
	}

	Policy = Builder.Build();
}

template <>
FCacheGetResponse FCacheStoreHierarchy::FCacheRecordBatchParams::FilterResponseByRequest(
	const FCacheGetResponse& Response,
	const FCacheGetRequest& Request)
{
	const bool bCreateEmptyRecord =
		Response.Status != EStatus::Ok &&
		!EnumHasAnyFlags(Request.Policy.GetRecordPolicy(), ECachePolicy::PartialRecord) &&
		(Response.Record.GetMeta() || !Response.Record.GetValues().IsEmpty());
	FCacheRecord Record(bCreateEmptyRecord ? FCacheRecord(Response.Record.GetKey()) : ApplySkipPolicy(Response.Record, Request.Policy));
	return {Response.Name, MoveTemp(Record), Response.UserData, Response.Status};
}

template <>
FCachePutRequest FCacheStoreHierarchy::FCacheRecordBatchParams::MakePutRequest(
	const FCacheGetResponse& Response,
	const FCacheGetRequest& Request)
{
	FCacheRecordPolicy Policy = Request.Policy;
	if (!Algo::AllOf(Response.Record.GetValues(), &FValue::HasData) &&
		!EnumHasAnyFlags(Policy.GetRecordPolicy(), ECachePolicy::PartialRecord))
	{
		Policy = Policy.Transform([](ECachePolicy P) { return P | ECachePolicy::PartialRecord; });
	}
	return {Response.Name, Response.Record, MoveTemp(Policy)};
}

template <>
FCacheGetRequest FCacheStoreHierarchy::FCacheRecordBatchParams::MakeGetRequest(
	const FCachePutRequest& Request,
	const int32 RequestIndex)
{
	return {Request.Name, Request.Record.GetKey(), AddPolicy(Request.Policy, ECachePolicy::SkipData), uint64(RequestIndex)};
}

template <>
uint64 FCacheStoreHierarchy::FCacheRecordBatchParams::MeasureLogicalSize(const FGetResponse& Response)
{
	return MeasureLogicalRecordSize(Response.Record);
}

template <>
uint64 FCacheStoreHierarchy::FCacheRecordBatchParams::MeasureLogicalSize(const FPutRequest& Request)
{
	return MeasureLogicalRecordSize(Request.Record);
}

template <>
ECacheStoreRequestType FCacheStoreHierarchy::FCacheRecordBatchParams::GetBatchType()
{
	return ERequestType::Record;
}

template <>
void FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyUpdateTestsStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutRequest& Request)
{
	Stat.RecordsTested++;
	Stat.ValuesTested += Request.Record.GetValues().Num();
	Stat.ValuesTestedBytes += GetValuesTotalSize(Request.Record.GetValues());
}

template <>
void FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyUpdateMatchedStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutRequest& Request)
{
	Stat.RecordsMatchedCache++;
	Stat.ValuesMatchedCache += Request.Record.GetValues().Num();
	Stat.ValuesMatchedCacheBytes += GetValuesTotalSize(Request.Record.GetValues());
}

template <>
void FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyUpdateNotInCacheStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutRequest& Request)
{
	Stat.RecordsNotInCache++;
	Stat.ValuesNotInCache += Request.Record.GetValues().Num();
	Stat.ValuesNotInCacheBytes += GetValuesTotalSize(Request.Record.GetValues());
}

template <>
bool FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyHasResponseValues(const FCacheGetResponse& Response)
{
	return (Response.Status == EStatus::Ok) || (Response.Status == EStatus::Error && !Response.Record.GetValues().IsEmpty());
}

template <>
bool FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyMetaEqual(const FCachePutRequest& Request, const FCacheGetResponse& Response)
{
	const auto MakeValueTuple = [](const FValueWithId& Value) -> TTuple<FValueId, FIoHash>
	{
		return MakeTuple(Value.GetId(), Value.GetRawHash());
	};
	return Algo::CompareBy(Request.Record.GetValues(), Response.Record.GetValues(), MakeValueTuple);
}

template <>
bool FCacheStoreHierarchy::FCacheRecordBatchParams::VerifyDataEqual(FCacheStoreHierarchy& Hierarchy, const FCachePutRequest& Request, const FCacheGetResponse& Response)
{
	const FCacheRecord& PutRecord = Request.Record;
	const FCacheRecord& GetRecord = Response.Record;
	const FCacheRecordPolicy& Policy = Request.Policy;
	const FSharedString& Name = Request.Name;

	bool bEqual = true;

	const FCacheKey& Key = PutRecord.GetKey();
	const TConstArrayView<FValueWithId> PutValues = PutRecord.GetValues();
	const TConstArrayView<FValueWithId> GetValues = GetRecord.GetValues();
	const FValueWithId* PutIt = PutValues.GetData();
	const FValueWithId* GetIt = GetValues.GetData();
	const FValueWithId* const PutEnd = PutIt + PutValues.Num();
	const FValueWithId* const GetEnd = GetIt + GetValues.Num();
	uint32 ValuesDifferent = 0, ValuesMatch = 0, NewValues = 0, MissingValues = 0;
	uint64 ValuesDifferentBytes = 0, ValuesMatchBytes = 0, NewValuesBytes = 0, MissingValuesBytes = 0;

	const bool bLogDiffers = Hierarchy.bVerifyErrorIfDiffers;

	const auto LogNewValue = [&Name, &Key, &NewValues, &NewValuesBytes, bLogDiffers](const FValueWithId& Value)
	{
		UE_CLOGF(bLogDiffers, LogDerivedDataCache, Error,
			"Verify: Value %ls with hash %ls is in the new record but does not exist in the cache for %ls from '%ls'.",
			*WriteToString<32>(Value.GetId()), *WriteToString<48>(Value.GetRawHash()), *WriteToString<96>(Key), *Name);
		NewValues++;
		NewValuesBytes += Value.GetRawSize();
	};

	const auto LogOldValue = [&Name, &Key, &MissingValues, &MissingValuesBytes, bLogDiffers](const FValueWithId& Value)
	{
		UE_CLOGF(bLogDiffers, LogDerivedDataCache, Error,
			"Verify: Value %ls with hash %ls is in the cache but does not exist in the new record for %ls from '%ls'.",
			*WriteToString<32>(Value.GetId()), *WriteToString<48>(Value.GetRawHash()), *WriteToString<96>(Key), *Name);
		MissingValues++;
		MissingValuesBytes += Value.GetRawSize();
	};

	while (PutIt != PutEnd && GetIt != GetEnd)
	{
		if (PutIt->GetId() == GetIt->GetId())
		{
			if (PutIt->GetRawHash() != GetIt->GetRawHash())
			{
				if (!EnumHasAnyFlags(Policy.GetValuePolicy(PutIt->GetId()), ECachePolicy::NonDeterministic))
				{
					VerifyReportChangedValue(Hierarchy, Name, Key, PutIt->GetId(),
						PutIt->GetRawHash(), GetIt->GetRawHash(),
						PutIt->GetData().DecompressToComposite(), GetIt->GetData().DecompressToComposite());
					bEqual = false;
					ValuesDifferent++;
					ValuesDifferentBytes += PutIt->GetRawSize();
				}
				else
				{
					UE_LOGF(LogDerivedDataCache, Verbose,
						"Verify: Value %ls has hash %ls in the newly generated data and hash %ls in the cache for %ls from '%ls'. "
						"The value is expected to be non-deterministic.",
						*WriteToString<32>(PutIt->GetId()), *WriteToString<48>(PutIt->GetRawHash()),
						*WriteToString<48>(GetIt->GetRawHash()), *WriteToString<96>(Key), *Name);
					ValuesMatch++;
					ValuesMatchBytes += PutIt->GetRawSize();
				}
			}
			else
			{
				ValuesMatch++;
				ValuesMatchBytes += PutIt->GetRawSize();
			}
			++PutIt;
			++GetIt;
		}
		else if (PutIt->GetId() < GetIt->GetId())
		{
			LogNewValue(*PutIt++);
			bEqual = false;
		}
		else
		{
			LogOldValue(*GetIt++);
			bEqual = false;
		}
	}

	while (PutIt != PutEnd)
	{
		LogNewValue(*PutIt++);
		bEqual = false;
	}

	while (GetIt != GetEnd)
	{
		LogOldValue(*GetIt++);
		bEqual = false;
	}

	{
		TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
		FDerivedDataCacheVerificationStat& BucketStat = Hierarchy.VerifyStats.FindOrAdd(PutRecord.GetKey().Bucket);
		BucketStat.RecordsMatchedCache += bEqual ? 1 : 0;
		BucketStat.ValuesMatchedCache += ValuesMatch;
		BucketStat.ValuesMatchedCacheBytes += ValuesMatchBytes;
		BucketStat.ValuesNotInCache += NewValues;
		BucketStat.ValuesNotInCacheBytes += NewValuesBytes;
		BucketStat.ValuesChanged += ValuesDifferent;
		BucketStat.ValuesChangedBytes += ValuesDifferentBytes;
		BucketStat.ValuesNotInRequest += MissingValues;
		BucketStat.ValuesNotInRequestBytes += MissingValuesBytes;
	}

	return bEqual;
}

void FCacheStoreHierarchy::Put(
	const TConstArrayView<FCachePutRequest> Requests,
	IRequestOwner& Owner,
	FOnCachePutComplete&& OnComplete)
{
	if (Owner.IsCanceled())
	{
		return CompleteWithStatus(Requests, OnComplete, EStatus::Canceled);
	}

	MemoryCache->Put(Requests, Owner, [](auto&&) {});
	TPutBatch<FCacheRecordBatchParams>::Begin(*this, Requests, Owner, /*StartNodeIndex*/ 0,
		[this, OnComplete = MoveTemp(OnComplete)](FCachePutResponse&& Response)
		{
			MemoryCache->Delete(Response.Record.GetKey(), Response.Name);
			OnComplete(MoveTemp(Response));
		});
}

void FCacheStoreHierarchy::Get(
	const TConstArrayView<FCacheGetRequest> Requests,
	IRequestOwner& Owner,
	FOnCacheGetComplete&& OnComplete)
{
	TGetBatch<FCacheRecordBatchParams>::Begin(*this, Requests, Owner, /*StartNodeIndex*/ 0, MoveTemp(OnComplete));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

template <>
auto FCacheStoreHierarchy::FCacheValueBatchParams::Put() -> PutFunctionType
{
	return &ICacheStore::PutValue;
};

template <>
auto FCacheStoreHierarchy::FCacheValueBatchParams::Get() -> GetFunctionType
{
	return &ICacheStore::GetValue;
};

template <>
bool FCacheStoreHierarchy::FCacheValueBatchParams::HasResponseData(const FCacheGetValueResponse& Response)
{
	return Response.Value.HasData();
}

template <>
bool FCacheStoreHierarchy::FCacheValueBatchParams::MergeFromResponse(
	FGetResponse& OutResponse,
	const FGetResponse& Response)
{
	if (OutResponse.Status == EStatus::Error)
	{
		OutResponse = Response;
	}
	return true;
}

template <>
FCacheGetValueResponse FCacheStoreHierarchy::FCacheValueBatchParams::FilterResponseByRequest(
	const FCacheGetValueResponse& Response,
	const FCacheGetValueRequest& Request)
{
	if (Response.Value.HasData() && EnumHasAnyFlags(Request.Policy, ECachePolicy::SkipData))
	{
		return {Response.Name, Response.Key, Response.Value.RemoveData(), Response.UserData, Response.Status};
	}
	return Response;
}

template <>
FCachePutValueRequest FCacheStoreHierarchy::FCacheValueBatchParams::MakePutRequest(
	const FCacheGetValueResponse& Response,
	const FCacheGetValueRequest& Request)
{
	return {Response.Name, Response.Key, Response.Value, Request.Policy};
}

template <>
FCacheGetValueRequest FCacheStoreHierarchy::FCacheValueBatchParams::MakeGetRequest(
	const FCachePutValueRequest& Request,
	const int32 RequestIndex)
{
	return {Request.Name, Request.Key, AddPolicy(Request.Policy, ECachePolicy::SkipData), uint64(RequestIndex)};
}

template <>
uint64 FCacheStoreHierarchy::FCacheValueBatchParams::MeasureLogicalSize(const FGetResponse& Response)
{
	return MeasureLogicalValueSize(Response.Value);
}

template <>
uint64 FCacheStoreHierarchy::FCacheValueBatchParams::MeasureLogicalSize(const FPutRequest& Request)
{
	return MeasureLogicalValueSize(Request.Value);
}

template <>
ECacheStoreRequestType FCacheStoreHierarchy::FCacheValueBatchParams::GetBatchType()
{
	return ERequestType::Value;
}

template <>
void FCacheStoreHierarchy::FCacheValueBatchParams::VerifyUpdateTestsStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutValueRequest& Request)
{
	Stat.ValuesTested++;
	Stat.ValuesTestedBytes += Request.Value.GetRawSize();
}

template <>
void FCacheStoreHierarchy::FCacheValueBatchParams::VerifyUpdateMatchedStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutValueRequest& Request)
{
	Stat.ValuesMatchedCache++;
	Stat.ValuesMatchedCacheBytes += Request.Value.GetRawSize();
}

template <>
void FCacheStoreHierarchy::FCacheValueBatchParams::VerifyUpdateNotInCacheStats(FDerivedDataCacheVerificationStat& Stat, const FCachePutValueRequest& Request)
{
	Stat.ValuesNotInCache++;
	Stat.ValuesNotInCacheBytes += Request.Value.GetRawSize();
}

template <>
bool FCacheStoreHierarchy::FCacheValueBatchParams::VerifyHasResponseValues(const FCacheGetValueResponse& Response)
{
	return Response.Status == EStatus::Ok;
}

template <>
bool FCacheStoreHierarchy::FCacheValueBatchParams::VerifyMetaEqual(const FCachePutValueRequest& Request, const FCacheGetValueResponse& Response)
{
	return Request.Value.GetRawHash() == Response.Value.GetRawHash();
}

template <>
bool FCacheStoreHierarchy::FCacheValueBatchParams::VerifyDataEqual(FCacheStoreHierarchy& Hierarchy, const FCachePutValueRequest& Request, const FCacheGetValueResponse& Response)
{
	if (Request.Value.GetRawHash() == Response.Value.GetRawHash())
	{
		TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
		FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(Response.Key.Bucket);
		Stat.ValuesMatchedCache++;
		Stat.ValuesMatchedCacheBytes += Request.Value.GetRawSize();
		return true;
	}
	VerifyReportChangedValue(Hierarchy, Request.Name, Request.Key, FValueId::Null,
		Request.Value.GetRawHash(), Response.Value.GetRawHash(),
		Request.Value.GetData().DecompressToComposite(), Response.Value.GetData().DecompressToComposite());
	{
		TUniqueLock VerifyStatsLock(Hierarchy.VerifyStatsMutex);
		FDerivedDataCacheVerificationStat& Stat = Hierarchy.VerifyStats.FindOrAdd(Response.Key.Bucket);
		Stat.ValuesChanged++;
		Stat.ValuesChangedBytes += Request.Value.GetRawSize();
	}
	return false;
}

void FCacheStoreHierarchy::PutValue(
	const TConstArrayView<FCachePutValueRequest> Requests,
	IRequestOwner& Owner,
	FOnCachePutValueComplete&& OnComplete)
{
	if (Owner.IsCanceled())
	{
		return CompleteWithStatus(Requests, OnComplete, EStatus::Canceled);
	}

	MemoryCache->PutValue(Requests, Owner, [](auto&&) {});
	TPutBatch<FCacheValueBatchParams>::Begin(*this, Requests, Owner, /*StartNodeIndex*/ 0,
		[this, OnComplete = MoveTemp(OnComplete)](FCachePutValueResponse&& Response)
		{
			MemoryCache->DeleteValue(Response.Key, Response.Name);
			OnComplete(MoveTemp(Response));
		});
}

void FCacheStoreHierarchy::GetValue(
	TConstArrayView<FCacheGetValueRequest> Requests,
	IRequestOwner& Owner,
	FOnCacheGetValueComplete&& OnComplete)
{
	TGetBatch<FCacheValueBatchParams>::Begin(*this, Requests, Owner, /*StartNodeIndex*/ 0, MoveTemp(OnComplete));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

class FCacheStoreHierarchy::FGetChunksBatch final : public FBatchBase
{
public:
	static void Begin(
		FCacheStoreHierarchy& Hierarchy,
		TConstArrayView<FCacheGetChunkRequest> Requests,
		IRequestOwner& Owner,
		FOnCacheGetChunkComplete&& OnComplete);

private:
	struct FState
	{
		const FCacheGetChunkRequest Request;
		FCacheGetChunkResponse Response;
		EStatus Status = EStatus::Error;
	};

	FGetChunksBatch(
		FCacheStoreHierarchy& InHierarchy,
		const TConstArrayView<FCacheGetChunkRequest> InRequests,
		IRequestOwner& InOwner,
		FOnCacheGetChunkComplete&& InOnComplete)
		: Hierarchy(InHierarchy)
		, OnComplete(MoveTemp(InOnComplete))
		, Owner(InOwner)
	{
		States.Reserve(InRequests.Num());
		for (const FCacheGetChunkRequest& Request : InRequests)
		{
			States.Add({Request, Request.MakeResponse(EStatus::Error)});
		}

		if (ReplayEpoch = Hierarchy.ReplayEpoch.load(std::memory_order_acquire); ReplayEpoch & 1)
		{
			ReplayRemaining.store(InRequests.Num(), std::memory_order_relaxed);
		}
	}

	void DispatchRequests();
	void CompleteRequest(FCacheGetChunkResponse&& Response);

	void FinishRequest(const FState& State);

	static void BeginVerify(
		FCacheStoreHierarchy& Hierarchy,
		TDynamicSharedLock<FSharedMutex>& VerifyLock,
		TConstArrayView<FCacheGetChunkRequest> Requests,
		IRequestOwner& Owner,
		FOnCacheGetChunkComplete&& OnComplete);

	FCacheStoreHierarchy& Hierarchy;
	FOnCacheGetChunkComplete OnComplete;
	TArray<FState, TInlineAllocator<8>> States;

	IRequestOwner& Owner;
	FCounterEvent RemainingRequestCount;
	int32 NodeIndex = 0;

	uint32 ReplayEpoch = 0;
	std::atomic<int32> ReplayRemaining = 0;
};

void FCacheStoreHierarchy::FGetChunksBatch::Begin(
	FCacheStoreHierarchy& InHierarchy,
	const TConstArrayView<FCacheGetChunkRequest> InRequests,
	IRequestOwner& InOwner,
	FOnCacheGetChunkComplete&& InOnComplete)
{
	if (InRequests.IsEmpty() || !EnumHasAnyFlags(InHierarchy.CombinedNodeFlags.load(), ECacheStoreNodeFlags::HasQueryNode))
	{
		return CompleteWithStatus(InRequests, InOnComplete, EStatus::Error);
	}

	{
		TDynamicSharedLock VerifyLock(InHierarchy.VerifyMutex);
		if (InHierarchy.VerifyKeyFilter)
		{
			return BeginVerify(InHierarchy, VerifyLock, InRequests, InOwner, MoveTemp(InOnComplete));
		}
	}

	TRefCountPtr<FGetChunksBatch> State = new FGetChunksBatch(InHierarchy, InRequests, InOwner, MoveTemp(InOnComplete));
	State->DispatchRequests();
}

void FCacheStoreHierarchy::FGetChunksBatch::BeginVerify(
	FCacheStoreHierarchy& Hierarchy,
	TDynamicSharedLock<FSharedMutex>& VerifyLock,
	const TConstArrayView<FCacheGetChunkRequest> Requests,
	IRequestOwner& Owner,
	FOnCacheGetChunkComplete&& OnComplete)
{
	TArray<FCacheGetChunkRequest, TInlineAllocator<8>> ForwardRequests;
	TArray<FCacheGetChunkRequest, TInlineAllocator<8>> VerifyRequests;
	ForwardRequests.Reserve(Requests.Num());
	VerifyRequests.Reserve(Requests.Num());
	{
		TUniqueLock TestedLock(Hierarchy.VerifyTestedMutex);
		for (const FCacheGetChunkRequest& Request : Requests)
		{
			const bool bForward = EnumHasAnyFlags(Request.Policy, ECachePolicy::NonDeterministic) ||
				!Hierarchy.VerifyKeyFilter.IsMatch(Request.Key) || Hierarchy.VerifyTestedKeys.Contains(Request.Key);
			(bForward ? ForwardRequests : VerifyRequests).Add(Request);
		}
	}

	// VerifyMutex must be unlocked before calling into any function which might invoke the completion callback.
	VerifyLock.Unlock();

	CompleteWithStatus(VerifyRequests, OnComplete, EStatus::Error);

	if (ForwardRequests.IsEmpty())
	{
		return;
	}

	TRefCountPtr<FGetChunksBatch> State = new FGetChunksBatch(Hierarchy, ForwardRequests, Owner, MoveTemp(OnComplete));
	State->DispatchRequests();
}

void FCacheStoreHierarchy::FGetChunksBatch::DispatchRequests()
{
	TSharedLock Lock(Hierarchy.NodesMutex);
	FDynamicRequestBarrier Barrier;

	TArray<FCacheGetChunkRequest, TInlineAllocator<8>> NodeRequests;
	NodeRequests.Reserve(States.Num());

	for (const int32 NodeCount = Hierarchy.Nodes.Num(); NodeIndex < NodeCount && !Owner.IsCanceled(); ++NodeIndex)
	{
		const FCacheStoreNode& Node = Hierarchy.Nodes[NodeIndex];
		ECacheStoreFlags CacheFlags = Node.GetCacheFlags();

		uint64 StateIndex = 0;
		for (const FState& State : States)
		{
			const FCacheGetChunkRequest& Request = State.Request;
			if (State.Status == EStatus::Error && CanQuery(Request.Policy, CacheFlags))
			{
				NodeRequests.Add_GetRef(Request).UserData = StateIndex;
			}
			++StateIndex;
		}

		if (const int32 NodeRequestsCount = NodeRequests.Num())
		{
			Hierarchy.AddToAsyncTaskCounter(NodeRequestsCount);
			RemainingRequestCount.Reset(NodeRequestsCount + 1);
			Node.Cache->GetChunks(NodeRequests, Owner,
				[State = TRefCountPtr(this)](FCacheGetChunkResponse&& Response)
				{
					State->CompleteRequest(MoveTemp(Response));
					State->Hierarchy.AddToAsyncTaskCounter(-1);
				});
			NodeRequests.Reset();
			if (!RemainingRequestCount.Signal())
			{
				return;
			}
		}

		Barrier.Begin(Owner);
	}

	for (FState& State : States)
	{
		if (State.Status != EStatus::Ok)
		{
			State.Response = State.Request.MakeResponse(Owner.IsCanceled() ? EStatus::Canceled : EStatus::Error);
			FinishRequest(State);
		}
	}
}

void FCacheStoreHierarchy::FGetChunksBatch::CompleteRequest(FCacheGetChunkResponse&& Response)
{
	FState& State = States[int32(Response.UserData)];
	if (Response.Status == EStatus::Ok)
	{
		check(State.Status == EStatus::Error);
		Response.UserData = State.Request.UserData;
		State.Response = MoveTemp(Response);
		FinishRequest(State);
	}
	State.Status = Response.Status;

	if (RemainingRequestCount.Signal())
	{
		++NodeIndex;
		DispatchRequests();
	}
}

void FCacheStoreHierarchy::FGetChunksBatch::FinishRequest(const FState& State)
{
	const ERequestType RequestType = State.Response.Id.IsNull() ? ERequestType::Value : ERequestType::Record;
	Hierarchy.RecordStats(State.Response.Key.Bucket, RequestType, ERequestOp::GetChunk, State.Response.Status, State.Response.RawData.GetSize(), 0);
	if ((ReplayEpoch & 1) && ReplayRemaining.fetch_sub(1, std::memory_order_acq_rel) == 1)
	{
		Hierarchy.WriteReplayBatch<FState>(ReplayEpoch, States, Owner.GetPriority());
	}
	OnComplete(CopyTemp(State.Response));
}

void FCacheStoreHierarchy::GetChunks(
	TConstArrayView<FCacheGetChunkRequest> Requests,
	IRequestOwner& Owner,
	FOnCacheGetChunkComplete&& OnComplete)
{
	FGetChunksBatch::Begin(*this, Requests, Owner, MoveTemp(OnComplete));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void FCacheStoreHierarchy::StartReplay(
	TNotNull<TUniquePtr<ICacheReplayWriter>> Writer,
	const FCacheKeyFilter& KeyFilter,
	const FCacheMethodFilter& MethodFilter)
{
	TUniqueLock Lock(ReplayMutex);
	checkf(!ReplayWriter, TEXT("StartReplay called while a replay writer is already active."));
	ReplayWriter = MoveTemp(Writer);
	ReplayKeyFilter = KeyFilter;
	ReplayMethodFilter = MethodFilter;
	ReplayEpoch.fetch_add(1, std::memory_order_release);
}

TNotNull<TUniquePtr<ICacheReplayWriter>> FCacheStoreHierarchy::StopReplay()
{
	TUniqueLock Lock(ReplayMutex);
	checkf(ReplayWriter, TEXT("StopReplay called while no replay writer is active."));
	ReplayEpoch.fetch_add(1, std::memory_order_release);
	ReplayKeyFilter = {};
	ReplayMethodFilter = {};
	return MoveTemp(ReplayWriter);
}

template <typename StateType>
void FCacheStoreHierarchy::WriteReplayBatch(const uint32 CapturedReplayEpoch, const TConstArrayView<StateType> States, const EPriority Priority)
{
	TSharedLock Lock(ReplayMutex);
	if (ReplayEpoch.load(std::memory_order_acquire) == CapturedReplayEpoch && ReplayWriter)
	{
		using FRequest = std::decay_t<decltype(DeclVal<StateType>().Request)>;
		using FResponse = std::decay_t<decltype(DeclVal<StateType>().Response)>;

		if (!ReplayMethodFilter.IsMatch(CacheMethodFor<FRequest>))
		{
			return;
		}

		TArray<FRequest> Requests;
		TArray<FResponse> Responses;
		Requests.Reserve(States.Num());
		Responses.Reserve(States.Num());
		for (const StateType& State : States)
		{
			if (ReplayKeyFilter.IsMatch(GetCacheKey(State.Request)))
			{
				Requests.Add(State.Request);
				Responses.Add(State.Response);
			}
		}

		if (!Requests.IsEmpty())
		{
			ReplayWriter->Write(Requests, Responses, Priority);
		}
	}
}

void FCacheStoreHierarchy::Verify(const FCacheKeyFilter& Filter, const ECacheVerifyPolicy Policy, const FStringView DumpDirectory)
{
	TUniqueLock Lock(VerifyMutex);
	{
		TUniqueLock TestedLock(VerifyTestedMutex);
		VerifyTestedKeys.Reset();
	}

	VerifyKeyFilter = Filter;
	if (!Filter)
	{
		VerifyDumpDirectory.Reset();
		bVerifyPutOnError = false;
		bVerifyWarnIfMissing = false;
		bVerifyErrorIfDiffers = false;
		return;
	}

	if (!DumpDirectory.IsEmpty())
	{
		TStringBuilder<256> DumpDirectoryWithSeparator;
		FPathViews::Append(DumpDirectoryWithSeparator, DumpDirectory, TEXTVIEW(""));
		VerifyDumpDirectory = DumpDirectoryWithSeparator;
	}

	bVerifyPutOnError = EnumHasAnyFlags(Policy, ECacheVerifyPolicy::OverwriteIfDiffers);
	bVerifyWarnIfMissing = EnumHasAnyFlags(Policy, ECacheVerifyPolicy::WarnIfMissing);
	bVerifyErrorIfDiffers = EnumHasAnyFlags(Policy, ECacheVerifyPolicy::ErrorIfDiffers);

	UE_CLOGF(bVerifyPutOnError, LogDerivedDataCache, Display,
		"Verify: Any record or value that differs will be overwritten.");

	if (!VerifyDumpDirectory.IsEmpty() && !GetMultiprocessId())
	{
		IFileManager::Get().DeleteDirectory(*VerifyDumpDirectory, /*bRequireExists*/ false, /*bTree*/ true);
	}
}

void FCacheStoreHierarchy::GatherVerifyStats(FDerivedDataCacheVerificationStats& OutStats) const
{
	TUniqueLock VerifyStatsLock(VerifyStatsMutex);
	for (const TPair<FCacheBucket, FDerivedDataCacheVerificationStat>& Entry : VerifyStats)
	{
		TStringBuilder<64> BucketName;
		Entry.Key.ToDisplayName(BucketName);
		FDerivedDataCacheVerificationStat* StatToRecord = Algo::FindBy(OutStats.Entries, BucketName.ToView(), &FDerivedDataCacheVerificationStat::BucketName);
		if (StatToRecord != nullptr)
		{
			*StatToRecord += Entry.Value;
		}
		else
		{
			FDerivedDataCacheVerificationStat& NewEntry = OutStats.Entries.Emplace_GetRef(Entry.Value);
			NewEntry.BucketName = BucketName;
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void ConvertToLegacyStats(FDerivedDataCacheStatsNode& OutNode, FCacheStoreStats& Stats)
{
	EDerivedDataCacheStatus StatusCode;
	switch (Stats.StatusCode)
	{
	default:
		checkNoEntry();
		[[fallthrough]];
	case ECacheStoreStatusCode::None:
		StatusCode = EDerivedDataCacheStatus::None;
		break;
	case ECacheStoreStatusCode::Warning:
		StatusCode = EDerivedDataCacheStatus::Warning;
		break;
	case ECacheStoreStatusCode::Error:
		StatusCode = EDerivedDataCacheStatus::Error;
		break;
	}

	TUniqueLock StatsLock(Stats.Mutex);
	OutNode = FDerivedDataCacheStatsNode(Stats.Type, Stats.Path, EnumHasAnyFlags(Stats.Flags, ECacheStoreFlags::Local), StatusCode, *Stats.Status.ToString());

#if ENABLE_COOK_STATS
	FDerivedDataCacheUsageStats& UsageStats = OutNode.UsageStats.FindOrAdd({});
	UsageStats.GetStats = Stats.GetStats;
	UsageStats.PutStats = Stats.PutStats;

	for (const TTuple<FString, FString>& Attribute : Stats.Attributes)
	{
		OutNode.CustomStats.Emplace(WriteToString<64>(Stats.Name, TEXT('.'), Attribute.Key), Attribute.Value);
	}
#endif

	FMonotonicTimePoint Now = FMonotonicTimePoint::Now();
	OutNode.SpeedStats.LatencyMS = Stats.AverageLatency.GetValue(Now) * 1000.0;
	OutNode.SpeedStats.ReadSpeedMBs = Stats.AveragePhysicalReadSize.GetRate(Now) / 1024.0 / 1024.0;
	OutNode.SpeedStats.WriteSpeedMBs = Stats.AveragePhysicalWriteSize.GetRate(Now) / 1024.0 / 1024.0;

	OutNode.SetTotalPhysicalSize(Stats.TotalPhysicalSize);
}

void FCacheStoreHierarchy::LegacyStats(FDerivedDataCacheStatsNode& OutNode) const
{
#if ENABLE_COOK_STATS
	FDerivedDataCacheUsageStats AggregateUsageStats;
	{
		TUniqueLock StatsLock(CacheStats.Mutex);
		for (const TUniquePtr<FCacheBucketStats>& Bucket : CacheStats.BucketStats)
		{
			TUniqueLock BucketLock(Bucket->Mutex);
			AggregateUsageStats.GetStats.Combine(Bucket->GetStats);
			AggregateUsageStats.PutStats.Combine(Bucket->PutStats);
		}
	}
	OutNode.UsageStats.Add(FString(), MoveTemp(AggregateUsageStats));
#endif

	TSharedLock Lock(NodesMutex);
	OutNode.Children.Reserve(Nodes.Num());
	for (const FCacheStoreNode& Node : Nodes)
	{
		for (FCacheStoreStats* Stats : Node.CacheStats)
		{
			ConvertToLegacyStats(OutNode.Children.Add_GetRef(MakeShared<FDerivedDataCacheStatsNode>()).Get(), *Stats);
		}
	}
}

void FCacheStoreHierarchy::RecordStats(FCacheBucket Bucket, ERequestType Type, ERequestOp Op, EStatus Status, uint64 LogicalReadSize, uint64 LogicalWriteSize)
{
	// Accumulate only request count and logical size from the hierarchy.
	// Physical size and time are tracked by the individual cache stores.

	FCacheBucketStats& BucketStats = CacheStats.GetBucket(Bucket);
	TUniqueLock Lock(BucketStats.Mutex);
	BucketStats.LogicalReadSize += LogicalReadSize;
	BucketStats.LogicalWriteSize += LogicalWriteSize;
	BucketStats.RequestCount.AddRequest(Type, Op, Status);

#if ENABLE_COOK_STATS
	using FCallStats = FCookStats::CallStats;
	using EHitOrMiss = FCallStats::EHitOrMiss;
	using EStatType = FCallStats::EStatType;

	const bool bIsInGameThread = IsInGameThread();
	const bool bIsCanceled = Status == EStatus::Canceled;
	const EHitOrMiss HitOrMiss = Status == EStatus::Ok ? EHitOrMiss::Hit : EHitOrMiss::Miss;

	// FCallStats is a legacy stat codepath that isn't aware of cancellations. In order to avoid skewing miss% rates
	// by accumulating cancellation requests as misses, we simply ignore cancellation requests for stat tracking
	if (!bIsCanceled)
	{
		FCallStats& CallStats = (Op == ERequestOp::Put) ? BucketStats.PutStats : BucketStats.GetStats;
		CallStats.Accumulate(HitOrMiss, EStatType::Counter, 1, bIsInGameThread);
	}
#endif
}

uint64 FCacheStoreHierarchy::MeasureLogicalRecordSize(const FCacheRecord& Record)
{
	uint64 LogicalSize = 0;
	if (const FCbObject& Meta = Record.GetMeta())
	{
		LogicalSize += Meta.GetSize();
	}
	for (const FValueWithId& Value : Record.GetValues())
	{
		LogicalSize += MeasureLogicalValueSize(Value);
	}
	return LogicalSize;
}

uint64 FCacheStoreHierarchy::MeasureLogicalValueSize(const FValue& Value)
{
	return Value.HasData() ? Value.GetRawSize() : 0;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

ICacheEx* CreateCacheStoreHierarchy(ICacheStoreOwner*& OutOwner)
{
	return new FCacheStoreHierarchy(OutOwner);
}

ICacheEx* CreateCacheStoreHierarchy(ICacheStoreOwner*& OutOwner, IMemoryCacheStore*& OutMemoryCache)
{
	return new FCacheStoreHierarchy(OutOwner, &OutMemoryCache);
}

} // UE::DerivedData
