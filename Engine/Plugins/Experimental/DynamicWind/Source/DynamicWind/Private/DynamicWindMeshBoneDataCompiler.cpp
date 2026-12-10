// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindMeshBoneDataCompiler.h"

#if WITH_EDITOR

#include "Algo/NoneOf.h"
#include "Async/AsyncWork.h"
#include "AssetCompilingManager.h"
#include "AsyncCompilationHelpers.h"
#include "DerivedDataCache.h"
#include "DerivedDataRequestOwner.h"
#include "DynamicWindMeshAnalyzer.h"
#include "DynamicWindSkeletalData.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Interfaces/ITargetPlatform.h"
#include "Misc/QueuedThreadPool.h"
#include "Misc/QueuedThreadPoolWrapper.h"
#include "ObjectCacheContext.h"
#include <atomic>
#include "ProfilingDebugging/CountersTrace.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDynamicWindMeshBoneDataCompiler, Log, All);

#define LOCTEXT_NAMESPACE "DynamicWindMeshBoneDataCompiler"

static TAutoConsoleVariable<int32> CVarMemoryForDynamicWindMeshBoneDataCompile(
	TEXT("Memory.MemoryForDynamicWindMeshBoneDataCompile"),
	64,
	TEXT("Memory in MiB set aside for a DynamicWind MeshBoneData compile job"),
	ECVF_Default);

static AsyncCompilationHelpers::FAsyncCompilationStandardCVars CVarAsyncDynamicWindMeshBoneDataStandard(
	TEXT("DynamicWindMeshBoneData"),
	TEXT("dynamic wind mesh bone data"),
	FConsoleCommandDelegate::CreateLambda(
		[]()
		{
			FDynamicWindMeshBoneDataCompilingManager::Get().FinishAllCompilation();
		}
));

namespace DynamicWindMeshBoneDataCompilingManagerImpl
{
	static void EnsureInitializedCVars()
	{
		static bool bIsInitialized = false;
		if (!bIsInitialized)
		{
			bIsInitialized = true;
			AsyncCompilationHelpers::EnsureInitializedCVars(
				TEXT("DynamicWindMeshBoneData"),
				CVarAsyncDynamicWindMeshBoneDataStandard.AsyncCompilation,
				CVarAsyncDynamicWindMeshBoneDataStandard.AsyncCompilationMaxConcurrency);
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// FDynamicWindMeshBoneDataCompilingManager
///////////////////////////////////////////////////////////////////////////////////////////////////

FDynamicWindMeshBoneDataCompilingManager::FDynamicWindMeshBoneDataCompilingManager()
	: Notification(MakeUnique<FAsyncCompilationNotification>(GetAssetNameFormat()))
{
	DynamicWindMeshBoneDataCompilingManagerImpl::EnsureInitializedCVars();
	PostReachabilityAnalysisHandle = FCoreUObjectDelegates::PostReachabilityAnalysis.AddRaw(
		this, &FDynamicWindMeshBoneDataCompilingManager::OnPostReachabilityAnalysis);
}

FDynamicWindMeshBoneDataCompilingManager& FDynamicWindMeshBoneDataCompilingManager::Get()
{
	static FDynamicWindMeshBoneDataCompilingManager Singleton;
	return Singleton;
}

int32 FDynamicWindMeshBoneDataCompilingManager::GetNumRemainingAssets() const
{
	return RegisteredSkeletalDatas.Num();
}

void FDynamicWindMeshBoneDataCompilingManager::OnPostReachabilityAnalysis()
{
	if (GetNumRemainingAssets())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::CancelUnreachable);

		TArray<UDynamicWindSkeletalData*> Pending;
		Pending.Reserve(GetNumRemainingAssets());

		for (auto It = RegisteredSkeletalDatas.CreateIterator(); It; ++It)
		{
			UDynamicWindSkeletalData* SkeletalData = It->GetEvenIfUnreachable();
			if (SkeletalData && SkeletalData->IsUnreachable())
			{
				if (SkeletalData->TryCancelAsyncTasks())
				{
					It.RemoveCurrent();
				}
				else
				{
					Pending.Add(SkeletalData);
				}
			}
		}

		FinishCompilation(Pending);
	}
}

FName FDynamicWindMeshBoneDataCompilingManager::GetAssetTypeName() const
{
	return TEXT("UE-DynamicWindMeshBoneData");
}

FTextFormat FDynamicWindMeshBoneDataCompilingManager::GetAssetNameFormat() const
{
	return LOCTEXT("AssetNameFormat", "{0}|plural(one=Dynamic Wind Mesh Bone Data,other=Dynamic Wind Mesh Bone Datas)");
}

TArrayView<FName> FDynamicWindMeshBoneDataCompilingManager::GetDependentTypeNames() const
{
	return TArrayView<FName>();
}

EQueuedWorkPriority FDynamicWindMeshBoneDataCompilingManager::GetBasePriority(UDynamicWindSkeletalData* InSkeletalData) const
{
	return EQueuedWorkPriority::Low;
}

FQueuedThreadPool* FDynamicWindMeshBoneDataCompilingManager::GetThreadPool() const
{
	static FQueuedThreadPoolDynamicWrapper* GMeshBoneDataThreadPool = nullptr;
	if (GMeshBoneDataThreadPool == nullptr && FAssetCompilingManager::Get().GetThreadPool() != nullptr)
	{
		GMeshBoneDataThreadPool = new FQueuedThreadPoolDynamicWrapper(
			FAssetCompilingManager::Get().GetThreadPool(), -1,
			[](EQueuedWorkPriority) { return EQueuedWorkPriority::Low; });

		AsyncCompilationHelpers::BindThreadPoolToCVar(
			GMeshBoneDataThreadPool,
			CVarAsyncDynamicWindMeshBoneDataStandard.AsyncCompilation,
			CVarAsyncDynamicWindMeshBoneDataStandard.AsyncCompilationResume,
			CVarAsyncDynamicWindMeshBoneDataStandard.AsyncCompilationMaxConcurrency);
	}
	return GMeshBoneDataThreadPool;
}

void FDynamicWindMeshBoneDataCompilingManager::Shutdown()
{
	if (GetNumRemainingAssets())
	{
		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::Shutdown);

		TArray<UDynamicWindSkeletalData*> Pending;
		Pending.Reserve(GetNumRemainingAssets());

		for (TWeakObjectPtr<UDynamicWindSkeletalData>& Weak : RegisteredSkeletalDatas)
		{
			if (Weak.IsValid())
			{
				UDynamicWindSkeletalData* SkeletalData = Weak.Get();
				if (!SkeletalData->TryCancelAsyncTasks())
				{
					Pending.Add(SkeletalData);
				}
			}
		}

		FinishCompilation(Pending);
	}

