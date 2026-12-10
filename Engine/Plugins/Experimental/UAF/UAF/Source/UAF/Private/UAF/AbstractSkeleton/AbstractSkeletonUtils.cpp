// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"

#include "Animation/Skeleton.h"
#include "Async/SharedLock.h"
#include "Async/SharedMutex.h"
#include "Async/TaskGraphInterfaces.h"
#include "Async/UniqueLock.h"
#include "BoneIndices.h"
#include "Containers/Ticker.h"
#include "GenerationTools.h"
#include "Graph/AnimNext_LODPose.h"
#include "HAL/IConsoleManager.h"
#include "LODPose.h"
#include "Misc/CoreDelegates.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UObject/GarbageCollection.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	FBoneIndexType ResolveLabelToLODBoneIndex(const UAbstractSkeletonLabelBinding* InLabelBinding, const FUAFLabelReference& InLabel, const UE::UAF::FLODPose& InLODPose)
	{
		const FName AttributeName = InLabelBinding != nullptr ? InLabelBinding->ResolveAttributeName(InLabel) : NAME_None;
		if (AttributeName.IsNone())
		{
			return INVALID_BONE_INDEX;
		}

		const FBoneIndexType LODBoneIndex = InLODPose.FindLODBoneIndexFromBoneName(AttributeName);
		if (LODBoneIndex == INVALID_BONE_INDEX || static_cast<int32>(LODBoneIndex) >= InLODPose.LocalTransformsView.Num())
		{
			return INVALID_BONE_INDEX;
		}

		return LODBoneIndex;
	}
} // anonymous namespace

namespace UE::UAF::AbstractSkeleton::Private
{
	struct FCachedDefaultBindings
	{
		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
	};

	static TMap<TObjectKey<USkeleton>, FCachedDefaultBindings> DefaultBindingsCache;
	static UE::FSharedMutex DefaultBindingsCacheLock;

	// A handle to our ticker when GC runs and we need to clean things up
	static FTSTicker::FDelegateHandle DefaultBindingsCacheGCCleanupTickerHandle;

	// Array of keys to clean up post-GC
	static TArray<TObjectKey<USkeleton>> DefaultBindingsCacheGCKeysToCleanup;

	// The current index of GC keys to process
	static int32 DefaultBindingsCacheGCKeysProcessedIndex = 0;

	static FDelegateHandle DefaultBindingsCachePostGarbageCollectHandle;
	static FDelegateHandle DefaultBindingsCachePreExitHandle;
	static bool bDefaultBindingsCacheInitialized = false;

	static float GDefaultBindingsCacheGCCleanupTimeBudget = 100.0f / (1000.0f * 1000.0f);
	static FAutoConsoleVariableRef CVar_DefaultBindingsCacheGCCleanupTimeBudget(
		TEXT("UAF.AbstractSkeleton.DefaultBindingsCache.GCCleanupTimeBudget"),
		GDefaultBindingsCacheGCCleanupTimeBudget,
		TEXT("Amount of time in seconds that we can use when reclaiming default abstract skeleton bindings post-GC"));

	static constexpr double UnboundedTimeBudget = 0.0;

	// Must be called under the exclusive lock.
	static bool RunGCCleanup(double TimeBudget)
	{
		SCOPED_NAMED_EVENT(UAF_AbstractSkeleton_DefaultBindingsGCCleanup, FColor::Blue);

		if (TimeBudget <= 0.0)
		{
			// No budget specified, process everything
			TimeBudget = UE_DOUBLE_BIG_NUMBER;
		}

		const double StartTime = FPlatformTime::Seconds();

		while (DefaultBindingsCacheGCKeysProcessedIndex < DefaultBindingsCacheGCKeysToCleanup.Num())
		{
			const TObjectKey<USkeleton>& SkeletonKey = DefaultBindingsCacheGCKeysToCleanup[DefaultBindingsCacheGCKeysProcessedIndex];
			if (SkeletonKey.ResolveObjectPtr() == nullptr)
			{
				DefaultBindingsCache.Remove(SkeletonKey);
			}

			DefaultBindingsCacheGCKeysProcessedIndex++;

			if ((FPlatformTime::Seconds() - StartTime) > TimeBudget)
			{
				break;
			}
		}

		if (DefaultBindingsCacheGCKeysProcessedIndex == DefaultBindingsCacheGCKeysToCleanup.Num())
		{
			// We are done
			DefaultBindingsCacheGCKeysToCleanup.Empty();
			DefaultBindingsCacheGCKeysProcessedIndex = 0;
			return true;
		}

		// Not done yet
		return false;
	}

