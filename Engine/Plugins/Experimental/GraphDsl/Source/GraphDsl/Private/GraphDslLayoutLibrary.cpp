// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslLayoutLibrary.h"

TArray<FIntPoint> UGraphDslLayoutLibrary::RunLayeredLayout(
	const TArray<FGraphDslLayoutNode>& Nodes,
	const TArray<FGraphDslLayoutEdge>& Edges)
{
	return RunLayeredLayoutNested(Nodes, Edges, TArray<int32>());
}

TArray<FIntPoint> UGraphDslLayoutLibrary::RunLayeredLayoutNested(
	const TArray<FGraphDslLayoutNode>& Nodes,
	const TArray<FGraphDslLayoutEdge>& Edges,
	const TArray<int32>& ClusterParents)
{
	using namespace UE::GraphDsl;

	TArray<FLayeredLayoutNode> NativeNodes;
	NativeNodes.Reserve(Nodes.Num());
	for (const FGraphDslLayoutNode& Node : Nodes)
	{
		FLayeredLayoutNode& Native = NativeNodes.AddDefaulted_GetRef();
		Native.Cluster = FMath::Max(0, Node.Cluster); // the native layout indexes by cluster
		Native.bBoxedCluster = Node.bBoxedCluster;
		Native.bPinned = Node.bPinned;
		Native.Position = Node.Position;
		Native.bLonely = Node.bLonely;
		Native.Size = Node.Size;
	}

	TArray<FLayeredLayoutEdge> NativeEdges;
	NativeEdges.Reserve(Edges.Num());
	for (const FGraphDslLayoutEdge& Edge : Edges)
	{
		FLayeredLayoutEdge& Native = NativeEdges.AddDefaulted_GetRef();
		Native.Src = Edge.Source;
		Native.Dst = Edge.Dest;
		Native.RowWeight = Edge.RowWeight;
		Native.SrcAnchorOffsetY = Edge.SrcAnchorOffsetY;
		Native.DstAnchorOffsetY = Edge.DstAnchorOffsetY;
	}

	TArray<FIntPoint> Positions;
	if (ClusterParents.IsEmpty())
	{
		UE::GraphDsl::RunLayeredLayout(NativeNodes, NativeEdges, Positions);
	}
	else
	{
		UE::GraphDsl::RunLayeredLayout(NativeNodes, NativeEdges, &ClusterParents, Positions);
	}
	return Positions;
}