	FCoreUObjectDelegates::PostReachabilityAnalysis.Remove(PostReachabilityAnalysisHandle);
}

TRACE_DECLARE_INT_COUNTER(QueuedDynamicWindMeshBoneDataCompilation, TEXT("AsyncCompilation/QueuedDynamicWindMeshBoneData"));
void FDynamicWindMeshBoneDataCompilingManager::UpdateCompilationNotification()
{
	TRACE_COUNTER_SET(QueuedDynamicWindMeshBoneDataCompilation, GetNumRemainingAssets());
	Notification->Update(GetNumRemainingAssets());
}

void FDynamicWindMeshBoneDataCompilingManager::AddSkeletalData(UDynamicWindSkeletalData* SkeletalData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::AddSkeletalData);
	check(IsInGameThread());

	RegisteredSkeletalDatas.Emplace(SkeletalData);

	TRACE_COUNTER_SET(QueuedDynamicWindMeshBoneDataCompilation, GetNumRemainingAssets());
}

void FDynamicWindMeshBoneDataCompilingManager::FinishCompilation(TArrayView<UDynamicWindSkeletalData* const> SkeletalDatas)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::FinishCompilation);

	// If nothing in the request is still compiling, the tasks completed asynchronously
	// (e.g., via EndCacheDerivedData from a polling path). Their entries are still in
	// RegisteredSkeletalDatas, so drain them before bailing out otherwise they leak.
	if (Algo::NoneOf(SkeletalDatas, [](const UDynamicWindSkeletalData* SkeletalData) { return SkeletalData != nullptr && SkeletalData->IsCompiling(); }))
	{
		for (UDynamicWindSkeletalData* SkeletalData : SkeletalDatas)
		{
			if (SkeletalData != nullptr)
			{
				RegisteredSkeletalDatas.Remove(SkeletalData);
			}
		}
		return;
	}

	check(IsInGameThread());

	TArray<UDynamicWindSkeletalData*> Pending;
	Pending.Reserve(SkeletalDatas.Num());

	for (UDynamicWindSkeletalData* SkeletalData : SkeletalDatas)
	{
		if (RegisteredSkeletalDatas.Contains(SkeletalData))
		{
			Pending.Emplace(SkeletalData);
		}
	}

	if (Pending.Num())
	{
		class FCompilable : public AsyncCompilationHelpers::ICompilable
		{
		public:
			explicit FCompilable(UDynamicWindSkeletalData* InSkeletalData) : SkeletalData(InSkeletalData) {}
			void Reschedule(FQueuedThreadPool*, EQueuedWorkPriority) {}
			bool WaitCompletionWithTimeout(float TimeLimitSeconds) override
			{
				return SkeletalData->WaitForAsyncTasks(TimeLimitSeconds);
			}
			FName GetName() override { return SkeletalData->GetOutermost()->GetFName(); }
			UDynamicWindSkeletalData* SkeletalData;
		};

		TArray<FCompilable> Compilable(Pending);
		FObjectCacheContextScope ObjectCacheScope;

		AsyncCompilationHelpers::FinishCompilation(
			[&Compilable](int32 Index) -> AsyncCompilationHelpers::ICompilable& { return Compilable[Index]; },
			Compilable.Num(),
			LOCTEXT("DynamicWindMeshBoneDatas", "Dynamic Wind Mesh Bone Datas"),
			LogDynamicWindMeshBoneDataCompiler,
			[this](AsyncCompilationHelpers::ICompilable* Object)
			{
				UDynamicWindSkeletalData* SkeletalData = static_cast<FCompilable*>(Object)->SkeletalData;
				PostCompilation(SkeletalData);
				RegisteredSkeletalDatas.Remove(SkeletalData);
			}
		);

		PostCompilation(Pending);
	}
}