	static bool GCCleanupTicker(float DeltaTime)
	{
		bool bIsDone;
		{
			UE::TUniqueLock Lock(DefaultBindingsCacheLock);
			bIsDone = RunGCCleanup(GDefaultBindingsCacheGCCleanupTimeBudget);
		}

		const bool bFireTickerAgainAfterDelay = !bIsDone;
		return bFireTickerAgainAfterDelay;
	}

	static void HandlePostGarbageCollect()
	{
		UE::TUniqueLock Lock(DefaultBindingsCacheLock);

		if (DefaultBindingsCache.IsEmpty())
		{
			// Nothing to clean up
			return;
		}

		// Start our cleanup.
		// If cleanup was already in progress, we purge whatever remains (shouldn't happen unless we force GC to run)
		if (!DefaultBindingsCacheGCKeysToCleanup.IsEmpty())
		{
			RunGCCleanup(UnboundedTimeBudget);
		}

		if (DefaultBindingsCacheGCCleanupTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(DefaultBindingsCacheGCCleanupTickerHandle);
		}

		// Copy our keys into a temporary array, we'll process them in small batches over time
		DefaultBindingsCache.GenerateKeyArray(DefaultBindingsCacheGCKeysToCleanup);
		DefaultBindingsCacheGCKeysProcessedIndex = 0;

		const float TickerDelay = 0.0f;
		DefaultBindingsCacheGCCleanupTickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("UAF Abstract Skeleton Default Bindings Post-GC Cleanup"), TickerDelay, &GCCleanupTicker);
	}

	static void HandleOnPreExit()
	{
		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(DefaultBindingsCachePostGarbageCollectHandle);
		DefaultBindingsCachePostGarbageCollectHandle.Reset();

		FCoreDelegates::OnPreExit.Remove(DefaultBindingsCachePreExitHandle);
		DefaultBindingsCachePreExitHandle.Reset();

		bool bHadPendingCleanup;
		{
			UE::TUniqueLock Lock(DefaultBindingsCacheLock);

			bHadPendingCleanup = !DefaultBindingsCacheGCKeysToCleanup.IsEmpty();
			if (bHadPendingCleanup)
			{
				RunGCCleanup(UnboundedTimeBudget);
			}
		}

		// Removed outside the lock: RemoveTicker spin-waits for an in-flight GCCleanupTicker,
		// which itself takes the exclusive lock.
		if (bHadPendingCleanup)
		{
			FTSTicker::RemoveTicker(DefaultBindingsCacheGCCleanupTickerHandle);
		}

		{
			UE::TUniqueLock Lock(DefaultBindingsCacheLock);
			DefaultBindingsCache.Empty();
		}
	}

	static void InitializeGameThread()
	{
		check(IsInGameThread());

		DefaultBindingsCachePostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddStatic(&HandlePostGarbageCollect);
		DefaultBindingsCachePreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&HandleOnPreExit);
	}

	// Must be called under the exclusive lock.
	static void Initialize()
	{
		if (IsInGameThread())
		{
			InitializeGameThread();
		}
		else
		{
			FFunctionGraphTask::CreateAndDispatchWhenReady(&InitializeGameThread, TStatId(), nullptr, ENamedThreads::GameThread);
		}

		// Even if we aren't on the game thread, it's fine to be considered initialized; the rest of the setup occurs there.
		bDefaultBindingsCacheInitialized = true;
	}
} // namespace UE::UAF::AbstractSkeleton::Private

