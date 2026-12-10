// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Containers/Map.h"
#include "Containers/StripedContainerBase.h"

/** Back-compat aliases for the previously map-specific locking policy names. **/
using FSharedMutexStripedMapLockingPolicy        = FSharedMutexStripedLockingPolicy;
using FTransactionallySafeStripedMapLockingPolicy = FTransactionallySafeStripedLockingPolicy;
using FDefaultStripedMapLockingPolicy             = FDefaultStripedLockingPolicy;

/**
 * The base class of striped maps which is a wrapper that adds thread-safety and contention reduction over regular maps.
 *
 * The interface is slightly modified compared to regular maps to avoid some thread-safety issues that would arise if we
 * returned pointers or reference to memory inside the map after the lock on a bucket had been released.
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
template <int32 BucketCount, typename BaseMapType, typename KeyType, typename ValueType, typename SetAllocator, typename KeyFuncs, typename LockingPolicy>
class TStripedMapBase : public UE::Private::TStripedContainerBase<BucketCount, BaseMapType, KeyFuncs, LockingPolicy>
{
	using Super = UE::Private::TStripedContainerBase<BucketCount, BaseMapType, KeyFuncs, LockingPolicy>;
public:
	typedef BaseMapType                       MapType;
	typedef typename Super::KeyInitType       KeyInitType;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UE_DEPRECATED(5.8, "KeyConstPointerType is deprecated - use KeyInitType instead.")
	typedef typename BaseMapType::KeyConstPointerType KeyConstPointerType;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	typedef KeyFuncs                          KeyFuncsType;

protected:
	using typename Super::ExclusiveLockType;
	using typename Super::SharedLockType;
	using typename Super::FBucket;

	using Super::ApplyUnlocked;
	using Super::Read;
	using Super::Write;
	using Super::WriteByHash;
	using Super::ForEachContainer;
	using Super::ParallelForEachContainer;

public:
	/**
	 * Gets you a copy of the value.
	 *
	 *   Best for simple value types like PODs or TSharedPtr.
	 *
	 * @param InKey The key to look for.
	 * @return a copy of the value for this key.
	 */
	ValueType FindRef(KeyInitType InKey) const
	{
		return Read(InKey, [&InKey](uint32 Hash, const MapType& Map)
			{
				const ValueType* Result = Map.FindByHash(Hash, InKey);
				if (Result)
				{
					return *Result;
				}

				return ValueType();
			}
		);
	}

	/**
	 * Calls a function when the value is found while holding a lock on the map.
	 *
	 *   Best for more complex types that you don't want to wrap under TSharedPtr
	 *   and where returning a copy would be wasteful.
	 *
	 * @param InKey       The key to look for.
	 * @param InFunction  The function to call on the value (if found).
	 * @return true if the map contains the key and a value was found.
	 */
	template <typename FunctionType>
	bool FindAndApply(KeyInitType InKey, FunctionType&& InFunction) const
	{
		return Read(InKey, [&InKey, &InFunction](uint32 Hash, const MapType& Map)
			{
				const ValueType* Result = Map.FindByHash(Hash, InKey);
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
	 * Calls a function to update a value if it has been found.
	 *
	 * @param InKey             The key to check for.
	 * @param InUpdateFunction  The function to call on the value (if found).
	 * @return true if the map contains the key and a value was found.
	 */
	template <typename UpdateFunctionType>
	bool FindAndApply(KeyInitType InKey, UpdateFunctionType&& InUpdateFunction)
	{
		return Write(InKey, [&InKey, &InUpdateFunction](uint32 Hash, MapType& Map)
			{
				ValueType* Result = Map.FindByHash(Hash, InKey);
				if (Result)
				{
					InUpdateFunction(*Result);
					return true;
				}

				return false;
			}
		);
	}

	/**
	 * Check if map contains the specified key.
	 *
	 * @param InKey The key to check for.
	 * @return true if the map contains the key.
	 */
	[[nodiscard]] bool Contains(KeyInitType InKey) const
	{
		return Read(InKey, [&InKey](uint32 Hash, const MapType& Map) { return Map.ContainsByHash(Hash, InKey); });
	}

	/**
	 * Sets the value associated with a key.
	 *
	 * @param InKey The key to associate the value with.
	 * @param InValue The value to associate with the key.
	 */
	template <typename InitKeyType = KeyType, typename InitValueType = ValueType>
	void Emplace(InitKeyType&& InKey, InitValueType&& InValue)
	{
		return Write(InKey, [&InKey, &InValue](uint32 Hash, MapType& Map)
			{
				Map.EmplaceByHash(Hash, Forward<InitKeyType>(InKey), Forward<InitValueType>(InValue));
			}
		);
	}

	/**
	 * Set the value associated with a key.
	 *
	 * @param InKey The key to associate the value with.
	 * @param InValue The value to associate with the key.
	 */
	void Add(const KeyType& InKey, const ValueType& InValue)
	{
		return Emplace(InKey, InValue);
	}

	/**
	 * Set the value associated with a key.
	 *
	 * @param InKey The key to associate the value with.
	 * @param InValue The value to associate with the key.
	 */
	void Add(const KeyType& InKey, ValueType&& InValue)
	{
		return Emplace(InKey, MoveTempIfPossible(InValue));
	}

	/**
	 * Set the value associated with a key.
	 *
	 * @param InKey The key to associate the value with.
	 * @param InValue The value to associate with the key.
	 */
	void Add(KeyType&& InKey, const ValueType& InValue)
	{
		return Emplace(MoveTempIfPossible(InKey), InValue);
	}

	/**
	 * Set the value associated with a key.
	 *
	 * @param InKey The key to associate the value with.
	 * @param InValue The value to associate with the key.
	 */
	void Add(KeyType&& InKey, ValueType&& InValue)
	{
		return Emplace(MoveTempIfPossible(InKey), MoveTempIfPossible(InValue));
	}

	/**
	* Finds or produce a value associated with the key.
	*
	* @param InKey             The key to look for.
	* @param InProduceFunction The function to call to produce a new value if the key is missing.
	* @return a copy the value associated with the key.
	*/
	template <typename ProduceFunctionType>
	ValueType FindOrProduce(const KeyType& InKey, ProduceFunctionType&& InProduceFunction)
	{
		return ApplyUnlocked(InKey,
			[this, &InKey, &InProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					const ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
					if (Result)
					{
						return *Result;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
				if (Result)
				{
					return *Result;
				}

				return Bucket.Container.AddByHash(Hash, InKey, InProduceFunction());
			});
	}

	/**
	* Calls ProduceFunction to produce a value if the key is missing, then calls ApplyFunction on the value.
	*
	* @param InKey             The key to look for.
	* @param InProduceFunction The function to call to produce a new value associated with the key.
	* @param InApplyFunction   The function to call with the const value reference when the key is found or has been produced.
	*/
	template <typename ProduceFunctionType, typename ApplyFunctionType>
	void FindOrProduceAndApply(const KeyType& InKey, ProduceFunctionType&& InProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		ApplyUnlocked(InKey,
			[this, &InKey, &InApplyFunction, &InProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					const ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
					if (Result)
					{
						InApplyFunction(*Result);
						return;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
				if (Result)
				{
					InApplyFunction(*Result);
					return;
				}

				InApplyFunction(Bucket.Container.AddByHash(Hash, InKey, InProduceFunction()));
			});
	}

	/**
	* Calls TryProduceFunction to produce a value if the key is missing, then calls ApplyFunction on the value if one exists.
	*
	* @param InKey                The key to look for.
	* @param InTryProduceFunction The function to call to produce a new value associated with the key.
	* @param InApplyFunction      The function to call with the const value reference when the key is found or has been produced.
	* @return true if a value was found or produced, false if TryProduceFunction failed.
	*/
	template <typename TryProduceFunctionType, typename ApplyFunctionType>
	bool FindOrTryProduceAndApply(const KeyType& InKey, TryProduceFunctionType&& InTryProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		return ApplyUnlocked(InKey,
			[this, &InKey, &InApplyFunction, &InTryProduceFunction](uint32 Hash, FBucket& Bucket)
			{
				{
					SharedLockType ScopeLock(Bucket.Lock);
					const ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
					if (Result)
					{
						InApplyFunction(*Result);
						return true;
					}
				}

				ExclusiveLockType ScopeLock(Bucket.Lock);
				const ValueType* Result = Bucket.Container.FindByHash(Hash, InKey);
				if (Result)
				{
					InApplyFunction(*Result);
					return true;
				}

				ValueType Value;
				if (InTryProduceFunction(Value))
				{
					InApplyFunction(Bucket.Container.AddByHash(Hash, InKey, MoveTemp(Value)));
					return true;
				}

				return false;
			});
	}

	/**
	* Calls ProduceFunction to produce a value if the key is missing, then calls ApplyFunction on the value.
	*
	* @param InKey             The key to look for.
	* @param InProduceFunction The function to call to produce a new value associated with the key.
	* @param InApplyFunction   The function to call with the value reference when the key is found or has been produced.
	*/
	template <typename ProduceFunctionType, typename ApplyFunctionType>
	void FindOrProduceAndApplyForWrite(const KeyType& InKey, ProduceFunctionType&& InProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		return Write(InKey, [&InKey, &InProduceFunction, &InApplyFunction](uint32 Hash, MapType& Map)
		{
			ValueType* Result = Map.FindByHash(Hash, InKey);
			if (Result)
			{
				InApplyFunction(*Result);
			}
			else
			{
				InApplyFunction(Map.EmplaceByHash(Hash, InKey, InProduceFunction()));
			}
		});
	}

	/**
	* Calls TryProduceFunction to produce a value if the key is missing, then calls ApplyFunction on the value if one exists.
	*
	* @param InKey                The key to look for.
	* @param InTryProduceFunction The function to call to produce a new value associated with the key.
	* @param InApplyFunction      The function to call with the value reference when the key is found or has been produced.
	* @return true if a value was found or produced, false if TryProduceFunction failed.
	*/
	template <typename TryProduceFunctionType, typename ApplyFunctionType>
	bool FindOrTryProduceAndApplyForWrite(const KeyType& InKey, TryProduceFunctionType&& InTryProduceFunction, ApplyFunctionType&& InApplyFunction)
	{
		return Write(InKey, [&InKey, &InTryProduceFunction, &InApplyFunction](uint32 Hash, MapType& Map)
		{
			ValueType* Result = Map.FindByHash(Hash, InKey);
			if (Result)
			{
				InApplyFunction(*Result);
				return true;
			}

			ValueType Value;
			if (InTryProduceFunction(Value))
			{
				InApplyFunction(Map.AddByHash(Hash, InKey, MoveTemp(Value)));
				return true;
			}

			return false;
		});
	}

	/**
	 * Remove all value associations for a key.
	 *
	 * @param InKey The key to remove associated values for.
	 * @return The number of values that were associated with the key.
	 */
	int32 Remove(KeyInitType InKey)
	{
		return Write(InKey, [&InKey](uint32 Hash, MapType& Map) { return Map.RemoveByHash(Hash, InKey); });
	}

	/** See Remove() and class documentation section on ByHash() functions */
	int32 RemoveByHash(uint32 InKeyHash, KeyInitType InKey)
	{
		return WriteByHash(InKeyHash, InKey, [&InKey](uint32 Hash, MapType& Map) { return Map.RemoveByHash(Hash, InKey); });
	}

	/**
	 * Removes only the element associated by the key if the predicate returns true.
	 *
	 * @param InKey        The key to remove associated values for.
	 * @param InPredicate  The predicate to call to determine if a value should be removed.
	 * @return The number of values that were removed.
	 */
	template <typename PredicateType>
	int32 RemoveIf(KeyInitType InKey, PredicateType&& InPredicate)
	{
		return Write(InKey,
			[&InKey, &InPredicate](uint32 Hash, MapType& Map)
			{
				FSetElementId ElementId = Map.FindIdByHash(Hash, InKey);
				if (ElementId.IsValidId() && InPredicate(Map.Get(ElementId).Value))
				{
					Map.Remove(ElementId);
					return 1;
				}

				return 0;
			});
	}

	// Inherit the predicate-only RemoveIf / ParallelRemoveIf overloads from the shared base.
	using Super::RemoveIf;
	using Super::ParallelRemoveIf;

	/**
	 * Remove the pair with the specified key and copies the value
	 * that was removed to the ref parameter
	 *
	 * @param InKey The key to search for
	 * @param OutRemovedValue If found, the value that was removed (not modified if the key was not found)
	 * @return whether or not the key was found
	 */
	bool RemoveAndCopyValue(KeyInitType InKey, ValueType& OutRemovedValue)
	{
		return Write(InKey, [&InKey, &OutRemovedValue](uint32 Hash, MapType& Map)
			{
				return Map.RemoveAndCopyValueByHash(Hash, InKey, OutRemovedValue);
			});
	}

	/**
	 * Find a pair with the specified key, removes it from the map, and returns the value part of the pair.
	 *
	 * If no pair was found, an exception is thrown.
	 *
	 * @param InKey The key to search for
	 * @return      The value that was removed
	 */
	ValueType FindAndRemoveChecked(KeyInitType InKey)
	{
		return Write(InKey, [&InKey](uint32 Hash, MapType& Map)
			{
				return Map.FindAndRemoveChecked(InKey);
			}
		);
	}

	/**
	 * Get the unique keys contained within this map.
	 *
	 * @param OutKeys Upon return, contains the set of unique keys in this map.
	 * @return The number of unique keys in the map.
	 */
	template<typename Allocator>
	int32 GetKeys(TArray<KeyType, Allocator>& OutKeys) const
	{
		OutKeys.Reset();
		TSet<KeyType> VisitedKeys;
		Super::ForEach(
			[&OutKeys, &VisitedKeys](const auto& Pair)
			{
				if (!VisitedKeys.Contains(Pair.Key))
				{
					OutKeys.Add(Pair.Key);
					VisitedKeys.Add(Pair.Key);
				}
			}
		);
		return OutKeys.Num();
	}
};

/**
 * A wrapper over a TMap class with additional thread-safety guarantees and contention reduction.
 **/
template <
	int32 BucketCount,
	typename KeyType,
	typename ValueType,
	typename SetAllocator = FDefaultSetAllocator,
	typename KeyFuncs = TDefaultMapHashableKeyFuncs<KeyType, ValueType, false>,
	typename LockingPolicy = FDefaultStripedLockingPolicy
>
class TStripedMap : public TStripedMapBase<BucketCount, TMap<KeyType, ValueType, SetAllocator, KeyFuncs>, KeyType, ValueType, SetAllocator, KeyFuncs, LockingPolicy>
{
public:
	using Super = TStripedMapBase<BucketCount, TMap<KeyType, ValueType, SetAllocator, KeyFuncs>, KeyType, ValueType, SetAllocator, KeyFuncs, LockingPolicy>;
};

/**
 * A wrapper over a TMultiMap class with additional thread-safety guarantees and contention reduction.
 **/
template <
	int32 BucketCount,
	typename KeyType,
	typename ValueType,
	typename SetAllocator = FDefaultSetAllocator,
	typename KeyFuncs = TDefaultMapHashableKeyFuncs<KeyType, ValueType, true>,
	typename LockingPolicy = FDefaultStripedLockingPolicy
>
class TStripedMultiMap : public TStripedMapBase<BucketCount, TMultiMap<KeyType, ValueType, SetAllocator, KeyFuncs>, KeyType, ValueType, SetAllocator, KeyFuncs, LockingPolicy>
{
public:
	using Super = TStripedMapBase<BucketCount, TMultiMap<KeyType, ValueType, SetAllocator, KeyFuncs>, KeyType, ValueType, SetAllocator, KeyFuncs, LockingPolicy>;

	/**
	 * Finds all values associated with the specified key.
	 *
	 * @param Key The key to find associated values for.
	 * @param OutValues Upon return, contains the values associated with the key.
	 * @param bMaintainOrder true if the Values array should be in the same order as the map's pairs.
	 */
	template<typename Allocator>
	void MultiFind(typename Super::KeyInitType InKey, TArray<ValueType, Allocator>& OutValues, bool bMaintainOrder = false) const
	{
		Super::Read(InKey, [&InKey, &OutValues, bMaintainOrder](uint32 Hash, const typename Super::MapType& Map) { Map.MultiFind(InKey, OutValues, bMaintainOrder); });
	}
};
