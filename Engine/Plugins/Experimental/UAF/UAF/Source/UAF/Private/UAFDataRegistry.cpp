// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFDataRegistry.h"

#include "Misc/CoreDelegates.h"
#include "RemapPoseDataPool.h"
#include "Misc/ScopeRWLock.h"
#include "UAFDataRegistryTypes.h"
#include "GenerationTools.h"
#include "UObject/UObjectGlobals.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "BoneContainer.h"
#include "AssetRegistry/AssetData.h"

#if WITH_EDITOR
#include "Animation/Skeleton.h"
#include "Async/SharedLock.h"
#include "Async/UniqueLock.h"
#include "EngineLogs.h"
#include "UObject/UnrealType.h"
#endif

namespace // Private
{

UE::UAF::FDataRegistry* GAnimationDataRegistry = nullptr;
constexpr int32 BASIC_TYPE_ALLOC_BLOCK = 1000;
FDelegateHandle PostGarbageCollectHandle;
FDelegateHandle DataRegistryPreExitHandle;
#if WITH_EDITOR
FDelegateHandle ObjectPropertyChangedHandle;
#endif

static TAutoConsoleVariable<float> CVar_GCCleanupTimeBudget(TEXT("a.AnimNext.GCCleanupTimeBudget"), 100.0f / (1000.0f * 1000.0f), TEXT("Amount of time in seconds that we can use when reclaiming memory post-GC"));

#if WITH_EDITOR
// Combines the GUIDs that a skeleton regenerates at each hierarchy change.
// A virtual bone edit regenerates only the virtual bone GUID.
// RegisterReferencePose calls this on a worker thread too, and a hierarchy change on the game thread writes the GUIDs with no synchronization.
// The generation reads the skeleton with no synchronization too, so this read adds no new requirement.
// A torn GUID matches neither the old GUID nor the new GUID, so the result is one extra update of the pose.
FGuid GetSkeletonHierarchyGuid(const USkeleton* Skeleton)
{
	return Skeleton != nullptr ? FGuid::Combine(Skeleton->GetGuid(), Skeleton->GetVirtualBoneGuid()) : FGuid();
}

FGuid GetSkeletonHierarchyGuid(const USkeletalMesh* SkeletalMesh)
{
	return SkeletalMesh != nullptr ? GetSkeletonHierarchyGuid(SkeletalMesh->GetSkeleton()) : FGuid();
}
#endif

} // end namespace

namespace UE::UAF
{

/*static*/ void FDataRegistry::Init()
{
	if (GAnimationDataRegistry == nullptr)
	{
		GAnimationDataRegistry = new FDataRegistry();

		PostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddStatic(&FDataRegistry::HandlePostGarbageCollect);
		DataRegistryPreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&FDataRegistry::OnPreExit);
#if WITH_EDITOR
		ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddStatic(&FDataRegistry::HandleObjectPropertyChanged);
#endif
	}
}

/*static*/ void FDataRegistry::Destroy()
{
	if (GAnimationDataRegistry != nullptr)
	{
		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(PostGarbageCollectHandle);
		PostGarbageCollectHandle.Reset();

		FCoreDelegates::OnPreExit.Remove(DataRegistryPreExitHandle);
		DataRegistryPreExitHandle.Reset();

#if WITH_EDITOR
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
		ObjectPropertyChangedHandle.Reset();
#endif

		if (!GAnimationDataRegistry->GCComponentKeysToCleanup.IsEmpty() ||
			!GAnimationDataRegistry->GCMeshKeysToCleanup.IsEmpty())
		{
			GAnimationDataRegistry->RunGCCleanup(INDEX_NONE);

			FTSTicker::RemoveTicker(GAnimationDataRegistry->GCCleanupTickerHandle);
		}

		GAnimationDataRegistry->ReleaseReferencePoseData(); // release any registered poses

		check(GAnimationDataRegistry->AllocatedBlocks.Num() == 0); // any other data should have been released at this point
		check(GAnimationDataRegistry->StoredData.Num() == 0);

		delete GAnimationDataRegistry;
		GAnimationDataRegistry = nullptr;
	}
}

