// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Containers/Set.h"
#include "Containers/StripedContainerBase.h"

/**
 * The base class of striped sets which is a wrapper that adds thread-safety and contention reduction over regular sets.
 *
 * The interface is restricted compared to regular sets to keep the container internally consistent:
 *   - Find() returns the element by value rather than a pointer; pointers/references would dangle once the lock is released.
 *   - Stored elements are never exposed by mutable reference. Mutating an element could change its key and leave it stranded
 *     in a bucket whose index no longer matches its hash. Callers that need to update an element must remove it and re-add
 *     the new version, or use a TStripedMap keyed by the stable portion of the data.
 *   - FSetElementId values are not exposed because they are not stable across locks.
 *
 * The ByHash() functions are somewhat dangerous but particularly useful in two scenarios:
 * -- Heterogeneous lookup to avoid creating expensive keys like FString when looking up by const TCHAR*.
 *	  You must ensure the hash is calculated in the same way as ElementType is hashed.
 *    If possible put both ComparableKey and ElementType hash functions next to each other in the same header
 *    to avoid bugs when the ElementType hash function is changed.
 * -- Reducing contention around hash tables protected by a lock.
 *    This class manage this automatically so you don't have to work with ByHash function in this case.
 *
 **/
template <int32 BucketCount, typename BaseSetType, typename ElementType, typename KeyFuncs, typename LockingPolicy>
class TStripedSetBase : public UE::Private::TStripedContainerBase<BucketCount, BaseSetType, KeyFuncs, LockingPolicy>
{
	using Super = UE::Private::TStripedContainerBase<BucketCount, BaseSetType, KeyFuncs, LockingPolicy>;
public:
	typedef BaseSetType                       SetType;
	typedef typename Super::KeyInitType       KeyInitType;
	typedef KeyFuncs                          KeyFuncsType;

protected:
	using typename Super::ExclusiveLockType;
	using typename Super::SharedLockType;
	using typename Super::FBucket;

	using Super::ApplyUnlocked;
	using Super::ApplyUnlockedByHash;
	using Super::Read;
	using Super::Write;
	using Super::WriteByHash;
	using Super::ForEachContainer;
	using Super::ParallelForEachContainer;

public:
	/**
	 * Returns a copy of the element matching the key, or a default-constructed element if not found.
	 *
	 *   Best for simple element types like PODs or TSharedPtr.
	 *   Returns by value because returning a pointer or reference to interior set storage would be unsafe once the lock is released.
	 *
	 * @param InKey The key to look for.
	 * @return a copy of the element matching the key, or ElementType() if not found.
	 */
	ElementType Find(KeyInitType InKey) const
	{
		return Read(InKey, [&InKey](uint32 Hash, const SetType& Set)
			{
				const ElementType* Result = Set.FindByHash(Hash, InKey);
				if (Result)
				{
					return *Result;
				}

				return ElementType();
			}
		);
	}

	/**
	 * Calls a function when the element is found while holding a lock on the set.
	 *
	 *   Best for more complex types that you don't want to wrap under TSharedPtr
	 *   and where returning a copy would be wasteful.
	 *
	 * @param InKey       The key to look for.
	 * @param InFunction  The function to call on the element (if found).
	 * @return true if the set contains the key and an element was found.
	 */
	template <typename FunctionType>
	bool FindAndApply(KeyInitType InKey, FunctionType&& InFunction) const
	{
		return Read(InKey, [&InKey, &InFunction](uint32 Hash, const SetType& Set)
			{
				const ElementType* Result = Set.FindByHash(Hash, InKey);
				if (Result)
				{
					InFunction(*Result);
					return true;
				}

				return false;
			}
		);
	}

	/**
	 * Check if the set contains the specified key.
	 *
	 * @param InKey The key to check for.
	 * @return true if the set contains the key.
	 */
	[[nodiscard]] bool Contains(KeyInitType InKey) const
	{
		return Read(InKey, [&InKey](uint32 Hash, const SetType& Set) { return Set.ContainsByHash(Hash, InKey); });
	}