void FDynamicWindMeshBoneDataCompilingManager::FinishAllCompilation()
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::FinishAllCompilation);

	if (GetNumRemainingAssets())
	{
		TArray<UDynamicWindSkeletalData*> Pending;
		Pending.Reserve(GetNumRemainingAssets());

		for (TWeakObjectPtr<UDynamicWindSkeletalData>& Weak : RegisteredSkeletalDatas)
		{
			if (Weak.IsValid())
			{
				Pending.Add(Weak.Get());
			}
		}

		FinishCompilation(Pending);
	}
}

void FDynamicWindMeshBoneDataCompilingManager::PostCompilation(TArrayView<UDynamicWindSkeletalData* const> SkeletalDatas)
{
	if (SkeletalDatas.Num())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(OnAssetPostCompileEvent);

		TArray<FAssetCompileData> AssetsData;
		AssetsData.Reserve(SkeletalDatas.Num());

		for (UDynamicWindSkeletalData* SkeletalData : SkeletalDatas)
		{
			if (!SkeletalData->IsUnreachable())
			{
				AssetsData.Emplace(SkeletalData);
			}
		}

		if (AssetsData.Num())
		{
			FAssetCompilingManager::Get().OnAssetPostCompileEvent().Broadcast(AssetsData);
		}
	}
}

void FDynamicWindMeshBoneDataCompilingManager::PostCompilation(UDynamicWindSkeletalData* SkeletalData)
{
	if (!IsEngineExitRequested())
	{
		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(PostCompilation);

		SkeletalData->FinishCacheDerivedData();
		SkeletalData->RecalculateSkeletalDataHash();

		// Drive any ISKM that references the outer skeletal mesh through a render-state recreate so it
		// picks up the freshly-baked Compiled data. Mirrors AnimSequenceTransformProvider's pattern.
		if (const USkeletalMesh* OuterMesh = Cast<USkeletalMesh>(SkeletalData->GetOuter()))
		{
			FObjectCacheContextScope ObjectCacheScope;
			for (UInstancedSkinnedMeshComponent* Component : ObjectCacheScope.GetContext().GetInstancedSkinnedMeshComponents())
			{
				if (Component && Component->GetSkinnedAsset() == OuterMesh)
				{
					Component->PostAssetCompilation();
				}
			}
		}

		if (SkeletalData->IsUnreachable())
		{
			return;
		}

		if (!GExitPurge && !IsGarbageCollecting())
		{
			FPropertyChangedEvent EmptyEvent(nullptr);
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(SkeletalData, EmptyEvent);
		}
	}
}

void FDynamicWindMeshBoneDataCompilingManager::ProcessSkeletalDatas(bool bLimitExecutionTime, int32 MinBatchSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataCompilingManager::ProcessSkeletalDatas);

	const int32 NumRemaining = GetNumRemainingAssets();
	const int32 MaxUpdatesPerFrame = bLimitExecutionTime ? FMath::Max(64, NumRemaining / 10) : INT32_MAX;

	FObjectCacheContextScope ObjectCacheScope;
	if (NumRemaining && NumRemaining >= MinBatchSize)
	{
		TSet<UDynamicWindSkeletalData*> ToProcess;
		for (TWeakObjectPtr<UDynamicWindSkeletalData>& Weak : RegisteredSkeletalDatas)
		{
			if (Weak.IsValid())
			{
				ToProcess.Add(Weak.Get());
			}
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ProcessFinishedSkeletalDatas);

			TSet<TWeakObjectPtr<UDynamicWindSkeletalData>> ToPostpone;
			TArray<UDynamicWindSkeletalData*> Processed;

			for (UDynamicWindSkeletalData* SkeletalData : ToProcess)
			{
				const bool bHasUpdateLeft = Processed.Num() <= MaxUpdatesPerFrame;
				if (bHasUpdateLeft && SkeletalData->TryFinishOrRetry())
				{
					PostCompilation(SkeletalData);
					Processed.Add(SkeletalData);
				}
				else
				{
					ToPostpone.Emplace(SkeletalData);
				}
			}

			RegisteredSkeletalDatas = MoveTemp(ToPostpone);
			PostCompilation(Processed);
		}
	}
}