namespace UE::UAF::AbstractSkeleton
{
	bool FUtils::GetLocalSpaceTransform(const FUAFBoneTransformLabelBinding& InBinding, const UAbstractSkeletonLabelBinding* InLabelBinding, const FAnimNextGraphLODPose* InPose, FTransform& OutTransform)
	{
		if (InPose == nullptr)
		{
			return false;
		}

		const FBoneIndexType LODBoneIndex = ResolveLabelToLODBoneIndex(InLabelBinding, InBinding.LabelReference, InPose->LODPose);
		if (LODBoneIndex == INVALID_BONE_INDEX)
		{
			return false;
		}

		OutTransform = InPose->LODPose.LocalTransformsView[LODBoneIndex];
		return true;
	}

	bool FUtils::GetComponentSpaceTransform(const FUAFBoneTransformLabelBinding& InBinding, const UAbstractSkeletonLabelBinding* InLabelBinding, const FAnimNextGraphLODPose* InPose, FTransform& OutComponentSpaceTransform)
	{
		if (InPose == nullptr)
		{
			return false;
		}

		const FBoneIndexType LODBoneIndex = ResolveLabelToLODBoneIndex(InLabelBinding, InBinding.LabelReference, InPose->LODPose);
		if (LODBoneIndex == INVALID_BONE_INDEX)
		{
			return false;
		}

		const UE::UAF::FLODPose& LODPose = InPose->LODPose;
		return UE::UAF::FGenerationTools::GetBoneComponentSpaceTransform(
			LODPose.GetLODBoneIndexToParentLODBoneIndexMap(), LODPose.LocalTransformsView, LODBoneIndex, OutComponentSpaceTransform);
	}

	void FUtils::GetOrCreateDefaultBindings(USkeleton* InSkeleton, UAbstractSkeletonSetBinding*& OutSetBinding, UAbstractSkeletonLabelBinding*& OutLabelBinding)
	{
		using namespace UE::UAF::AbstractSkeleton::Private;

		OutSetBinding = nullptr;
		OutLabelBinding = nullptr;

		if (InSkeleton == nullptr)
		{
			return;
		}

		const TObjectKey<USkeleton> SkeletonKey(InSkeleton);
		const uint32 SkeletonKeyHash = GetTypeHash(SkeletonKey);

		// Fast path: already generated for this skeleton.
		{
			UE::TSharedLock Lock(DefaultBindingsCacheLock);
			if (const FCachedDefaultBindings* Cached = DefaultBindingsCache.FindByHash(SkeletonKeyHash, SkeletonKey))
			{
				OutSetBinding = Cached->SetBinding.Get();
				OutLabelBinding = Cached->LabelBinding.Get();
				return;
			}
		}

		// We don't have an instance yet, create one now
		UE::TUniqueLock Lock(DefaultBindingsCacheLock);

		if (!bDefaultBindingsCacheInitialized)
		{
			Initialize();
		}

		// Another thread may have generated it while we waited on the exclusive lock.
		if (const FCachedDefaultBindings* Cached = DefaultBindingsCache.FindByHash(SkeletonKeyHash, SkeletonKey))
		{
			OutSetBinding = Cached->SetBinding.Get();
			OutLabelBinding = Cached->LabelBinding.Get();
			return;
		}

		FGCScopeGuard GCGuard;

		UAbstractSkeletonSetBinding* NewSetBinding = NewObject<UAbstractSkeletonSetBinding>();
		(void)NewSetBinding->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
		NewSetBinding->SetSkeleton(InSkeleton);
		NewSetBinding->AddDefaultAttributes();

		UAbstractSkeletonLabelBinding* NewLabelBinding = NewObject<UAbstractSkeletonLabelBinding>();
		(void)NewLabelBinding->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
		NewLabelBinding->SetSkeleton(InSkeleton);

		FCachedDefaultBindings& Cached = DefaultBindingsCache.AddByHash(SkeletonKeyHash, SkeletonKey);
		Cached.SetBinding = TStrongObjectPtr<UAbstractSkeletonSetBinding>(NewSetBinding);
		Cached.LabelBinding = TStrongObjectPtr<UAbstractSkeletonLabelBinding>(NewLabelBinding);

		OutSetBinding = NewSetBinding;
		OutLabelBinding = NewLabelBinding;
	}
} // namespace UE::UAF::AbstractSkeleton
