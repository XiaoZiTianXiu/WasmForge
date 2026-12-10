// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeConfig.h"

#define UE_API UAFANIMNODE_API

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
namespace UE::UAF
{
	class FUAFAnimNode;
	struct FUAFAnimOp;

	/*
	 * FUAFAnimNodeCluster
	 * 
	 * An traversal acceleration structure used to cache anim node properties and to prefetch ahead.
	 * 
	 * Clusters are updated when topology changes
	 * 
	 * When we traverse a new node without a cluster:
	 *   - If the node topology always updates
	 *     - If we have an existing cluster that isn't final, add the new node to it and mark it as final
	 *     - Otherwise keep it without a cluster
	 *   - Otherwise, if we have an existing cluster that isn't final, add the new node to it
	 *   - Otherwise create a new cluster and add the node
	 * 
	 * When a node changes topology (add/remove/set a child):
	 *   - We remove all nodes with an index higher than our node's within the cluster (our children and siblings are evicted)
	 *   - Once the node update is done, we will ask it for its children (as the last node of the cluster) and
	 *   - we'll attempt to re-add the children to the same cluster
	 *   - Nodes that always update topology will either be the last node of the cluster and thus invalidate nothing
	 *   - or they aren't part of a cluster
	 *   - Nodes that never update topology never remove children
	 * 
	 * Newly relevant nodes need their flag cleared after PostUpdate has been called
	 * To handle this, when a node is newly relevant, it will mark itself as needing PostUpdate called
	 * Once a node has PostUpdated, we refresh the PostUpdate bit set
	 * 
	 * Optimization ideas:
	 *   - We could cache the children to append within the cluster instead of using bit scanning
	 *     This would avoid having to touch nodes that might not need to update (with dirty tracking)
	 *     The issue is that we'll have to put an upper bound, say max 16 children in a cluster and if
	 *     the number is exceeded, then the cluster is full and final which sounds entirely reasonable
	 *     since nodes with a single child won't need it queued since they aren't visited outside a cluster
	 *   - Instead of appending AnimOps into an array, we could append nodes and clusters as there are
	 *     much fewer of them. These would be all the entries we push/pop during traversal, we would
	 *     simply retain them. Then when we need to evaluate AnimOps, we can traverse these entries.
	 *     This would avoid the need to touch the AnimOp pointers during the update traversal as they'd
	 *     be needed only when we evaluate them. If we evaluate them before we update with the ones from
	 *     the previous frame, that would warm up our clusters instead of touching a larger array that
	 *     we'll be discarding.
	 *   - Dirty tracking would be done at the cluster level, with a bloom filter stored here. It will
	 *     likely need to be 256-512 bits (32-64 bytes), maybe more, maybe dynamically sized as the false
	 *     positive rate will depend on how much state is used in total (e.g. how many variables we use)
	 */
	struct alignas(64) FUAFAnimNodeCluster
	{
		UE_NONCOPYABLE(FUAFAnimNodeCluster);	// We disallow copy/move semantics

		FUAFAnimNodeCluster() = default;

		// Releases the specified cluster if our pointer is the owning root node
		UE_API static void ReleaseCluster(FUAFAnimNode& Node);

		// Removes the children of the specified node
		UE_API static void RemoveChildren(FUAFAnimNode& Node);

		// Adds a node to the cluster
		UE_API static void Add(FUAFAnimNodeCluster& Cluster, FUAFAnimNode& Node);

		// Sets the Pre/PostAnimOp for the specified node
		UE_API static void SetPreAnimOp(const FUAFAnimNode& Node, FUAFAnimOp* AnimOp);
		UE_API static void SetPostAnimOp(const FUAFAnimNode& Node, FUAFAnimOp* AnimOp);

	private:
		// We hold a maximum of 16 nodes per cluster to be able to store node indices alongside their cluster pointer
		// @see FUAFAnimNodeClusterPtr
		static constexpr uint8 MAX_NODES_PER_CLUSTER = 16;

		// Indices into the arrays below for Pre/PostAnimOp data
		static constexpr uint32 PRE_ANIM_OP_INDEX = 0;
		static constexpr uint32 POST_ANIM_OP_INDEX = 1;

		// Bit sets that track which nodes need PreUpdate
		// Node indices are 0-based and start at the LSB
		// TODO: Do we need this?
		uint16 HasPreUpdateBitset = 0;

		// Bit sets that track which nodes need PostUpdate
		// Node indices are 0-based and start at the LSB in reverse order
		// e.g. if we have 4 nodes, node 0 is at bit 3
		uint16 HasPostUpdateBitset = 0;

		// Bit set that tracks which nodes have multiple children (2 or more)
		uint16 HasMultipleChildren = 0;

		// Bit sets that track which nodes have Pre/PostAnimOps
		// Node indices are 0-based and start at the LSB
		// PostAnimOps are stored in reverse order
		uint16 HasAnimOpBitset[2] = { 0, 0 };

		// How many nodes are contained within this cluster
		uint8 NumNodes = 0;

		// How many Pre/PostAnimOps we hold
		uint8 NumAnimOps[2] = { 0, 0 };

		// Whether or not new nodes can be added to this cluster even if it isn't full
		bool bIsFinal = false;

		// The anim nodes within the cluster, accessed using the node index
		// Offset is 16 bytes, pointers span cache lines [0, 3] inclusive
		FUAFAnimNode* Nodes[MAX_NODES_PER_CLUSTER];

		// The cached anim ops of each node within the cluster
		// AnimOps are tightly packed and accessed by computing how many parent nodes
		// have an AnimOp present using the bit sets above
		// Note that PostAnimOps are stored in reverse order
		// PreAnimOp base offset is 144, pointers span cache lines [3, 5] inclusive
		// PostAnimOp base offset is 272, pointers span cache lines [5, 7] inclusive
		FUAFAnimOp* AnimOps[2][MAX_NODES_PER_CLUSTER];

		// Total cluster size: 400 bytes

		friend struct FUAFAnimNodeUpdater;
	};
}
#endif

#undef UE_API