void FDynamicWindMeshBoneDataCompilingManager::ProcessAsyncTasks(bool bLimitExecutionTime)
{
	FObjectCacheContextScope ObjectCacheScope;
	ProcessSkeletalDatas(bLimitExecutionTime);
	UpdateCompilationNotification();
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// FDynamicWindMeshBoneDataAsyncCacheTask
///////////////////////////////////////////////////////////////////////////////////////////////////

class FDynamicWindMeshBoneDataAsyncBuildWorker : public FNonAbandonableTask
{
public:
	FDynamicWindMeshBoneDataAsyncBuildWorker(FDynamicWindMeshBoneDataAsyncCacheTask* InOwner, const FIoHash& InIoHash)
		: Owner(InOwner), IoHash(InIoHash) {}

	FORCEINLINE TStatId GetStatId() const
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FDynamicWindMeshBoneDataAsyncBuildWorker, STATGROUP_ThreadPoolAsyncTasks);
	}

	void DoWork();

private:
	FDynamicWindMeshBoneDataAsyncCacheTask* Owner;
	FIoHash IoHash;
};

struct FDynamicWindMeshBoneDataAsyncBuildTask : public FAsyncTask<FDynamicWindMeshBoneDataAsyncBuildWorker>
{
	FDynamicWindMeshBoneDataAsyncBuildTask(FDynamicWindMeshBoneDataAsyncCacheTask* InOwner, const FIoHash& InIoHash)
		: FAsyncTask<FDynamicWindMeshBoneDataAsyncBuildWorker>(InOwner, InIoHash) {}
};

struct FDynamicWindMeshBoneDataAsyncCacheTask::FImpl
{
	FImpl(const FIoHash& InKeyHash, TArray<FDynamicWindMeshBoneData>* InTargetData,
	      UDynamicWindSkeletalData& InSkeletalData, const ITargetPlatform* InTargetPlatform,
	      bool bForCook, TUniquePtr<UE::DynamicWind::FMeshAssemblySnapshot> InAssemblySnapshot,
	      TUniquePtr<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot> InSkeletonSnapshot,
	      bool bInAssemblyGatherFailed)
		: TargetData(InTargetData)
		, WeakSkeletalData(&InSkeletalData)
		, TargetPlatform(InTargetPlatform)
		, Owner(UE::DerivedData::EPriority::High)
		, KeyHash(InKeyHash)
		, AssemblySnapshot(MoveTemp(InAssemblySnapshot))
		, SkeletonSnapshot(MoveTemp(InSkeletonSnapshot))
		, bForCook(bForCook)
		, bAssemblyGatherFailed(bInAssemblyGatherFailed)
	{
	}

	TUniquePtr<FDynamicWindMeshBoneDataAsyncBuildTask> BuildTask;
	TArray<FDynamicWindMeshBoneData>* TargetData = nullptr;
	TWeakObjectPtr<UDynamicWindSkeletalData> WeakSkeletalData;
	const ITargetPlatform* TargetPlatform = nullptr;
	UE::DerivedData::FRequestOwner Owner;
	TRefCountPtr<IExecutionResource> ExecutionResource;
	FIoHash KeyHash;
	TUniquePtr<UE::DynamicWind::FMeshAssemblySnapshot> AssemblySnapshot;
	TUniquePtr<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot> SkeletonSnapshot;
	std::atomic<bool> bAbortedWhileCompiling { false };
	bool bForCook = false;
	bool bAssemblyGatherFailed = false;
	std::atomic<bool> bResultIsBaseMeshOnly { false };
};

bool FDynamicWindMeshBoneDataAsyncCacheTask::WasAbortedWhileCompiling() const
{
	return Impl->bAbortedWhileCompiling.load();
}

bool FDynamicWindMeshBoneDataAsyncCacheTask::HasBaseMeshOnlyResult() const
{
	return Impl->bResultIsBaseMeshOnly.load();
}

const ITargetPlatform* FDynamicWindMeshBoneDataAsyncCacheTask::GetTargetPlatform() const
{
	return Impl->TargetPlatform;
}