void FDataRegistry::OnPreExit()
{
	checkf(GAnimationDataRegistry, TEXT("Animation Data Registry is not instanced. It is only valid to access this while the engine module is loaded."));

	if (!GAnimationDataRegistry->GCComponentKeysToCleanup.IsEmpty() ||
		!GAnimationDataRegistry->GCMeshKeysToCleanup.IsEmpty())
	{
		GAnimationDataRegistry->RunGCCleanup(INDEX_NONE);

		FTSTicker::RemoveTicker(GAnimationDataRegistry->GCCleanupTickerHandle);
	}

	GAnimationDataRegistry->ReleaseReferencePoseData(); // release any registered poses
}

FDataRegistry* FDataRegistry::Get()
{
	checkf(GAnimationDataRegistry, TEXT("Animation Data Registry is not instanced. It is only valid to access this while the engine module is loaded."));
	return GAnimationDataRegistry;
}


/*static*/ void FDataRegistry::HandlePostGarbageCollect()
{
	SCOPED_NAMED_EVENT(UAF_DataRegistry_PostGC, FColor::Blue);

	// Clean up stale entries in the remap pose data pool (game thread instance)
	FRemapPoseDataPool::Get().GarbageCollect();

#if WITH_EDITOR
	// Remove the collected skeletons, so the skeleton containers do not grow over an editor session.
	if (GAnimationDataRegistry)
	{
		UE::TUniqueLock Lock(GAnimationDataRegistry->TrackedReferencePosesLock);

		for (auto It = GAnimationDataRegistry->SubscribedSkeletons.CreateIterator(); It; ++It)
		{
			if (It.Key().ResolveObjectPtr() == nullptr)
			{
				It.RemoveCurrent();
			}
		}

		for (auto It = GAnimationDataRegistry->SkeletonsPendingUpdate.CreateIterator(); It; ++It)
		{
			if (It->ResolveObjectPtr() == nullptr)
			{
				It.RemoveCurrent();
			}
		}

		for (auto It = GAnimationDataRegistry->SkeletonsPendingSubscription.CreateIterator(); It; ++It)
		{
			if (It->ResolveObjectPtr() == nullptr)
			{
				It.RemoveCurrent();
			}
		}
	}
#endif

	// Compact the registry on GC
	if (GAnimationDataRegistry)
	{
		FRWScopeLock ComponentLock(GAnimationDataRegistry->SkeletalMeshComponentReferencePosesLock, SLT_Write);
		FRWScopeLock MeshLock(GAnimationDataRegistry->SkeletalMeshReferencePosesLock, SLT_Write);

		if (GAnimationDataRegistry->SkeletalMeshComponentReferencePoses.IsEmpty() &&
			GAnimationDataRegistry->SkeletalMeshReferencePoses.IsEmpty())
		{
			// Nothing to clean up
			return;
		}

		// Start our cleanup
		// If cleanup was already in progress, we purge whatever remains (shouldn't happen unless we force GC to run)
		if (!GAnimationDataRegistry->GCComponentKeysToCleanup.IsEmpty() ||
			!GAnimationDataRegistry->GCMeshKeysToCleanup.IsEmpty())
		{
			GAnimationDataRegistry->RunGCCleanup(INDEX_NONE);
		}

		if (GAnimationDataRegistry->GCCleanupTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(GAnimationDataRegistry->GCCleanupTickerHandle);
		}

		// Reload before the cleanup ticker runs. Remove poses after the remap pool has discarded entries referring to them.
		for (auto It = GAnimationDataRegistry->SkeletalMeshComponentReferencePoses.CreateIterator(); It; ++It)
		{
			if (It.Value().AnimationDataHandle.GetRef<FAnimNextReferencePose>().SkeletalMesh.IsStale())
			{
				if (USkeletalMeshComponent* Component = It.Key().ResolveObjectPtr())
				{
					Component->UnregisterOnLODRequiredBonesUpdate_Member(It.Value().DelegateHandle);
				}
				It.RemoveCurrent();
			}
		}

		// Copy our keys into a temporary array, we'll process them in small batches over time
		GAnimationDataRegistry->SkeletalMeshReferencePoses.GenerateKeyArray(GAnimationDataRegistry->GCMeshKeysToCleanup);
		GAnimationDataRegistry->SkeletalMeshComponentReferencePoses.GenerateKeyArray(GAnimationDataRegistry->GCComponentKeysToCleanup);
		GAnimationDataRegistry->GCComponentKeysProcessedIndex = 0;
		GAnimationDataRegistry->GCMeshKeysProcessedIndex = 0;

		const float TickerDelay = 0.0f;
		GAnimationDataRegistry->GCCleanupTickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("UAF DataRegistry Post-GC Cleanup"), TickerDelay, GCCleanupTicker);
	}
}

