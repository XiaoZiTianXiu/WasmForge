// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeConfig.h"

#define UE_API UAFANIMNODE_API

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
namespace UE::UAF
{
	struct FUAFAnimNodeCluster;

	/*
	 * FUAFAnimNodeClusterHandle
	 * 
	 * Encodes a raw cluster pointer and a node index within that cluster.
	 * These are used within anim nodes to refer to the cluster that owns them.
	 */
	class FUAFAnimNodeClusterHandle
	{
	public:
		FUAFAnimNodeClusterHandle();
		FUAFAnimNodeClusterHandle(FUAFAnimNodeCluster* Cluster, uint32 ClusterNodeIndex);

		// Returns whether or not we point to a cluster
		[[nodiscard]] bool IsValid() const;

		// Returns whether or not we point to a cluster and own it
		[[nodiscard]] bool IsOwner() const;

		// Resets the cluster pointer to the empty state
		void Reset();

		// Returns the raw cluster pointer encoded within
		[[nodiscard]] FUAFAnimNodeCluster* GetCluster() const;

		// Returns the cluster node index encoded within
		[[nodiscard]] uint32 GetNodeIndex() const;

	private:
		static constexpr uintptr_t CLUSTER_NODE_INDEX_MASK = 0x0F;
		static constexpr uintptr_t CLUSTER_PTR_MASK = ~CLUSTER_NODE_INDEX_MASK;

		// The cluster pointer and the cluster node index
		uintptr_t ClusterPtrAndNodeIndex = 0;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAnimNodeClusterHandle::FUAFAnimNodeClusterHandle() = default;

	inline FUAFAnimNodeClusterHandle::FUAFAnimNodeClusterHandle(FUAFAnimNodeCluster* Cluster, uint32 ClusterNodeIndex)
		: ClusterPtrAndNodeIndex(reinterpret_cast<uintptr_t>(Cluster) | static_cast<uintptr_t>(ClusterNodeIndex))
	{
		checkf(Cluster != nullptr, TEXT("Cannot create a FUAFAnimNodeClusterHandle with a null cluster."));
		checkf((reinterpret_cast<uintptr_t>(Cluster) & CLUSTER_NODE_INDEX_MASK) == 0, TEXT("Cluster pointer must be aligned to 16 bytes."));
		checkf(ClusterNodeIndex <= CLUSTER_NODE_INDEX_MASK, TEXT("Cluster node index is too large, only 16 nodes are supported per cluster."));
	}

	inline bool FUAFAnimNodeClusterHandle::IsValid() const
	{
		return ClusterPtrAndNodeIndex != 0;
	}

	inline bool FUAFAnimNodeClusterHandle::IsOwner() const
	{
		return IsValid() && GetNodeIndex() == 0;
	}

	inline void FUAFAnimNodeClusterHandle::Reset()
	{
		ClusterPtrAndNodeIndex = 0;
	}

	inline FUAFAnimNodeCluster* FUAFAnimNodeClusterHandle::GetCluster() const
	{
		return reinterpret_cast<FUAFAnimNodeCluster*>(ClusterPtrAndNodeIndex & CLUSTER_PTR_MASK);
	}

	inline uint32 FUAFAnimNodeClusterHandle::GetNodeIndex() const
	{
		return static_cast<uint32>(ClusterPtrAndNodeIndex & CLUSTER_NODE_INDEX_MASK);
	}
}
#endif

#undef UE_API
