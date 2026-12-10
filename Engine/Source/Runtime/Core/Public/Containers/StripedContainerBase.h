// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Async/ParallelFor.h"
#include "Async/SharedLock.h"
#include "Async/SharedMutex.h"
#include "Async/UniqueLock.h"
#include "HAL/PlatformTLS.h"
#include "Misc/TransactionallySafeRWLock.h"
#include "Misc/ScopeRWLock.h"
#include "Templates/UnrealTemplate.h"

#include <atomic>

/**
 * This locking policy uses FSharedMutex which is lightweight and doesn't consume any OS resources.
 **/
struct FSharedMutexStripedLockingPolicy
{
	typedef UE::FSharedMutex                  MutexType;
	typedef UE::TUniqueLock<UE::FSharedMutex> ExclusiveLockType;
	typedef UE::TSharedLock<UE::FSharedMutex> SharedLockType;
};

/**
 * This locking policy uses a FTransactionallySafeRWLock which supports AutoRTFM but is backed by a RWLock which consumes OS resources.
 **/
struct FTransactionallySafeStripedLockingPolicy
{
	typedef FTransactionallySafeRWLock        MutexType;
	typedef UE::TWriteScopeLock<MutexType>    ExclusiveLockType;
	typedef UE::TReadScopeLock<MutexType>     SharedLockType;
};

// Use FTransactionallySafeRWLock by default for now because there is no transactionally-safe
// FSharedMutex and a bug in FSharedMutex is currently causing deadlocks.
typedef FTransactionallySafeStripedLockingPolicy FDefaultStripedLockingPolicy;

namespace UE::Private
{

/**
 * Shared base for striped, lock-per-bucket wrappers around hashed containers (TMap, TSet, ...).
 *
 * Owns the bucket array, locking machinery, and the protected Apply/Read/Write helpers that derived
 * classes use to express typed operations. Container-agnostic public methods live here too; methods
 * that depend on the container's key/value or element shape stay in the derived class.
 *
 * This is an implementation detail of TStripedMap / TStripedSet — do not inherit from it directly
 * or reference UE::Private::TStripedContainerBase from outside the striped-container headers.
 *
 * ContainerType must expose: Num, Empty, Reset, Shrink, Compact, GetAllocatedSize, Reserve, and a
 * forward-iterable range with CreateIterator() / It.RemoveCurrent() semantics.
 **/
template <int32 BucketCount, typename ContainerType, typename KeyFuncs, typename LockingPolicy>
class TStripedContainerBase
{
	static_assert(BucketCount > 0, "The BucketCount needs to be at least 1");
public:
	typedef ContainerType                     BaseContainerType;
	typedef typename KeyFuncs::KeyInitType    KeyInitType;
	typedef KeyFuncs                          KeyFuncsType;

protected:
	struct FDebuggableMutex
	{
		typename LockingPolicy::MutexType Mutex;
		uint32 ExclusiveLockOwnerThreadId   = 0;
		std::atomic<uint32> SharedLockCount = 0;
	};

	struct FDebuggableSharedLock
	{
		FDebuggableMutex& DebuggableMutex;
		typename LockingPolicy::SharedLockType InnerLock;
		FDebuggableSharedLock(FDebuggableMutex& InDebuggableMutex)
			: DebuggableMutex(InDebuggableMutex)
			, InnerLock(InDebuggableMutex.Mutex)
		{
			check(DebuggableMutex.ExclusiveLockOwnerThreadId == 0);
			DebuggableMutex.SharedLockCount++;
		}

		~FDebuggableSharedLock()
		{
			DebuggableMutex.SharedLockCount--;
		}
	};

	struct FDebuggableExclusiveLock
	{
		FDebuggableMutex& DebuggableMutex;
		typename LockingPolicy::ExclusiveLockType InnerLock;
		FDebuggableExclusiveLock(FDebuggableMutex& InDebuggableMutex)
			: DebuggableMutex(InDebuggableMutex)
			, InnerLock(InDebuggableMutex.Mutex)
		{
			check(DebuggableMutex.ExclusiveLockOwnerThreadId == 0);
			DebuggableMutex.ExclusiveLockOwnerThreadId = FPlatformTLS::GetCurrentThreadId();
		}

		~FDebuggableExclusiveLock()
		{
			DebuggableMutex.ExclusiveLockOwnerThreadId = 0;
		}
	};

#define WITH_STRIPEDCONTAINER_DEBUGGABLE_MUTEX 0
#if WITH_STRIPEDCONTAINER_DEBUGGABLE_MUTEX
	typedef FDebuggableMutex                          MutexType;
	typedef FDebuggableExclusiveLock                  ExclusiveLockType;
	typedef FDebuggableSharedLock                     SharedLockType;
#else
	typedef typename LockingPolicy::MutexType         MutexType;
	typedef typename LockingPolicy::ExclusiveLockType ExclusiveLockType;
	typedef typename LockingPolicy::SharedLockType    SharedLockType;
#endif
#undef WITH_STRIPEDCONTAINER_DEBUGGABLE_MUTEX