bool FDataRegistry::GCCleanupTicker(float DeltaTime)
{
	bool bIsDone;
	{
		FRWScopeLock Lock(GAnimationDataRegistry->SkeletalMeshComponentReferencePosesLock, SLT_Write);
		bIsDone = GAnimationDataRegistry->RunGCCleanup(CVar_GCCleanupTimeBudget.GetValueOnAnyThread());
	}

	const bool bFireTickerAgainAfterDelay = !bIsDone;
	return bFireTickerAgainAfterDelay;
}

bool FDataRegistry::RunGCCleanup(double TimeBudget)
{
	SCOPED_NAMED_EVENT(UAF_DataRegistry_GCCleanup, FColor::Blue);

	if (TimeBudget <= 0.0)
	{
		// No budget specified, process everything
		TimeBudget = UE_DOUBLE_BIG_NUMBER;
	}

	const double StartTime = FPlatformTime::Seconds();

	while (GCComponentKeysProcessedIndex < GCComponentKeysToCleanup.Num())
	{
		const TObjectKey<USkeletalMeshComponent>& SkeletalMeshComponentKey = GCComponentKeysToCleanup[GCComponentKeysProcessedIndex];
		if (SkeletalMeshComponentKey.ResolveObjectPtr() == nullptr)
		{
			SkeletalMeshComponentReferencePoses.Remove(SkeletalMeshComponentKey);
		}

		GCComponentKeysProcessedIndex++;

		if ((FPlatformTime::Seconds() - StartTime) > TimeBudget)
		{
			break;
		}
	}

	while (GCMeshKeysProcessedIndex < GCMeshKeysToCleanup.Num())
	{
		const TObjectKey<USkeletalMesh>& SkeletalMeshKey = GCMeshKeysToCleanup[GCMeshKeysProcessedIndex];
		if (SkeletalMeshKey.ResolveObjectPtr() == nullptr)
		{
			SkeletalMeshReferencePoses.Remove(SkeletalMeshKey);
		}

		GCMeshKeysProcessedIndex++;

		if ((FPlatformTime::Seconds() - StartTime) > TimeBudget)
		{
			break;
		}
	}

	if (GCComponentKeysProcessedIndex == GCComponentKeysToCleanup.Num() &&
		GCMeshKeysProcessedIndex == GCMeshKeysToCleanup.Num())
	{
		// We are done
		GCComponentKeysToCleanup.Empty();
		GCMeshKeysToCleanup.Empty();
		GCComponentKeysProcessedIndex = 0;
		GCMeshKeysProcessedIndex = 0;
		return true;
	}

	// Not done yet
	return false;
}

FDataHandle FDataRegistry::RegisterReferencePose(USkeletalMeshComponent* SkeletalMeshComponent)
{
	FDataHandle Handle = AllocateData<FAnimNextReferencePose>(1);

	FAnimNextReferencePose& AnimationReferencePose = Handle.GetRef<FAnimNextReferencePose>();

	USkeletalMesh* SkeletalMesh = SkeletalMeshComponent->GetSkeletalMeshAsset();

#if WITH_EDITOR
	const FGuid SkeletonHierarchyGuid = GetSkeletonHierarchyGuid(SkeletalMesh);
	const uint32 SkeletalMeshChangeSerialNumberBeforeGeneration = SkeletalMeshChangeSerialNumber.load();
#endif

	FGenerationTools::GenerateReferencePose(SkeletalMeshComponent, SkeletalMesh, AnimationReferencePose);

	// register even if it fails to generate (register an empty ref pose)

	const TObjectKey<USkeletalMeshComponent> Key(SkeletalMeshComponent);
	const uint32 KeyHash = GetTypeHash(Key);

	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_Write);

		// First check if another thread grabbed the write lock before us to do the same work
		if (const FReferencePoseData* ExistingPoseData = SkeletalMeshComponentReferencePoses.FindByHash(KeyHash, Key))
		{
			// Another thread beat us to it, discard the work we did and re-use what is cached
			return ExistingPoseData->AnimationDataHandle;
		}