bool FDynamicWindMeshBoneDataAsyncCacheTask::IsForCook() const
{
	return Impl->bForCook;
}

FIoHash FDynamicWindMeshBoneDataAsyncCacheTask::GetKeyHash() const
{
	return Impl->KeyHash;
}

FDynamicWindMeshBoneDataAsyncCacheTask::FDynamicWindMeshBoneDataAsyncCacheTask(
	const FIoHash& InKeyHash,
	TArray<FDynamicWindMeshBoneData>* InTargetData,
	UDynamicWindSkeletalData& InSkeletalData,
	const ITargetPlatform* InTargetPlatform,
	bool bForCook,
	TUniquePtr<UE::DynamicWind::FMeshAssemblySnapshot> InAssemblySnapshot,
	TUniquePtr<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot> InSkeletonSnapshot,
	bool bInAssemblyGatherFailed)
	: Impl(MakeUnique<FImpl>(InKeyHash, InTargetData, InSkeletalData, InTargetPlatform, bForCook, MoveTemp(InAssemblySnapshot), MoveTemp(InSkeletonSnapshot), bInAssemblyGatherFailed))
{
	BeginCache(InKeyHash);
}

FDynamicWindMeshBoneDataAsyncCacheTask::~FDynamicWindMeshBoneDataAsyncCacheTask()
{
	if (Impl.IsValid())
	{
		Wait();
	}
}

void FDynamicWindMeshBoneDataAsyncCacheTask::Wait()
{
	if (Impl->BuildTask)
	{
		Impl->BuildTask->EnsureCompletion();
	}
	Impl->Owner.Wait();
}

bool FDynamicWindMeshBoneDataAsyncCacheTask::WaitWithTimeout(float TimeLimitSeconds)
{
	if (Impl->BuildTask && !Impl->BuildTask->WaitCompletionWithTimeout(TimeLimitSeconds))
	{
		return false;
	}
	return Impl->Owner.Poll();
}

bool FDynamicWindMeshBoneDataAsyncCacheTask::Poll()
{
	if (Impl->BuildTask && !Impl->BuildTask->IsDone())
	{
		return false;
	}
	return Impl->Owner.Poll();
}

void FDynamicWindMeshBoneDataAsyncCacheTask::Cancel()
{
	if (Impl->BuildTask)
	{
		Impl->BuildTask->Cancel();
	}
	Impl->Owner.Cancel();
}

void FDynamicWindMeshBoneDataAsyncBuildWorker::DoWork()
{
	using namespace UE::DerivedData;
	if (UDynamicWindSkeletalData* SkeletalData = Owner->Impl->WeakSkeletalData.Get())
	{
		// Hold execution resources until the entire chain (cache lookup + optional build + serialize) completes.
		Owner->Impl->ExecutionResource = FExecutionResourceContext::Get();

		static const FCacheBucket Bucket("DynamicWindMeshBoneData");
		GetCache().GetValue(
			{ {{SkeletalData->GetPathName()}, {Bucket, IoHash}} },
			Owner->Impl->Owner,
			[Task = Owner](FCacheGetValueResponse&& Response)
			{
				Task->EndCache(MoveTemp(Response));
			}
		);
	}
}

void FDynamicWindMeshBoneDataAsyncCacheTask::BeginCache(const FIoHash& InKeyHash)
{
	using namespace UE::DerivedData;

	if (UDynamicWindSkeletalData* SkeletalData = Impl->WeakSkeletalData.Get())
	{
		FQueuedThreadPool* ThreadPool = FDynamicWindMeshBoneDataCompilingManager::Get().GetThreadPool();
		EQueuedWorkPriority BasePriority = FDynamicWindMeshBoneDataCompilingManager::Get().GetBasePriority(SkeletalData);

		const int64 RequiredMemory = 1024 * 1024 * CVarMemoryForDynamicWindMeshBoneDataCompile.GetValueOnAnyThread();

		check(Impl->BuildTask == nullptr);
		Impl->BuildTask = MakeUnique<FDynamicWindMeshBoneDataAsyncBuildTask>(this, InKeyHash);
		Impl->BuildTask->StartBackgroundTask(
			ThreadPool, BasePriority, EQueuedWorkFlags::DoNotRunInsideBusyWait,
			RequiredMemory, TEXT("DynamicWindMeshBoneData"));
	}
}

