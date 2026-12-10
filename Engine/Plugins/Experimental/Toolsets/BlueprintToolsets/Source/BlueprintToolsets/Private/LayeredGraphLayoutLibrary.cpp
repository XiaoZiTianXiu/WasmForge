// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of GraphDslLayoutLibrary.cpp from the GraphDsl plugin.
// Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#include "LayeredGraphLayoutLibrary.h"

// BEGIN DIV-no-script-exposure - renamed from the U prefix: with the reflection gone this is a
// plain class, not a UObject.
TArray<FIntPoint> FEditorToolsetLayoutLibrary::RunLayeredLayout(
// END DIV-no-script-exposure
	const TArray<FEditorToolsetLayoutNode>& Nodes,
	const TArray<FEditorToolsetLayoutEdge>& Edges)
{
	return RunLayeredLayoutNested(Nodes, Edges, TArray<int32>());
}

// BEGIN DIV-no-script-exposure - renamed from the U prefix: with the reflection gone this is a
// plain class, not a UObject.
TArray<FIntPoint> FEditorToolsetLayoutLibrary::RunLayeredLayoutNested(
// END DIV-no-script-exposure
	const TArray<FEditorToolsetLayoutNode>& Nodes,
	const TArray<FEditorToolsetLayoutEdge>& Edges,
	const TArray<int32>& ClusterParents)
{
	using namespace UE::EditorToolset;

	TArray<FLayeredLayoutNode> NativeNodes;
	NativeNodes.Reserve(Nodes.Num());
	for (const FEditorToolsetLayoutNode& Node : Nodes)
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
	for (const FEditorToolsetLayoutEdge& Edge : Edges)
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
		UE::EditorToolset::RunLayeredLayout(NativeNodes, NativeEdges, Positions);
	}
	else
	{
		UE::EditorToolset::RunLayeredLayout(NativeNodes, NativeEdges, &ClusterParents, Positions);
	}
	return Positions;
}