#if WITH_EDITOR
		// A mesh change during the generation can leave a pose built from the old mesh data.
		// Do not cache that pose, so that the next request generates the pose again.
		const bool bCachePose = SkeletalMeshChangeSerialNumber.load() == SkeletalMeshChangeSerialNumberBeforeGeneration;
#else
		constexpr bool bCachePose = true;
#endif

		if (bCachePose)
		{
			// Only register the delegate if we are the one to add to the map
			FDelegateHandle DelegateHandle = SkeletalMeshComponent->RegisterOnLODRequiredBonesUpdate_Member(FOnLODRequiredBonesUpdate::CreateRaw(this, &FDataRegistry::OnLODRequiredBonesUpdate));

			SkeletalMeshComponentReferencePoses.AddByHash(KeyHash, Key, FReferencePoseData(Handle, DelegateHandle));
		}
	}

#if WITH_EDITOR
	TrackReferencePose(AnimationReferencePose, SkeletonHierarchyGuid);
#endif

	return Handle;
}

FDataHandle FDataRegistry::RegisterReferencePose(USkeletalMesh* SkeletalMesh)
{
	FDataHandle Handle = AllocateData<FAnimNextReferencePose>(1);

	FAnimNextReferencePose& AnimationReferencePose = Handle.GetRef<FAnimNextReferencePose>();

#if WITH_EDITOR
	const FGuid SkeletonHierarchyGuid = GetSkeletonHierarchyGuid(SkeletalMesh);
	const uint32 SkeletalMeshChangeSerialNumberBeforeGeneration = SkeletalMeshChangeSerialNumber.load();
#endif

	FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, AnimationReferencePose);

	// register even if it fails to generate (register an empty ref pose)

	const TObjectKey<USkeletalMesh> Key(SkeletalMesh);
	const uint32 KeyHash = GetTypeHash(Key);

	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_Write);

		// First check if another thread grabbed the write lock before us to do the same work
		if (const FReferencePoseData* ExistingPoseData = SkeletalMeshReferencePoses.FindByHash(KeyHash, Key))
		{
			// Another thread beat us to it, discard the work we did and re-use what is cached
			return ExistingPoseData->AnimationDataHandle;
		}

#if WITH_EDITOR
		// A mesh change during the generation can leave a pose built from the old mesh data.
		// Do not cache that pose, so that the next request generates the pose again.
		const bool bCachePose = SkeletalMeshChangeSerialNumber.load() == SkeletalMeshChangeSerialNumberBeforeGeneration;
#else
		constexpr bool bCachePose = true;
#endif

		if (bCachePose)
		{
			SkeletalMeshReferencePoses.AddByHash(KeyHash, Key, FReferencePoseData(Handle, FDelegateHandle()));
		}
	}

#if WITH_EDITOR
	TrackReferencePose(AnimationReferencePose, SkeletonHierarchyGuid);
#endif

	return Handle;
}

void FDataRegistry::OnLODRequiredBonesUpdate(USkeletalMeshComponent* SkeletalMeshComponent, int32 LODLevel, const TArray<FBoneIndexType>& LODRequiredBones)
{
	// TODO : Check if the LDO bomes are different from the currently calculated ReferencePose data (for now just delete the cached data)
	RemoveReferencePose(SkeletalMeshComponent);
}

FDataHandle FDataRegistry::GetOrGenerateReferencePose(USkeletalMeshComponent* SkeletalMeshComponent)
{
	FDataHandle ReturnHandle;

	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_ReadOnly);

		if (const FReferencePoseData* ReferencePoseData = SkeletalMeshComponentReferencePoses.Find(SkeletalMeshComponent))
		{
			ReturnHandle = ReferencePoseData->AnimationDataHandle;
		}
	}
	
	if (ReturnHandle.IsValid() == false)
	{
		ReturnHandle = RegisterReferencePose(SkeletalMeshComponent);
	}

	return ReturnHandle;
}