	/**
	 * Adds an element to the set, constructing it from the provided argument.
	 *
	 * Unlike TSet::Emplace, the element is constructed once before being moved into the chosen bucket — we must materialize
	 * an element to compute its key hash and pick a bucket before taking any per-bucket lock.
	 *
	 * @param InArg  Argument to forward to the ElementType constructor (or an existing element to copy/move in).
	 */
	template <typename ArgType = ElementType>
	void Emplace(ArgType&& InArg)
	{
		ElementType NewElement(Forward<ArgType>(InArg));
		const uint32 KeyHash = KeyFuncsType::GetKeyHash(KeyFuncsType::GetSetKey(NewElement));
		this->template ApplyByHash<ExclusiveLockType>(KeyHash, [&NewElement](uint32 Hash, SetType& Set)
			{
				Set.EmplaceByHash(Hash, MoveTemp(NewElement));
			});
	}

	/**
	 * Adds an element to the set.
	 *
	 * @param InElement The element to add.
	 */
	void Add(const ElementType& InElement)
	{
		return Emplace(InElement);
	}

	/**
	 * Adds an element to the set, moving it into the set's storage.
	 *
	 * @param InElement The element to add.
	 */
	void Add(ElementType&& InElement)
	{
		return Emplace(MoveTempIfPossible(InElement));
	}

	/**
	 * Adds an element to the set using a precomputed hash. See class documentation section on ByHash() functions.
	 *
	 * @param InKeyHash  The precomputed hash of the element's key.
	 * @param InElement  The element to add.
	 */
	void AddByHash(uint32 InKeyHash, const ElementType& InElement)
	{
		this->template ApplyByHash<ExclusiveLockType>(InKeyHash, [&InElement](uint32 Hash, SetType& Set)
			{
				Set.AddByHash(Hash, InElement);
			});
	}

	/**
	 * Adds an element to the set using a precomputed hash, moving it into the set's storage.
	 *
	 * @param InKeyHash  The precomputed hash of the element's key.
	 * @param InElement  The element to add.
	 */
	void AddByHash(uint32 InKeyHash, ElementType&& InElement)
	{
		this->template ApplyByHash<ExclusiveLockType>(InKeyHash, [&InElement](uint32 Hash, SetType& Set)
			{
				Set.AddByHash(Hash, MoveTempIfPossible(InElement));
			});
	}

