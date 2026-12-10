// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemapPoseDataPool.h"
#include "ReferencePose.h"
#include "Async/SharedLock.h"
#include "Async/UniqueLock.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace UE::UAF
{

FRemapPoseDataPool::FRefPoseKey::FRefPoseKey(const FReferencePose& InRefPose)
	: RefPose(&InRefPose)
	, SkeletalMeshComponent(InRefPose.SkeletalMeshComponent.GetEvenIfUnreachable())
	, SkeletalMesh(InRefPose.SkeletalMesh.GetEvenIfUnreachable())
{
}

bool FRemapPoseDataPool::FRefPoseKey::IsStale() const
{
	const bool bHadComponent = SkeletalMeshComponent != TObjectKey<const USkeletalMeshComponent>();
	return SkeletalMesh.ResolveObjectPtr() == nullptr
		|| (bHadComponent && SkeletalMeshComponent.ResolveObjectPtr() == nullptr);
}

FRemapPoseDataPool& FRemapPoseDataPool::Get()
{
	static FRemapPoseDataPool Instance;
	return Instance;
}

const FRemapPoseData& FRemapPoseDataPool::GetRemapData(const FReferencePose& InSourceRefPose, const FReferencePose& InTargetRefPose)
{
	const FRefPosePair Key{ FRefPoseKey(InSourceRefPose), FRefPoseKey(InTargetRefPose) };

	// Fast path: shared lock for lookup (concurrent, no contention).
	{
		UE::TSharedLock ReadLock(PoolLock);
		if (TUniquePtr<FRemapPoseData>* Found = Pool.Find(Key))
		{
			FRemapPoseData& Entry = **Found;
			if (!Entry.ShouldReinit(InSourceRefPose, InTargetRefPose))
			{
				return Entry;
			}
			// Needs reinit, fall through to write lock.
		}
	}

	// Slow path: exclusive lock for creation or reinit.
	// If multiple threads race here with the same key, the first one creates/reinits
	// and subsequent ones find the existing entry with ShouldReinit() == false.
	{
		UE::TUniqueLock WriteLock(PoolLock);
		TUniquePtr<FRemapPoseData>& Entry = Pool.FindOrAdd(Key);
		if (!Entry)
		{
			Entry = MakeUnique<FRemapPoseData>();
		}

		if (Entry->ShouldReinit(InSourceRefPose, InTargetRefPose))
		{
			Entry->Reinit(InSourceRefPose, InTargetRefPose);
		}

		return *Entry;
	}
}

void FRemapPoseDataPool::GarbageCollect()
{
	UE::TUniqueLock WriteLock(PoolLock);
	for (auto It = Pool.CreateIterator(); It; ++It)
	{
		// Use object keys only. The poses may already have been freed.
		const FRefPosePair& Key = It.Key();
		if (Key.Source.IsStale() || Key.Target.IsStale())
		{
			It.RemoveCurrent();
		}
	}
}

} // namespace UE::UAF