	struct FBucket
	{
		mutable MutexType     Lock;
		BaseContainerType     Container;
	} Buckets[BucketCount];

	uint32 GetBucketIndex(uint32 Hash) const
	{
		if constexpr (BucketCount == 1)
		{
			return 0;
		}
		else
		{
			return Hash % BucketCount;
		}
	}

	template <typename FunctionType>
	decltype(auto) ApplyUnlockedByHash(uint32 InHash, FunctionType&& InFunction)
	{
		return InFunction(InHash, Buckets[GetBucketIndex(InHash)]);
	}

	template <typename FunctionType>
	decltype(auto) ApplyUnlocked(KeyInitType InKey, FunctionType&& InFunction)
	{
		return ApplyUnlockedByHash(KeyFuncsType::GetKeyHash(InKey), Forward<FunctionType>(InFunction));
	}

	template <typename LockType, typename FunctionType>
	decltype(auto) ApplyByHash(uint32 InHash, FunctionType&& InFunction) const
	{
		const FBucket& Bucket = Buckets[GetBucketIndex(InHash)];

		LockType ScopeLock(Bucket.Lock);
		return InFunction(InHash, Bucket.Container);
	}

	template <typename LockType, typename FunctionType>
	decltype(auto) Apply(KeyInitType InKey, FunctionType&& InFunction) const
	{
		return ApplyByHash<LockType>(KeyFuncsType::GetKeyHash(InKey), Forward<FunctionType>(InFunction));
	}

	template <typename LockType, typename FunctionType>
	decltype(auto) ApplyByHash(uint32 InHash, FunctionType&& InFunction)
	{
		FBucket& Bucket = Buckets[GetBucketIndex(InHash)];

		LockType ScopeLock(Bucket.Lock);
		return InFunction(InHash, Bucket.Container);
	}

