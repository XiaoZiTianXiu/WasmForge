// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeConfig.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	enum class EUAFAnimNodeSearchMode : uint8;
	class FUAFAnimGraphUpdateContext;
	class FUAFAnimNode;
	struct FUAFAnimOp;

	/**
	 * FUAFAnimNodeInterfaceCache
	 *
	 * A compact cache for anim node interface queries.
	 * This cache is probabilistic for performance reasons. It tracks each non-modifier node visited
	 * during a traversal query within a Bloom Filter. When the graph topology changes, we then check
	 * if individual caches need to be invalidated.
	 */
	class FUAFAnimNodeInterfaceCache
	{
	public:
		UE_NONCOPYABLE(FUAFAnimNodeInterfaceCache);	// We disallow copy/move semantics

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		// Generates a fingerprint from an anim node
		static uint64 MakeFingerprint(const FUAFAnimNode& AnimNode);

		// Returns whether or not the specified node was traversed during the cached interface query
		// This is a probabilistic result which can yield false positives but not false negatives
		bool MaybeContains(const FUAFAnimNode& AnimNode) const;

		// Returns whether or not the specified node fingerprint was traversed during the cached interface query
		// This is a probabilistic result which can yield false positives but not false negatives
		bool MaybeContainsFingerprint(uint64 AnimNodeFingerprint) const;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		bool Contains(const FUAFAnimNode& AnimNode) const;
#endif

		// Resets the cached interface
		void Reset();
#endif

	protected:
		FUAFAnimNodeInterfaceCache() = default;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		bool IsCached(const FUAFAnimNode& TargetNode) const;

		// The anim node that was last queried for an interface
		// TODO: Cache the search mode in the LSB to detect when it changes or should it be encoded
		// within the template argument for TUAFAnimNodeInterfaceCache?
		// TODO: Could be the hash of our target node to save space
		FUAFAnimNode* TargetNode = nullptr;

		// A Bloom Filter built with the nodes traversed during the interface query
		// It uses 64 bits and 3 hash functions
		uint64 TraversalPathBloomFilter = 0;

		// Our cached interface pointer
		void* InterfacePtr = nullptr;

		// Pointer to next cached interface registered on an anim node
		FUAFAnimNodeInterfaceCache* NextCachedInterface = nullptr;

		// Whether or not we are registered with an anim node
		// TODO: Merge with NextCachedInterface in LSB
		bool bIsRegistered = false;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		// The list of anim nodes we traversed during our query
		TArray<const FUAFAnimNode*> TraversedNodes;

		// The interface id we cached
		FUAFAnimNodeInterfaceId InterfaceId;

		// The interface search mode we used when we cached our value
		EUAFAnimNodeSearchMode SearchMode;

		friend FUAFAnimGraphUpdateContext;
#endif

		friend UE_API TArray<FUAFAnimOp*> UpdateGraph(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
		friend FUAFAnimNode;
#endif
	};

	/**
	 * TUAFAnimNodeInterfaceCache
	 *
	 * A typed interface cache.
	 */
	template<class AnimNodeInterfaceType>
	class TUAFAnimNodeInterfaceCache : public FUAFAnimNodeInterfaceCache
	{
	public:
		TUAFAnimNodeInterfaceCache() = default;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	inline uint64 FUAFAnimNodeInterfaceCache::MakeFingerprint(const FUAFAnimNode& AnimNode)
	{
		const uint32 AnimNodeHash = GetTypeHash(&AnimNode);

		// TODO: We could improve our fingerprint by testing how many bits are set
		// We currently use 3 hashes to set 3 bits, but these can alias (1 in 64 chances for each)
		// If they do, our fingerprint will be much smaller than the others (33-66% smaller) which
		// can more easily lead to false positives and aliasing of fingerprints
		// To avoid this, we can lean on the fact that we have extra bits left in our hash as we
		// only use the first 18 (6 bits per hash), leaving 2x6 more. If after merging our first 3
		// hashes we only have 1 or 2 bits set, we could mix in another group of 6 bits.
		// We could repeat the operation once more as needed. This can be determined cheaply with
		// a popcount instruction. Because the hash is deterministic, our decision process would
		// also be deterministic leading to a deterministic fingerprint.

		// We use 3 hash functions in our filter to reduce the false positive rate
		return
			(1ULL << (AnimNodeHash & 63)) |
			(1ULL << ((AnimNodeHash >> 6) & 63)) |
			(1ULL << ((AnimNodeHash >> 12) & 63));
	}

	inline bool FUAFAnimNodeInterfaceCache::MaybeContains(const FUAFAnimNode& AnimNode) const
	{
		const uint64 Fingerprint = MakeFingerprint(AnimNode);
		return MaybeContainsFingerprint(Fingerprint);
	}

	inline bool FUAFAnimNodeInterfaceCache::MaybeContainsFingerprint(uint64 AnimNodeFingerprint) const
	{
		// Our Bloom Filter contains the node IF its fingerprint is fully present
		// Note that this is probabilistic and that it could lead to false positive results
		return (TraversalPathBloomFilter & AnimNodeFingerprint) == AnimNodeFingerprint;
	}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
	inline bool FUAFAnimNodeInterfaceCache::Contains(const FUAFAnimNode& AnimNode) const
	{
		return TraversedNodes.Find(&AnimNode) != INDEX_NONE;
	}
#endif

	inline void FUAFAnimNodeInterfaceCache::Reset()
	{
		TargetNode = nullptr;
		TraversalPathBloomFilter = 0;
		InterfacePtr = nullptr;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		TraversedNodes.Reset();
		InterfaceId = FUAFAnimNodeInterfaceId();
#endif
	}

	inline bool FUAFAnimNodeInterfaceCache::IsCached(const FUAFAnimNode& InTargetNode) const
	{
		// The target node almost never changes and so for that reason we collapse the comparison into a single combined check
		// This minimizes the number of branches
		return (TargetNode == &InTargetNode) & (TraversalPathBloomFilter != 0);	// -V792
	}
#endif
}

#undef UE_API