void FDynamicWindMeshBoneDataAsyncCacheTask::EndCache(UE::DerivedData::FCacheGetValueResponse&& Response)
{
	using namespace UE::DerivedData;

	if (Response.Status == EStatus::Ok)
	{
		Impl->Owner.LaunchTask(TEXT("DynamicWindMeshBoneDataSerialize"),
			[this, Value = MoveTemp(Response.Value)]
			{
				ON_SCOPE_EXIT { Impl->ExecutionResource = nullptr; };

				if (Impl->WeakSkeletalData.Get() && Impl->TargetData)
				{
					FSharedBuffer RecordData = Value.GetData().Decompress();
					FMemoryReaderView Ar(RecordData, /*bIsPersistent=*/ true);
					Ar << *Impl->TargetData;
				}
			});
	}
	else if (Response.Status == EStatus::Error)
	{
		Impl->Owner.LaunchTask(TEXT("DynamicWindMeshBoneDataBuild"),
			[this, Name = Response.Name, Key = Response.Key]
			{
				ON_SCOPE_EXIT { Impl->ExecutionResource = nullptr; };

				if (!BuildData(Name, Key))
				{
					return;
				}

				// Only this path builds locally, so only this path can produce a degraded result. The
				// EStatus::Ok path above deserializes a complete cached record and must never be flagged.
				Impl->bResultIsBaseMeshOnly = Impl->bAssemblyGatherFailed;

				// Not cached: the key hashes only whether assembly was requested, not its content, so a
				// base-mesh-only result would be indistinguishable and never invalidated. Next run retries.
				if (Impl->bResultIsBaseMeshOnly.load())
				{
					UE_LOG(LogDynamicWindMeshBoneDataCompiler, Verbose,
						TEXT("Skipping DDC store: assembly gather failed, result is base-mesh only."));
				}
				else if (Impl->WeakSkeletalData.Get() && Impl->TargetData)
				{
					TArray64<uint8> RecordData;
					FMemoryWriter64 Ar(RecordData, /*bIsPersistent=*/ true);
					Ar << *Impl->TargetData;

					GetCache().PutValue(
						{ {Name, Key, FValue::Compress(MakeSharedBufferFromArray(MoveTemp(RecordData)))} },
						Impl->Owner);
				}
			});
	}
	else
	{
		Impl->ExecutionResource = nullptr;
	}
}