	template <typename LockType, typename FunctionType>
	decltype(auto) Apply(KeyInitType InKey, FunctionType&& InFunction)
	{
		return ApplyByHash<LockType>(KeyFuncsType::GetKeyHash(InKey), Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) Write(KeyInitType InKey, FunctionType&& InFunction)
	{
		return Apply<ExclusiveLockType>(InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) WriteByHash(uint32 InHash, KeyInitType InKey, FunctionType&& InFunction)
	{
		return ApplyByHash<ExclusiveLockType>(InHash, InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) Read(KeyInitType InKey, FunctionType&& InFunction)
	{
		return Apply<SharedLockType>(InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) ReadByHash(uint32 InHash, KeyInitType InKey, FunctionType&& InFunction)
	{
		return ApplyByHash<SharedLockType>(InHash, InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) Read(KeyInitType InKey, FunctionType&& InFunction) const
	{
		return Apply<SharedLockType>(InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	decltype(auto) ReadByHash(uint32 InHash, KeyInitType InKey, FunctionType&& InFunction) const
	{
		return ApplyByHash<SharedLockType>(InHash, InKey, Forward<FunctionType>(InFunction));
	}

	template <typename FunctionType>
	void ForEachContainer(FunctionType&& InFunction)
	{
		for (FBucket& Bucket : Buckets)
		{
			ExclusiveLockType ScopeLock(Bucket.Lock);
			InFunction(Bucket.Container);
		}
	}

	template <typename FunctionType>
	void ParallelForEachContainer(FunctionType&& InFunction)
	{
		ParallelFor(
			BucketCount,
			[this, &InFunction](int32 BucketIndex)
			{
				FBucket& Bucket = Buckets[BucketIndex];
				ExclusiveLockType ScopeLock(Bucket.Lock);
				InFunction(Bucket.Container);
			}
		);
	}

	template <typename FunctionType>
	void ForEachContainer(FunctionType&& InFunction) const
	{
		for (const FBucket& Bucket : Buckets)
		{
			SharedLockType ScopeLock(Bucket.Lock);
			InFunction(Bucket.Container);
		}
	}

	template <typename FunctionType>
	void ParallelForEachContainer(FunctionType&& InFunction) const
	{
		ParallelFor(
			BucketCount,
			[this, &InFunction](int32 BucketIndex)
			{
				const FBucket& Bucket = Buckets[BucketIndex];
				SharedLockType ScopeLock(Bucket.Lock);
				InFunction(Bucket.Container);
			}
		);
	}

public:
	/** Removes all elements from the container. */
	void Empty()
	{
		ForEachContainer(
			[](BaseContainerType& Container)
			{
				Container.Empty();
			}
		);
	}

	/** Efficiently empties out the container but preserves all allocations and capacities */
	void Reset()
	{
		ForEachContainer(
			[](BaseContainerType& Container)
			{
				Container.Reset();
			}
		);
	}

	/** Shrinks the container to avoid slack. */
	void Shrink()
	{
		ForEachContainer(
			[](BaseContainerType& Container)
			{
				Container.Shrink();
			}
		);
	}

	/** Compacts the container to remove holes */
	void Compact()
	{
		ForEachContainer(
			[](BaseContainerType& Container)
			{
				Container.Compact();
			}
		);
	}

	/** @return The number of elements in the container. */
	[[nodiscard]] int32 Num() const
	{
		int32 Count = 0;
		ForEachContainer(
			[&Count](const BaseContainerType& Container)
			{
				Count += Container.Num();
			}
		);

		return Count;
	}

	/**
	 * Helper function to return the amount of memory allocated by this
	 * container.
	 * Only returns the size of allocations made directly by the container, not the elements themselves.
	 *
	 * @returns Number of bytes allocated by this container.
	 */
	[[nodiscard]] SIZE_T GetAllocatedSize() const
	{
		SIZE_T Total = 0;
		ForEachContainer(
			[&Total](const BaseContainerType& Container)
			{
				Total += Container.GetAllocatedSize();
			}
		);

		return Total;
	}

	/**
	 * Reserves memory such that the container can contain at least Number elements. The reserved memory is distributed across stripes.
	 *
	 * @param Number The number of elements that the container should be able to contain after allocation.
	 * @see Shrink
	 */
	void Reserve(int32 Number)
	{
		int32 NumberPerContainer = Number / BucketCount;
		ForEachContainer(
			[NumberPerContainer](BaseContainerType& Container)
			{
				Container.Reserve(NumberPerContainer);
			}
		);
	}

	/**
	 * Calls a function on all elements of the container with exclusive access (elements can be modified).
	 *
	 * @param InFunction The callback to run on each item of the container.
	 */
	template <typename FunctionType>
	void ForEach(FunctionType&& InFunction)
	{
		ForEachContainer(
			[&InFunction](BaseContainerType& Container)
			{
				for (auto& Item : Container)
				{
					InFunction(Item);
				}
			}
		);
	}

	/**
	 * Calls a function on all elements of the container with exclusive access (elements can be modified).
	 *
	 * @param InFunction A thread-safe callback to run on each item of the container.
	 */
	template <typename FunctionType>
	void ParallelForEach(FunctionType&& InFunction)
	{
		ParallelForEachContainer(
			[&InFunction](BaseContainerType& Container)
			{
				for (auto& Item : Container)
				{
					InFunction(Item);
				}
			}
		);
	}

	/**
	 * Calls a function on all elements of the container with shared access (elements can only be read).
	 *
	 * @param InFunction The callback to run on each item of the container.
	 */
	template <typename FunctionType>
	void ForEach(FunctionType&& InFunction) const
	{
		ForEachContainer(
			[&InFunction](const BaseContainerType& Container)
			{
				for (const auto& Item : Container)
				{
					InFunction(Item);
				}
			}
		);
	}

	/**
	 * Calls a function on all elements of the container with shared access (elements can only be read).
	 *
	 * @param InFunction A thread-safe callback to run on each item of the container.
	 */
	template <typename FunctionType>
	void ParallelForEach(FunctionType&& InFunction) const
	{
		ParallelForEachContainer(
			[&InFunction](const BaseContainerType& Container)
			{
				for (const auto& Item : Container)
				{
					InFunction(Item);
				}
			}
		);
	}

	/**
	 * Removes all elements where the predicate returns true.
	 *
	 * @param InPredicate  The predicate to call to determine if an item should be removed.
	 * @return The number of items that were removed.
	 */
	template <typename PredicateType>
	int32 RemoveIf(PredicateType&& InPredicate)
	{
		int32 RemovedCount = 0;
		ForEachContainer(
			[&RemovedCount, &InPredicate](BaseContainerType& Container)
			{
				for (auto It = Container.CreateIterator(); It; ++It)
				{
					if (InPredicate(*It))
					{
						It.RemoveCurrent();
						RemovedCount++;
					}
				}
			}
		);
		return RemovedCount;
	}

	/**
	 * Removes all elements where the predicate returns true.
	 *
	 * @param InPredicate  A thread-safe predicate to call to determine if an item should be removed.
	 * @return The number of items that were removed.
	 */
	template <typename PredicateType>
	int32 ParallelRemoveIf(PredicateType&& InPredicate)
	{
		std::atomic<int32> RemovedCount = 0;
		ParallelForEachContainer(
			[&RemovedCount, &InPredicate](BaseContainerType& Container)
			{
				int32 LocalRemoveCount = 0;
				for (auto It = Container.CreateIterator(); It; ++It)
				{
					if (InPredicate(*It))
					{
						It.RemoveCurrent();
						LocalRemoveCount++;
					}
				}
				RemovedCount += LocalRemoveCount;
			}
		);
		return RemovedCount.load();
	}
};

} // namespace UE::Private