FDataHandle FDataRegistry::GetOrGenerateReferencePose(USkeletalMesh* SkeletalMesh)
{
	FDataHandle ReturnHandle;

	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_ReadOnly);

		if (const FReferencePoseData* ReferencePoseData = SkeletalMeshReferencePoses.Find(SkeletalMesh))
		{
			ReturnHandle = ReferencePoseData->AnimationDataHandle;
		}
	}
	
	if (ReturnHandle.IsValid() == false)
	{
		ReturnHandle = RegisterReferencePose(SkeletalMesh);
	}

	return ReturnHandle;
}

void FDataRegistry::RemoveReferencePose(USkeletalMeshComponent* SkeletalMeshComponent)
{
	if (SkeletalMeshComponent != nullptr)
	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_Write);

		FReferencePoseData ReferencePoseData;
		if (SkeletalMeshComponentReferencePoses.RemoveAndCopyValue(SkeletalMeshComponent, ReferencePoseData))
		{
			SkeletalMeshComponent->UnregisterOnLODRequiredBonesUpdate_Member(ReferencePoseData.DelegateHandle);
		}
	}
}

void FDataRegistry::RemoveReferencePose(USkeletalMesh* SkeletalMesh)
{
	if (SkeletalMesh != nullptr)
	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_Write);
		SkeletalMeshReferencePoses.Remove(SkeletalMesh);
	}
}

void FDataRegistry::RegisterData(const FName& Id, const FDataHandle& AnimationDataHandle)
{
	FRWScopeLock Lock(StoredDataLock, SLT_Write);
	StoredData.Add(Id, AnimationDataHandle);
}

void FDataRegistry::UnregisterData(const FName& Id)
{
	FRWScopeLock Lock(StoredDataLock, SLT_Write);
	StoredData.Remove(Id);
}

FDataHandle FDataRegistry::GetRegisteredData(const FName& Id) const
{
	FDataHandle ReturnHandle;

	{
		FRWScopeLock Lock(StoredDataLock, SLT_ReadOnly);

		if (const FDataHandle* HandlePtr = StoredData.Find(Id))
		{
			ReturnHandle = *HandlePtr;
		}
	}

	return ReturnHandle;
}

void FDataRegistry::FreeAllocatedBlock(Private::FAllocatedBlock* AllocatedBlock)
{
#if WITH_EDITOR
	// Stop tracking before the registry destroys the pose, so that an update in progress finishes before the memory goes away.
	if (AllocatedBlock != nullptr && AllocatedBlock->Memory != nullptr && AllocatedBlock->Type == FAnimNextParamType::GetType<FAnimNextReferencePose>())
	{
		UntrackReferencePose(static_cast<FAnimNextReferencePose*>(AllocatedBlock->Memory));
	}
#endif

	FRWScopeLock ScopedAllocatedBlocksLock(AllocatedBlocksLock, SLT_Write);

	if (ensure(AllocatedBlock != nullptr && AllocatedBlocks.Find(AllocatedBlock)))
	{
		if (AllocatedBlock->Memory != nullptr)
		{
			void* Memory = AllocatedBlock->Memory;

			{
				FRWScopeLock ScopedDataTypeDefsLock(DataTypeDefsLock, SLT_ReadOnly);
				// We are empty on app exit and thus cannot run destructors (param type is invalid)
				// When this occurs, we leak memory on purpose
				const FDataTypeDef* TypeDef = !DataTypeDefs.IsEmpty() ? DataTypeDefs.Find(AllocatedBlock->Type) : nullptr;
				if (!DataTypeDefs.IsEmpty()
					&& ensure(TypeDef != nullptr))
				{
					TypeDef->DestroyTypeFn((uint8*)AllocatedBlock->Memory, AllocatedBlock->NumElem);
				}
			}

			FMemory::Free(AllocatedBlock->Memory); // TODO : This should come from preallocated chunks, use malloc / free for now
			AllocatedBlock->Memory = nullptr;

			AllocatedBlocks.Remove(AllocatedBlock);
			delete AllocatedBlock; // TODO : avoid memory fragmentation
		}
	}
}

