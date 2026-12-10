// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeCluster.h"

#include "UAF/AnimNodeCore/UAFAnimNode.h"

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
namespace UE::UAF
{
	void FUAFAnimNodeCluster::ReleaseCluster(FUAFAnimNode& Node)
	{
		checkf(Node.ClusterHandle.IsOwner(), TEXT("Cannot release a cluster for a node that doesn't own it."));

		FUAFAnimNodeCluster* Cluster = Node.ClusterHandle.GetCluster();

		// Node is the root, free our cluster
		UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Released by root node [0x%p, %s]"), Cluster, &Node, *Node.GetDebugName());

		// Clear the cluster pointer for our evicted nodes
		for (uint32 EvictedNodeIndex = 0; EvictedNodeIndex < Cluster->NumNodes; ++EvictedNodeIndex)
		{
			Cluster->Nodes[EvictedNodeIndex]->ClusterHandle.Reset();
		}

		delete Cluster;
	}

	void FUAFAnimNodeCluster::RemoveChildren(FUAFAnimNode& Node)
	{
		checkf(Node.ClusterHandle.IsValid(), TEXT("Cannot remove children from a node without a cluster."));

		FUAFAnimNodeCluster* Cluster = Node.ClusterHandle.GetCluster();
		const uint32 NodeIndex = Node.ClusterHandle.GetNodeIndex();

		// Truncate every nodes that follows us
		const uint32 OldNumNodes = Cluster->NumNodes;
		const uint32 NewNumNodes = NodeIndex + 1;

		if (NewNumNodes == Cluster->NumNodes)
		{
			// Nothing to truncate
			return;
		}

		UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Truncated by topology change from node [0x%p, %s]"), Cluster, &Node, *Node.GetDebugName());

		// Clear the cluster pointer for our evicted nodes
		for (uint32 EvictedNodeIndex = NewNumNodes; EvictedNodeIndex < OldNumNodes; ++EvictedNodeIndex)
		{
			Cluster->Nodes[EvictedNodeIndex]->ClusterHandle.Reset();
		}

		// A mask for all the nodes we are evicting
		const uint16 EvictionMask = ~(0xFFFF << NewNumNodes);
		const uint32 NumNodesToTruncate = OldNumNodes - NewNumNodes;

		// Truncate node data
		Cluster->HasPreUpdateBitset &= EvictionMask;
		Cluster->HasPostUpdateBitset >>= NumNodesToTruncate;

		Cluster->HasMultipleChildren &= EvictionMask;

		Cluster->HasAnimOpBitset[PRE_ANIM_OP_INDEX] &= EvictionMask;
		Cluster->NumAnimOps[PRE_ANIM_OP_INDEX] = FMath::CountBits(Cluster->HasAnimOpBitset[PRE_ANIM_OP_INDEX]);

		Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] >>= NumNodesToTruncate;
		Cluster->NumAnimOps[POST_ANIM_OP_INDEX] = FMath::CountBits(Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX]);

		Cluster->NumNodes = NewNumNodes;

		// If the cluster was final, we reset it
		Cluster->bIsFinal = false;
	}

	void FUAFAnimNodeCluster::Add(FUAFAnimNodeCluster& Cluster, FUAFAnimNode& Node)
	{
		checkf(!Node.ClusterHandle.IsValid(), TEXT("Node already belongs to a cluster."));
		checkf(!Cluster.bIsFinal, TEXT("Cannot add a node to a cluster marked as final."));

		UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Adding node [0x%p, %s]"), &Cluster, &Node, *Node.GetDebugName());

		const uint32 NodeIndex = Cluster.NumNodes++;
		const uint16 NodeBit = 1 << NodeIndex;

		Cluster.Nodes[NodeIndex] = &Node;

		Cluster.HasPreUpdateBitset |= static_cast<uint16>(Node.bHasPreUpdate) << NodeIndex;

		// Because we call PostUpdate in the opposite order from PreUpdate, our bit set is reversed
		Cluster.HasPostUpdateBitset <<= 1;
		Cluster.HasPostUpdateBitset |= static_cast<uint16>(Node.bHasPostUpdate);

		if (FUAFAnimOp* AnimOp = Node.GetPreAnimOp())
		{
			Cluster.HasAnimOpBitset[PRE_ANIM_OP_INDEX] |= NodeBit;
			Cluster.AnimOps[PRE_ANIM_OP_INDEX][Cluster.NumAnimOps[PRE_ANIM_OP_INDEX]] = AnimOp;
			Cluster.NumAnimOps[PRE_ANIM_OP_INDEX]++;
		}

		uint16 HasPostAnimOpBitset = Cluster.HasAnimOpBitset[POST_ANIM_OP_INDEX] << 1;
		if (FUAFAnimOp* AnimOp = Node.GetPostAnimOp()) [[likely]]
		{
			HasPostAnimOpBitset |= 1;
			Cluster.AnimOps[POST_ANIM_OP_INDEX][MAX_NODES_PER_CLUSTER - 1 - Cluster.NumAnimOps[POST_ANIM_OP_INDEX]] = AnimOp;
			Cluster.NumAnimOps[POST_ANIM_OP_INDEX]++;
		}
		Cluster.HasAnimOpBitset[POST_ANIM_OP_INDEX] = HasPostAnimOpBitset;

		Cluster.HasMultipleChildren |= static_cast<uint16>(Node.GetNumChildren() >= 2) << NodeIndex;

		// If the topology of the node always changes, mark the cluster as final to prevent other
		// nodes from being added to it
		Cluster.bIsFinal = NodeIndex == (MAX_NODES_PER_CLUSTER - 1) || Node.TopologyChangeRate == EUAFAnimNodeChangeRate::Always;

		Node.ClusterHandle = FUAFAnimNodeClusterHandle(&Cluster, NodeIndex);
	}

	void FUAFAnimNodeCluster::SetPreAnimOp(const FUAFAnimNode& Node, FUAFAnimOp* AnimOp)
	{
		checkf(Node.ClusterHandle.IsValid(), TEXT("Cannot set Pre-AnimOp from a node without a cluster."));
		checkf(false, TEXT("TODO: Need to validate this code path"));

		FUAFAnimNodeCluster* Cluster = Node.ClusterHandle.GetCluster();
		const uint32 NodeIndex = Node.ClusterHandle.GetNodeIndex();

		UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Setting PreAnimOp [0x%p] for node [0x%p, %s]"), Cluster, AnimOp, &Node, *Node.GetDebugName());

		const uint16 NodeBit = 1 << NodeIndex;
		if (Cluster->HasAnimOpBitset[PRE_ANIM_OP_INDEX] & NodeBit)
		{
			// We already had a PreAnimOp
			// Mask out our node and those above it
			const uint32 Mask = (0xFFFF >> (NodeIndex + 1)) << (NodeIndex + 1);
			const uint32 AnimOpIndex = FMath::CountBits(Mask & Cluster->HasAnimOpBitset[PRE_ANIM_OP_INDEX]);

			if (AnimOp != nullptr)
			{
				// Replace it with the new entry
				Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex] = AnimOp;
			}
			else
			{
				// Remove the old entry
				const uint32 NumToMove = Cluster->NumAnimOps[PRE_ANIM_OP_INDEX] - AnimOpIndex;
				FMemory::Memmove(&Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex], &Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex + 1], sizeof(FUAFAnimOp*) * NumToMove);

				Cluster->NumAnimOps[PRE_ANIM_OP_INDEX]--;
			}
		}
		else
		{
			// We didn't have a PreAnimOp
			if (AnimOp != nullptr)
			{
				// Add the new entry
				// Mask out our node and those above it
				const uint32 Mask = (0xFFFF >> (NodeIndex + 1)) << (NodeIndex + 1);
				const uint32 AnimOpIndex = FMath::CountBits(Mask & Cluster->HasAnimOpBitset[PRE_ANIM_OP_INDEX]);

				const uint32 NumToMove = Cluster->NumAnimOps[PRE_ANIM_OP_INDEX] - AnimOpIndex;
				FMemory::Memmove(&Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex + 1], &Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex], sizeof(FUAFAnimOp*) * NumToMove);

				Cluster->AnimOps[PRE_ANIM_OP_INDEX][AnimOpIndex] = AnimOp;
				Cluster->NumAnimOps[PRE_ANIM_OP_INDEX]++;
			}
			else
			{
				// No new entry to add, do nothing
			}
		}
	}

	void FUAFAnimNodeCluster::SetPostAnimOp(const FUAFAnimNode& Node, FUAFAnimOp* AnimOp)
	{
		checkf(Node.ClusterHandle.IsValid(), TEXT("Cannot set Post-AnimOp from a node without a cluster."));

		FUAFAnimNodeCluster* Cluster = Node.ClusterHandle.GetCluster();
		const uint32 NodeIndex = Node.ClusterHandle.GetNodeIndex();

		UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Setting PostAnimOp [0x%p] for node [0x%p, %s]"), Cluster, AnimOp, &Node, *Node.GetDebugName());

		// PostAnimOp bitset is reversed
		const uint16 NodeBit = 1 << (Cluster->NumNodes - NodeIndex - 1);
		if (Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] & NodeBit)
		{
			// We already had a PostAnimOp

			// Example:
			// Bit set: b000,10101, we have 5 nodes (max 8) and 3 AnimOps
			// Array: [0, 0, 0, 0, 0, C, B, A]
			// 
			// Node index 2 has an AnimOp (middle bit)
			// 
			// We have 1 AnimOp preceding it
			// The index in our array is (max - num preceding - 1) = (8 - 1 - 1) = 6 (B)
			// To remove it, we memmove:
			//   * From: 5 = (max - num) = (8 - 3)
			//   * To: 6 = (from + 1)
			//   * Num: 1 = (num - num preceding - 1) = (3 - 1 - 1)

			// Truncate our children by shifting them out
			const uint32 NumPrecedingAnimOps = FMath::CountBits(Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] >> (Cluster->NumNodes - NodeIndex));
			const uint32 AnimOpIndex = MAX_NODES_PER_CLUSTER - NumPrecedingAnimOps - 1;

			if (AnimOp != nullptr)
			{
				// Replace it with the new entry
				Cluster->AnimOps[POST_ANIM_OP_INDEX][AnimOpIndex] = AnimOp;
			}
			else
			{
				// Remove the old entry
				const uint32 NumAnimOps = Cluster->NumAnimOps[POST_ANIM_OP_INDEX];

				FUAFAnimOp** Src = &Cluster->AnimOps[POST_ANIM_OP_INDEX][MAX_NODES_PER_CLUSTER - NumAnimOps];
				FUAFAnimOp** Dst = Src + 1;
				const uint32 NumToMove = NumAnimOps - NumPrecedingAnimOps - 1;

				FMemory::Memmove(Dst, Src, sizeof(FUAFAnimOp*) * NumToMove);

				Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] &= ~NodeBit;
				Cluster->NumAnimOps[POST_ANIM_OP_INDEX] = NumAnimOps - 1;
			}
		}
		else
		{
			// We didn't have a PostAnimOp
			if (AnimOp != nullptr)
			{
				// Add the new entry

				// Example:
				// Bit set: b000,10001, we have 5 nodes (max 8) and 2 AnimOps
				// Array: [0, 0, 0, 0, 0, 0, B, A]
				// 
				// Node index 2 has an AnimOp (middle bit)
				// 
				// We have 1 AnimOp preceding it
				// The index in our array is (max - num preceding - 1) = (8 - 1 - 1) = 6 (B)
				// To add it, we memmove:
				//   * From: 6 = (max - num) = (8 - 2)
				//   * To: 5 = (from - 1)
				//   * Num: 1 = (num - num preceding) = (2 - 1)

				// Truncate our children by shifting them out
				const uint32 NumPrecedingAnimOps = FMath::CountBits(Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] >> (Cluster->NumNodes - NodeIndex));
				const uint32 AnimOpIndex = MAX_NODES_PER_CLUSTER - NumPrecedingAnimOps - 1;

				const uint32 NumAnimOps = Cluster->NumAnimOps[POST_ANIM_OP_INDEX];

				FUAFAnimOp** Src = &Cluster->AnimOps[POST_ANIM_OP_INDEX][MAX_NODES_PER_CLUSTER - NumAnimOps];
				FUAFAnimOp** Dst = Src - 1;
				const uint32 NumToMove = NumAnimOps - NumPrecedingAnimOps;

				FMemory::Memmove(Dst, Src, sizeof(FUAFAnimOp*) * NumToMove);

				Cluster->AnimOps[POST_ANIM_OP_INDEX][AnimOpIndex] = AnimOp;
				Cluster->HasAnimOpBitset[POST_ANIM_OP_INDEX] |= NodeBit;
				Cluster->NumAnimOps[POST_ANIM_OP_INDEX] = NumAnimOps + 1;
			}
			else
			{
				// No new entry to add, do nothing
			}
		}
	}
}
#endif