	/**
	 * Finds the element matching the supplied element's key, or adds the supplied element if no match exists.
	 *
	 *   Returns by value because returning a pointer or reference to interior set storage would be unsafe once the lock is released.
	 *
	 * @param InElement  The element to look up and add if missing.
	 * @return a copy of the matching or newly-added element.
	 */
	ElementType FindOrAdd(const ElementType& InElement)
	{
		const uint32 KeyHash = KeyFuncsType::GetKeyHash(KeyFuncsType::GetSetKey(InElement));
		return ApplyUnlockedByHash(KeyHash, [&InElement](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					if (const ElementType* Result = Bucket.Container.FindByHash(Hash, KeyFuncsType::GetSetKey(InElement)))
					{
						return *Result;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				if (const ElementType* Result = Bucket.Container.FindByHash(Hash, KeyFuncsType::GetSetKey(InElement)))
				{
					return *Result;
				}

				Bucket.Container.AddByHash(Hash, InElement);
				return InElement;
			});
	}

	/**
	 * Finds the element matching the supplied element's key, or moves the supplied element into the set if no match exists.
	 *
	 * @param InElement  The element to look up and move-add if missing.
	 * @return a copy of the matching or newly-added element.
	 */
	ElementType FindOrAdd(ElementType&& InElement)
	{
		const uint32 KeyHash = KeyFuncsType::GetKeyHash(KeyFuncsType::GetSetKey(InElement));
		return ApplyUnlockedByHash(KeyHash, [&InElement](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					if (const ElementType* Result = Bucket.Container.FindByHash(Hash, KeyFuncsType::GetSetKey(InElement)))
					{
						return *Result;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				if (const ElementType* Result = Bucket.Container.FindByHash(Hash, KeyFuncsType::GetSetKey(InElement)))
				{
					return *Result;
				}

				ElementType Copy = InElement;
				Bucket.Container.AddByHash(Hash, MoveTempIfPossible(InElement));
				return Copy;
			});
	}

	/**
	 * Finds the element matching the key, or invokes the producer to materialize a new element if missing.
	 *
	 * @param InKey             The key to look for.
	 * @param InProduceFunction A function returning the new element to add when the key is missing.
	 * @return a copy of the matching or newly-produced element.
	 */
	template <typename ProduceFunctionType>
	ElementType FindOrProduce(KeyInitType InKey, ProduceFunctionType&& InProduceFunction)
	{
		return ApplyUnlocked(InKey,
			[&InKey, &InProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
					{
						return *Result;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
				{
					return *Result;
				}

				ElementType Produced = InProduceFunction();
				ElementType Copy = Produced;
				Bucket.Container.AddByHash(Hash, MoveTempIfPossible(Produced));
				return Copy;
			});
	}

	/**
	 * Calls ProduceFunction to produce an element if the key is missing, then calls ApplyFunction on the element.
	 *
	 * @param InKey             The key to look for.
	 * @param InProduceFunction The function to call to produce a new element associated with the key.
	 * @param InApplyFunction   The function to call with the const element reference when the key is found or has been produced.
	 */
	template <typename ProduceFunctionType, typename ApplyFunctionType>
	void FindOrProduceAndApply(KeyInitType InKey, ProduceFunctionType&& InProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		ApplyUnlocked(InKey,
			[&InKey, &InApplyFunction, &InProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
					{
						InApplyFunction(*Result);
						return;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
				{
					InApplyFunction(*Result);
					return;
				}

				FSetElementId Id = Bucket.Container.AddByHash(Hash, InProduceFunction());
				const ElementType& Stored = Bucket.Container.Get(Id);
				InApplyFunction(Stored);
			});
	}

	/**
	 * Calls TryProduceFunction to produce an element if the key is missing, then calls ApplyFunction on the element if one exists.
	 *
	 * @param InKey                The key to look for.
	 * @param InTryProduceFunction The function to call to produce a new element. Receives an out reference and returns true on success.
	 * @param InApplyFunction      The function to call with the const element reference when the key is found or has been produced.
	 * @return true if an element was found or produced, false if TryProduceFunction failed.
	 */
	template <typename TryProduceFunctionType, typename ApplyFunctionType>
	bool FindOrTryProduceAndApply(KeyInitType InKey, TryProduceFunctionType&& InTryProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		return ApplyUnlocked(InKey,
			[&InKey, &InApplyFunction, &InTryProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
					{
						InApplyFunction(*Result);
						return true;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				if (const ElementType* Result = Bucket.Container.FindByHash(Hash, InKey))
				{
					InApplyFunction(*Result);
					return true;
				}

				ElementType NewElement;
				if (InTryProduceFunction(NewElement))
				{
					FSetElementId Id = Bucket.Container.AddByHash(Hash, MoveTemp(NewElement));
					const ElementType& Stored = Bucket.Container.Get(Id);
					InApplyFunction(Stored);
					return true;
				}

				return false;
			});
	}

	/**
	 * Removes the element matching the specified key.
	 *
	 * @param InKey The key to remove.
	 * @return The number of elements that were removed.
	 */
	int32 Remove(KeyInitType InKey)
	{
		return Write(InKey, [&InKey](uint32 Hash, SetType& Set) { return Set.RemoveByHash(Hash, InKey); });
	}

	/** See Remove() and class documentation section on ByHash() functions */
	int32 RemoveByHash(uint32 InKeyHash, KeyInitType InKey)
	{
		return WriteByHash(InKeyHash, InKey, [&InKey](uint32 Hash, SetType& Set) { return Set.RemoveByHash(Hash, InKey); });
	}

	/**
	 * Removes the element matching the key only if the predicate returns true.
	 *
	 * The predicate receives the matched element by non-const reference so callers can MoveTemp the contents into
	 * external storage before the element is removed. This is only safe when the predicate returns true — moving
	 * from an element and then returning false leaves the set holding a moved-from element with a potentially
	 * inconsistent key/bucket relationship.
	 *
	 * @param InKey        The key to look up.
	 * @param InPredicate  The predicate to call on the matched element to decide whether to remove it.
	 * @return The number of elements that were removed (0 or 1).
	 */
	template <typename PredicateType>
	int32 RemoveIf(KeyInitType InKey, PredicateType&& InPredicate)
	{
		return Write(InKey,
			[&InKey, &InPredicate](uint32 Hash, SetType& Set)
			{
				FSetElementId ElementId = Set.FindIdByHash(Hash, InKey);
				if (ElementId.IsValidId() && InPredicate(Set.Get(ElementId)))
				{
					Set.Remove(ElementId);
					return 1;
				}

				return 0;
			});
	}

	// Inherit the predicate-only RemoveIf / ParallelRemoveIf overloads from the shared base.
	using Super::RemoveIf;
	using Super::ParallelRemoveIf;

	/**
	 * Remove the element matching the specified key and copy it into the supplied out parameter.
	 *
	 * @param InKey              The key to search for.
	 * @param OutRemovedElement  If found, the element that was removed (not modified if the key was not found).
	 * @return true if the key was found and the element was removed.
	 */
	bool RemoveAndCopyElement(KeyInitType InKey, ElementType& OutRemovedElement)
	{
		return Write(InKey, [&InKey, &OutRemovedElement](uint32 Hash, SetType& Set)
			{
				FSetElementId ElementId = Set.FindIdByHash(Hash, InKey);
				if (!ElementId.IsValidId())
				{
					return false;
				}

				OutRemovedElement = Set.Get(ElementId);
				Set.Remove(ElementId);
				return true;
			});
	}

	/**
	 * Find an element matching the specified key, remove it from the set, and return it.
	 *
	 * Triggers an assert if no element matches the key.
	 *
	 * @param InKey The key to search for.
	 * @return The element that was removed.
	 */
	ElementType FindAndRemoveChecked(KeyInitType InKey)
	{
		return Write(InKey, [&InKey](uint32 Hash, SetType& Set)
			{
				FSetElementId ElementId = Set.FindIdByHash(Hash, InKey);
				check(ElementId.IsValidId());
				ElementType Removed = MoveTemp(Set.Get(ElementId));
				Set.Remove(ElementId);
				return Removed;
			});
	}

	/**
	 * Collect a copy of every element in the set into an array.
	 *
	 * @return TArray<ElementType> containing copies of every element.
	 */
	template <typename Allocator = FDefaultAllocator>
	TArray<ElementType, Allocator> Array() const
	{
		TArray<ElementType, Allocator> Result;
		Result.Reserve(this->Num());
		Super::ForEach(
			[&Result](const ElementType& Element)
			{
				Result.Add(Element);
			}
		);
		return Result;
	}

};

/**
 * A wrapper over a TSet class with additional thread-safety guarantees and contention reduction.
 **/
template <
	int32 BucketCount,
	typename ElementType,
	typename KeyFuncs = DefaultKeyFuncs<ElementType>,
	typename Allocator = FDefaultSetAllocator,
	typename LockingPolicy = FDefaultStripedLockingPolicy
>
class TStripedSet : public TStripedSetBase<BucketCount, TSet<ElementType, KeyFuncs, Allocator>, ElementType, KeyFuncs, LockingPolicy>
{
public:
	using Super = TStripedSetBase<BucketCount, TSet<ElementType, KeyFuncs, Allocator>, ElementType, KeyFuncs, LockingPolicy>;
};