// Removes all reference poses, and unregisters the live SkeletalMeshComponent and USkeleton delegates.
void FDataRegistry::ReleaseReferencePoseData()
{
	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_Write);

		for (auto Iter = GAnimationDataRegistry->SkeletalMeshComponentReferencePoses.CreateIterator(); Iter; ++Iter)
		{
			const TObjectKey<USkeletalMeshComponent>& SkeletalMeshComponentPtr = Iter.Key();
			const FReferencePoseData& ReferencePoseData = Iter.Value();

			if (USkeletalMeshComponent* SkeletalMeshComponent = SkeletalMeshComponentPtr.ResolveObjectPtr())
			{
				SkeletalMeshComponent->UnregisterOnLODRequiredBonesUpdate_Member(ReferencePoseData.DelegateHandle);
			}
		}

		SkeletalMeshComponentReferencePoses.Empty();
	}
	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_Write);
		SkeletalMeshReferencePoses.Empty();
	}

#if WITH_EDITOR
	UnregisterSkeletonDelegates();
#endif
}

#if WITH_EDITOR
void FDataRegistry::TrackReferencePose(FAnimNextReferencePose& ReferencePose, const FGuid& SkeletonHierarchyGuid)
{
	// The skeleton is null when the generation failed.
	const USkeleton* Skeleton = ReferencePose.Skeleton.Get();
	if (Skeleton == nullptr)
	{
		return;
	}

	const TObjectKey<USkeleton> SkeletonKey(Skeleton);

	UE::TUniqueLock Lock(TrackedReferencePosesLock);
	TrackedReferencePoses.Add(&ReferencePose);

	if (const FGuid* SubscribedSkeletonHierarchyGuid = SubscribedSkeletons.Find(SkeletonKey))
	{
		// The stored GUID is the last GUID that the handler or the update saw.
		// A different GUID shows a hierarchy change after the generation read the skeleton.
		// The update for that change can run before this pose is tracked, so mark the skeleton again.
		if (*SubscribedSkeletonHierarchyGuid != SkeletonHierarchyGuid)
		{
			SkeletonsPendingUpdate.Add(SkeletonKey);
		}
	}
	else
	{
		// A worker thread that registers the delegate waits for a broadcast in progress on the game thread.
		// So only UpdateReferencePosesOfChangedSkeletons registers the delegate, on the game thread.
		// The stored GUID is the GUID before the generation, so the update finds a hierarchy change that occurs before the delegate exists.
		SubscribedSkeletons.Add(SkeletonKey, SkeletonHierarchyGuid);
		SkeletonsPendingSubscription.Add(SkeletonKey);
	}
}

void FDataRegistry::RemoveReferencePosesFromCaches(TConstArrayView<const FAnimNextReferencePose*> ReferencePoses)
{
	if (ReferencePoses.IsEmpty())
	{
		return;
	}

	// Another thread can free a pose before this call, and a new pose can take its address.
	// The new pose then leaves the cache too, and the next request generates it again.
	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_Write);

		for (auto It = SkeletalMeshComponentReferencePoses.CreateIterator(); It; ++It)
		{
			if (ReferencePoses.Contains(It.Value().AnimationDataHandle.GetPtr<FAnimNextReferencePose>()))
			{
				if (USkeletalMeshComponent* SkeletalMeshComponent = It.Key().ResolveObjectPtr())
				{
					SkeletalMeshComponent->UnregisterOnLODRequiredBonesUpdate_Member(It.Value().DelegateHandle);
				}
				It.RemoveCurrent();
			}
		}
	}

	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_Write);

		for (auto It = SkeletalMeshReferencePoses.CreateIterator(); It; ++It)
		{
			if (ReferencePoses.Contains(It.Value().AnimationDataHandle.GetPtr<FAnimNextReferencePose>()))
			{
				It.RemoveCurrent();
			}
		}
	}
}

void FDataRegistry::RegisterSkeletonDelegate(USkeleton& Skeleton)
{
	check(IsInGameThread());

	// Unregister first, so that the delegates of this registry do not accumulate on the skeleton.
	Skeleton.UnregisterOnSkeletonHierarchyChanged(this);
	Skeleton.RegisterOnSkeletonHierarchyChanged(USkeleton::FOnSkeletonHierarchyChanged::CreateRaw(this, &FDataRegistry::OnSkeletonHierarchyChanged, TObjectKey<USkeleton>(&Skeleton)));
}