void DynamicWindBuildBakedModalInputs(
	TArray<FDynamicWindMeshBoneData>& BoneData,
	const UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot& Snapshot)
{
	const int32 NumBones = BoneData.Num();

	// Share modal length within each connected trunk component so every bone derives frequency from its full
	// stem instead of its local arc. Separate stems retain separate lengths, and per-bone paths remain intact
	// for the authored fallback ramp.
	TArray<int32> TrunkRootByBone;
	TArray<float> TrunkLongestPathByRoot;
	TrunkRootByBone.Init(INDEX_NONE, NumBones);
	TrunkLongestPathByRoot.Init(0.0f, NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		if (!Snapshot.TrunkFlags.IsValidIndex(BoneIndex) || Snapshot.TrunkFlags[BoneIndex] == 0u)
		{
			continue;
		}

		int32 TrunkRoot = BoneIndex;
		// A reference skeleton is a tree; the step bound also makes malformed snapshots terminate safely.
		for (int32 Step = 0; Step < NumBones; ++Step)
		{
			const int32 ParentIndex = Snapshot.ParentIndices.IsValidIndex(TrunkRoot)
				? Snapshot.ParentIndices[TrunkRoot]
				: INDEX_NONE;
			// Bone 0 is a reporting/classification root, not a shared physical trunk segment.
			// Stop here so separate trunk children remain separate modal components.
			if (ParentIndex <= 0
				|| !Snapshot.TrunkFlags.IsValidIndex(ParentIndex)
				|| Snapshot.TrunkFlags[ParentIndex] == 0u)
			{
				break;
			}
			TrunkRoot = ParentIndex;
		}

		TrunkRootByBone[BoneIndex] = TrunkRoot;
		TrunkLongestPathByRoot[TrunkRoot] = FMath::Max(
			TrunkLongestPathByRoot[TrunkRoot], BoneData[BoneIndex].LongestPathArcLength);
	}


	// PVE authored structure is required for physical modal data. No authored radius means the entire asset
	// remains on the authored length ramp; a missing or invalid bone falls back individually.
	bool bAssetHasAuthoredRadius = false;
	for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
	{
		if (BoneData[BoneIndex].bUsedAuthoredRadius != 0 && BoneData[BoneIndex].CrossSectionRadius > 0.0f)
		{
			bAssetHasAuthoredRadius = true;
			break;
		}
	}
	if (!bAssetHasAuthoredRadius)
	{
		return;
	}

	// Sanity bounds only -- NOT a display band. A bone with valid authored geometry must keep its physical
	// result: a 2 cm twig genuinely resonating near 1 kHz is correct physics, and zeroing it would throw a
	// fully authored bone back onto the length ramp for being stiff. Shaping into the displayable range is
	// the runtime's job, where the modal window clamps the ratio and preserves base-to-tip spread. The
	// ceiling here only rejects results no real section reaches, which indicate broken input rather than a
	// stiff section.
	constexpr float MinValidModalHz = 0.02f;
	constexpr float MaxValidModalHz = 20000.0f;
	constexpr float GreenWoodYoungsModulusPa = 9.0e9f;

	for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
	{
		FDynamicWindMeshBoneData& Bone = BoneData[BoneIndex];
		Bone.ModalStatus = static_cast<uint8>(EDynamicWindModalStatus::Unavailable);
		// No wider-than-long test here. That guard existed to catch volume-integration blowups when the radius
		// was integrated from triangles, where a section wider than its own bone meant self-intersecting
		// geometry rather than a real taper. An authored ring carries no such failure mode: a short, thick
		// trunk-base or root segment is genuinely wider than it is long, and rejecting it drops exactly the
		// bone that carries the most structure. Only physically impossible values are refused.
		const float RadiusM = (Bone.bUsedAuthoredRadius != 0) ? Bone.CrossSectionRadius : 0.0f;
		constexpr float MaxPlausibleSectionRadiusM = 5.0f;
		const bool bValidRadius = FMath::IsFinite(RadiusM)
			&& RadiusM >= 0.0005f
			&& RadiusM <= MaxPlausibleSectionRadiusM;
		if (!bValidRadius)
		{
			Bone.ModalStatus = static_cast<uint8>(
				Bone.bUsedAuthoredRadius != 0
					? EDynamicWindModalStatus::RadiusOutOfRange
					: EDynamicWindModalStatus::NoAuthoredSection);
		}

		// PVE radius is authoritative. Classified solid assembly wood is added as an equivalent local section;
		// leaf-card area and mass are never inverted into structural radius. There is no radius fit or inheritance.
		const float AssemblyRadiusSqM = Bone.AssemblyWoodVolumeM3
			/ FMath::Max(UE_PI * Bone.LengthInMeters, 1.0e-6f);
		const float EffectiveRadiusM = bValidRadius
			? FMath::Sqrt(RadiusM * RadiusM + FMath::Max(AssemblyRadiusSqM, 0.0f))
			: 0.0f;
		Bone.EffectiveStructuralRadiusM = EffectiveRadiusM;

		const int32 ParentIndex = Snapshot.ParentIndices.IsValidIndex(BoneIndex)
			? Snapshot.ParentIndices[BoneIndex]
			: INDEX_NONE;
		const FVector3f BoneBindPosition = Snapshot.BindPosePositions.IsValidIndex(BoneIndex)
			? Snapshot.BindPosePositions[BoneIndex]
			: FVector3f::ZeroVector;
		const FVector3f ParentBindPosition = Snapshot.BindPosePositions.IsValidIndex(ParentIndex)
			? Snapshot.BindPosePositions[ParentIndex]
			: FVector3f::ZeroVector;
		const FVector3f SubtreeCenterOfMass = BoneBindPosition + Bone.SubtreeCenterOfMassOffset;
		const float JointDistanceSquaredM = FVector3f::DistSquared(
			SubtreeCenterOfMass, ParentBindPosition) * 1.0e-4f;
		const float JointInertiaKgM2 = Bone.SubtreeInertiaAboutCOM
			+ Bone.SubtreeMass * JointDistanceSquaredM;
		Bone.StructuralJointInertiaKgM2 = FMath::Max(
			FMath::IsFinite(JointInertiaKgM2) ? JointInertiaKgM2 : 0.0f, 0.0f);

		// Keep participation inertia for diagnostics/solver data, but do not use it for frequency: terminal
		// participation inertia collapses to the local rod floor and produces artificial high-frequency twigs.
		Bone.ModalParticipationInertiaKgM2 = FMath::Max(
			FMath::Max(Bone.Mass, 0.0f) * FMath::Square(FMath::Max(Bone.LengthInMeters, 1.0e-3f)) / 3.0f,
			1.0e-12f);

		const int32 TrunkRoot = TrunkRootByBone[BoneIndex];
		const float ModalPathLengthM = TrunkLongestPathByRoot.IsValidIndex(TrunkRoot)
			? TrunkLongestPathByRoot[TrunkRoot]
			: Bone.LongestPathArcLength;
		const float FrequencyLengthM = FMath::Max(ModalPathLengthM, Bone.LengthInMeters);
		Bone.ModalLengthM = FrequencyLengthM;
		const float SecondMomentOfArea = 0.25f * UE_PI * FMath::Pow(EffectiveRadiusM, 4.0f);
		const float Stiffness = (EffectiveRadiusM > 0.0f && FrequencyLengthM > 0.0f)
			? 3.0f * GreenWoodYoungsModulusPa * SecondMomentOfArea / FrequencyLengthM
			: 0.0f;
		const float RawFrequencyHz = (Stiffness > 0.0f && Bone.StructuralJointInertiaKgM2 > 0.0f)
			? FMath::Sqrt(Stiffness / Bone.StructuralJointInertiaKgM2) / (2.0f * UE_PI)
			: 0.0f;
		Bone.ModalFrequencyHz = (bValidRadius
			&& FMath::IsFinite(RawFrequencyHz)
			&& RawFrequencyHz >= MinValidModalHz
			&& RawFrequencyHz <= MaxValidModalHz)
			? RawFrequencyHz
			: 0.0f;
		if (Bone.ModalFrequencyHz > 0.0f)
		{
			Bone.ModalStatus = static_cast<uint8>(EDynamicWindModalStatus::Valid);
		}
		else if (bValidRadius && Bone.StructuralJointInertiaKgM2 <= 0.0f)
		{
			Bone.ModalStatus = static_cast<uint8>(EDynamicWindModalStatus::NoJointInertia);
		}
		else if (bValidRadius)
		{
			Bone.ModalStatus = static_cast<uint8>(EDynamicWindModalStatus::FrequencyOutOfRange);
		}
	}
}
bool FDynamicWindMeshBoneDataAsyncCacheTask::BuildData(const UE::FSharedString& Name, const UE::DerivedData::FCacheKey& Key)
{
	if (!Impl->TargetData)
	{
		return false;
	}

	*Impl->TargetData = {};

	UDynamicWindSkeletalData* SkeletalData = Impl->WeakSkeletalData.Get();
	if (!SkeletalData)
	{
		return false;
	}

	const USkeletalMesh* OuterMesh = Cast<USkeletalMesh>(SkeletalData->GetOuter());
	if (!OuterMesh)
	{
		return false;
	}

	if (Impl->Owner.IsCanceled())
	{
		return false;
	}

	// Guard: SourceModels cannot be safely accessed from a worker thread while
	// the outer mesh is still being asynchronously compiled.  Abort and set the
	// abort flag so the game thread (TryFinishOrRetry via the compiling manager
	// tick, or IsCachedCookedPlatformDataLoaded via cook poll) retries the bake
	// once the mesh is ready.
	if (OuterMesh->IsCompiling())
	{
		Impl->bAbortedWhileCompiling = true;
		UE_LOG(LogDynamicWindMeshBoneDataCompiler, Verbose,
			TEXT("Deferring analysis of %s: outer mesh %s is still asynchronously compiling."),
			*OuterMesh->GetName(), *OuterMesh->GetPathName());
		*Impl->TargetData = {};
		return false;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindMeshBoneDataAsyncCacheTask::BuildData);

	check(Impl->SkeletonSnapshot);
	const UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot& SkeletonSnapshot = *Impl->SkeletonSnapshot;

	UE::DynamicWind::FMeshAnalyzerSettings Settings;
	Settings.bIncludeAssemblyGeometry = SkeletonSnapshot.bIncludeAssemblyGeometry;
	Settings.Density = SkeletonSnapshot.Density;
	Settings.LeafArealDensity = SkeletonSnapshot.LeafArealDensity;
	Settings.LeafOpticalDepth = SkeletonSnapshot.LeafOpticalDepth;
	const int32 NumBones = SkeletonSnapshot.AuthoredBoneStructure.Num();
	Settings.AuthoredSegmentLengthM.SetNumZeroed(NumBones);
	Settings.AuthoredRadiusSamplesM.SetNum(NumBones);
	Settings.AuthoredSampleDistancesM.SetNum(NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const FDynamicWindAuthoredBoneStructure& Authored = SkeletonSnapshot.AuthoredBoneStructure[BoneIndex];
		Settings.AuthoredSegmentLengthM[BoneIndex] = Authored.SegmentLengthM;
		Settings.AuthoredRadiusSamplesM[BoneIndex] = Authored.RadiusSamplesM;
		Settings.AuthoredSampleDistancesM[BoneIndex] = Authored.SampleDistancesM;
	}
	FString Error;
	if (!UE::DynamicWind::AnalyzeSkeletalMesh(OuterMesh, Settings, *Impl->TargetData, Impl->AssemblySnapshot.Get(), &Error))
	{
		UE_LOG(LogDynamicWindMeshBoneDataCompiler, Warning,
		       TEXT("Failed to analyze %s: %s"), *OuterMesh->GetName(), *Error);
		Impl->TargetData->Reset();
		return false;
	}

	if (Impl->SkeletonSnapshot)
	{
		DynamicWindBuildBakedModalInputs(*Impl->TargetData, *Impl->SkeletonSnapshot);
	}

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
