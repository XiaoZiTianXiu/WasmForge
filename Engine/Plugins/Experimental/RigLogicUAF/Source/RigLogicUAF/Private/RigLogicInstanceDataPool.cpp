// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigLogicInstanceDataPool.h"
#include "RigLogicUAF.h"

namespace UE::UAF
{
	TSharedPtr<FRigLogicInstanceData> FRigLogicInstanceDataPool::RequestData(const USkeletalMesh* InSkeletalMesh, const FNamedSetSchema& NamedSet)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		const TObjectKey<const USkeletalMesh> Key(InSkeletalMesh);

		// Fast path: Read lock for lookup (concurrent, no contention).
		{
			FRWScopeLock ReadLock(PoolLock, SLT_ReadOnly);
			if (const TSharedPtr<FRigLogicInstanceData>* Found = Pool.Find(Key))
			{
				return *Found;
			}
		}

		// Slow path: Write lock for creation.
		// If multiple threads race here with the same key, the first one creates and subsequent ones find the existing entry.
		{
			FRWScopeLock WriteLock(PoolLock, SLT_Write);
			TSharedPtr<FRigLogicInstanceData>& Entry = Pool.FindOrAdd(Key);
			if (!Entry)
			{
				Entry = MakeShared<FRigLogicInstanceData>();
				Entry->Init(InSkeletalMesh, NamedSet);
			}
			return Entry;
		}
	}

	void FRigLogicInstanceDataPool::GarbageCollect()
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));
		FRWScopeLock WriteLock(PoolLock, SLT_Write);

		for (auto It = Pool.CreateIterator(); It; ++It)
		{
			if (!It->Key.ResolveObjectPtr())
			{
				It.RemoveCurrent();
			}
		}
	}
	
	// ---------------------------------------------------------------------------
	// Deprecated rig logic instance data
	// ---------------------------------------------------------------------------
	
	TSharedPtr<FRigLogicInstanceData_DEPRECATED> FRigLogicInstanceDataPool_DEPRECATED::RequestData(const UE::UAF::FReferencePose* InReferencePose)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));

		// Only lock while searching
		{
			FScopeLock Lock(&PoolAccessCriticalSection);

			if (TArray<TSharedPtr<FRigLogicInstanceData_DEPRECATED>>* Found = Datas.Find(InReferencePose->SkeletalMesh))
			{
				if (!Found->IsEmpty())
				{
					// We have pre-allocated data already, use one that is already there.
					return Found->Pop();
				}
			}
		}
		// We don't need to keep things locked here as we're creating a new object
		// Initializing a new data is not a lightweight operation, so be sure to close the lock first.

		// We don't have any pool datas in the array yet. Create a new one.
		TSharedPtr<FRigLogicInstanceData_DEPRECATED> NewObject = TSharedPtr<FRigLogicInstanceData_DEPRECATED>(new FRigLogicInstanceData_DEPRECATED());
		NewObject->Init(InReferencePose);
		return NewObject;
	}

	void FRigLogicInstanceDataPool_DEPRECATED::FreeData(TWeakObjectPtr<const USkeletalMesh> SkeletalMesh, TSharedPtr<FRigLogicInstanceData_DEPRECATED> InData)
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));
		FScopeLock Lock(&PoolAccessCriticalSection);

		// Do we have an element for the given skel mesh?
		TArray<TSharedPtr<FRigLogicInstanceData_DEPRECATED>>* Found = Datas.Find(SkeletalMesh);
		if (!Found)
		{
			// We don't. Create a new one and add the instance data to it.
			TArray<TSharedPtr<FRigLogicInstanceData_DEPRECATED>> NewArray;
			NewArray.Add(InData);
			Datas.Add(SkeletalMesh, NewArray);
		}
		else
		{
			// Found one, just add the instance data back in.
			Found->Add(InData);
		}
	}

	void FRigLogicInstanceDataPool_DEPRECATED::GarbageCollect()
	{
		LLM_SCOPE_BYNAME(TEXT("Animation/RigLogic"));
		FScopeLock Lock(&PoolAccessCriticalSection);

		for (auto Iterator = Datas.CreateIterator(); Iterator; ++Iterator)
		{
			// Remove cached instance datas for skeletal meshes that are not loaded anymore.
			if (!Iterator->Key.IsValid())
			{
				Iterator.RemoveCurrent();
			}
		}
	}

	void FRigLogicInstanceDataPool_DEPRECATED::Log()
	{
		FScopeLock Lock(&PoolAccessCriticalSection);

		UE_LOGF(LogRigLogicUAF, Display, "Pool data:");
		uint32 Counter = 0;
		for (auto Iterator = Datas.CreateIterator(); Iterator; ++Iterator)
		{
			if (Iterator->Key.IsValid())
			{
				const USkeletalMesh* SkeletalMesh = Iterator->Key.Get();
				UE_LOGF(LogRigLogicUAF, Display, "   - Skeletal Mesh %ls:", *SkeletalMesh->GetPathName());

				const TArray<TSharedPtr<FRigLogicInstanceData_DEPRECATED>>& InstanceDataArray = Iterator->Value;
				for (int32 i = 0; i < InstanceDataArray.Num(); ++i)
				{
					UE_LOGF(LogRigLogicUAF, Display, "      + InstanceData %i (0x%lld):", i, InstanceDataArray[i].Get());
				}
			}
			else
			{
				UE_LOGF(LogRigLogicUAF, Warning, "Entry %i linked to an invalid skeletal mesh.", Counter);
			}
			Counter++;
		}
	}
} // namespace UE::UAF