void FDataRegistry::UntrackReferencePose(FAnimNextReferencePose* ReferencePose)
{
	UE::TUniqueLock Lock(TrackedReferencePosesLock);
	TrackedReferencePoses.Remove(ReferencePose);
}

void FDataRegistry::OnSkeletonHierarchyChanged(TObjectKey<USkeleton> SkeletonKey)
{
	// The skeleton regenerates its GUIDs before it broadcasts.
	// Store the new GUID, so that UpdateReferencePosesOfChangedSkeletons does not register the delegate again for this change.
	const FGuid SkeletonHierarchyGuid = GetSkeletonHierarchyGuid(SkeletonKey.ResolveObjectPtr());

	// Systems can read the reference poses now, on any thread.
	// Defer the update to a point where nothing reads them.
	UE::TUniqueLock Lock(TrackedReferencePosesLock);
	SkeletonsPendingUpdate.Add(SkeletonKey);

	if (FGuid* SubscribedSkeletonHierarchyGuid = SubscribedSkeletons.Find(SkeletonKey))
	{
		*SubscribedSkeletonHierarchyGuid = SkeletonHierarchyGuid;
	}
}

void FDataRegistry::UpdateReferencePosesOfChangedSkeletons()
{
	check(IsInGameThread());

	TArray<const FAnimNextReferencePose*> MismatchedReferencePoses;
	TArray<USkeleton*> SkeletonsToRegister;

	{
		UE::TUniqueLock Lock(TrackedReferencePosesLock);

		// An import can reconstruct a skeleton in place.
		// The new skeleton keeps the object key, but it does not have the delegate, so its hierarchy changes reach no handler.
		// The skeleton regenerates its GUIDs at each hierarchy change, so a GUID that differs from the stored GUID shows a change that the handler did not see.
		for (TPair<TObjectKey<USkeleton>, FGuid>& SubscribedSkeleton : SubscribedSkeletons)
		{
			USkeleton* Skeleton = SubscribedSkeleton.Key.ResolveObjectPtr();
			if (Skeleton == nullptr)
			{
				continue;
			}

			// A skeleton that a worker thread tracked first still needs the delegate.
			bool bRegisterDelegate = SkeletonsPendingSubscription.Contains(SubscribedSkeleton.Key);

			const FGuid SkeletonHierarchyGuid = GetSkeletonHierarchyGuid(Skeleton);
			if (SkeletonHierarchyGuid != SubscribedSkeleton.Value)
			{
				SubscribedSkeleton.Value = SkeletonHierarchyGuid;
				SkeletonsPendingUpdate.Add(SubscribedSkeleton.Key);
				bRegisterDelegate = true;
			}

			if (bRegisterDelegate)
			{
				SkeletonsToRegister.Add(Skeleton);
			}
		}

		SkeletonsPendingSubscription.Reset();

		if (!SkeletonsPendingUpdate.IsEmpty())
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(FDataRegistry::UpdateReferencePosesOfChangedSkeletons);

			// Hold the lock during the update, so that no pose is freed during the write.
			for (FAnimNextReferencePose* ReferencePose : TrackedReferencePoses)
			{
				const USkeleton* Skeleton = ReferencePose->Skeleton.Get();
				if (Skeleton == nullptr || !SkeletonsPendingUpdate.Contains(TObjectKey<USkeleton>(Skeleton)))
				{
					continue;
				}

				const USkeletalMesh* SkeletalMesh = ReferencePose->SkeletalMesh.Get();
				if (SkeletalMesh == nullptr)
				{
					// The mesh is gone, so no new request uses this pose.
					continue;
				}

				// A tracked pose has a skeleton, a mesh and LOD bone maps, so a failed update means that the pose no longer matches the mesh bones.
				if (!FGenerationTools::UpdateSkeletonBoneIndices(*ReferencePose))
				{
					UE_LOGF(LogAnimation, Warning, "The UAF reference pose no longer matches the bones of SkeletalMesh %ls, so it keeps its old skeleton bone indices. The next request for the pose generates a new pose.", *SkeletalMesh->GetPathName());
					MismatchedReferencePoses.Add(ReferencePose);
				}
			}

			SkeletonsPendingUpdate.Reset();
		}
	}

	// The skeleton pointers stay valid, because the garbage collector runs on the game thread.
	// No broadcast can occur between the reset of SkeletonsPendingSubscription and the registration, because the skeletons broadcast on the game thread.
	for (USkeleton* Skeleton : SkeletonsToRegister)
	{
		RegisterSkeletonDelegate(*Skeleton);
	}

	// Remove the poses outside of TrackedReferencePosesLock, because a removal can free a pose, and FreeAllocatedBlock takes that lock.
	RemoveReferencePosesFromCaches(MismatchedReferencePoses);
}

int32 FDataRegistry::GetNumTrackedReferencePoses() const
{
	UE::TSharedLock Lock(TrackedReferencePosesLock);
	return TrackedReferencePoses.Num();
}

int32 FDataRegistry::GetNumSubscribedSkeletons() const
{
	UE::TSharedLock Lock(TrackedReferencePosesLock);
	return SubscribedSkeletons.Num();
}

void FDataRegistry::UnregisterSkeletonDelegates()
{
	TArray<TObjectKey<USkeleton>> Skeletons;

	{
		UE::TUniqueLock Lock(TrackedReferencePosesLock);
		SubscribedSkeletons.GenerateKeyArray(Skeletons);
		SubscribedSkeletons.Reset();
		SkeletonsPendingSubscription.Reset();
		SkeletonsPendingUpdate.Reset();
		TrackedReferencePoses.Reset();
	}

	if (!UObjectInitialized())
	{
		return;
	}

	for (const TObjectKey<USkeleton>& SkeletonKey : Skeletons)
	{
		if (USkeleton* Skeleton = SkeletonKey.ResolveObjectPtr())
		{
			Skeleton->UnregisterOnSkeletonHierarchyChanged(this);
		}
	}
}

void FDataRegistry::RemoveReferencePosesOfSkeletalMesh(const USkeletalMesh& SkeletalMesh)
{
	// Increment before the scan of the caches.
	// A registration that takes a cache lock after the scan then sees the new value, and does not cache its pose.
	++SkeletalMeshChangeSerialNumber;

	TArray<const FAnimNextReferencePose*, TInlineAllocator<4>> ReferencePoses;

	{
		FRWScopeLock Lock(SkeletalMeshReferencePosesLock, SLT_ReadOnly);

		if (const FReferencePoseData* ReferencePoseData = SkeletalMeshReferencePoses.Find(TObjectKey<USkeletalMesh>(&SkeletalMesh)))
		{
			ReferencePoses.Add(ReferencePoseData->AnimationDataHandle.GetPtr<FAnimNextReferencePose>());
		}
	}

	{
		FRWScopeLock Lock(SkeletalMeshComponentReferencePosesLock, SLT_ReadOnly);

		// A re-registered component already drops its pose, but an unregistered component that uses the mesh does not.
		// A failed generation caches a pose with no mesh, so also match the current mesh of the component.
		for (const TPair<TObjectKey<USkeletalMeshComponent>, FReferencePoseData>& Pair : SkeletalMeshComponentReferencePoses)
		{
			const FAnimNextReferencePose* ReferencePose = Pair.Value.AnimationDataHandle.GetPtr<FAnimNextReferencePose>();
			if (ReferencePose == nullptr)
			{
				continue;
			}

			const USkeletalMeshComponent* SkeletalMeshComponent = Pair.Key.ResolveObjectPtr();
			const bool bComponentUsesSkeletalMesh = SkeletalMeshComponent != nullptr && SkeletalMeshComponent->GetSkeletalMeshAsset() == &SkeletalMesh;
			if (bComponentUsesSkeletalMesh || ReferencePose->GetSkeletalMeshAsset() == &SkeletalMesh)
			{
				ReferencePoses.Add(ReferencePose);
			}
		}
	}

	RemoveReferencePosesFromCaches(ReferencePoses);
}

/*static*/ void FDataRegistry::HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent)
{
	// The editor broadcasts this for each edited object, so the test for other objects must be cheap.
	const USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(Object);
	if (SkeletalMesh != nullptr && GAnimationDataRegistry != nullptr)
	{
		GAnimationDataRegistry->RemoveReferencePosesOfSkeletalMesh(*SkeletalMesh);
	}
}
#endif // WITH_EDITOR

} // end namespace UE::UAF
