// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsSignalFlowQueryUtils.h"

#include "Algo/Copy.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Queries/AudioInsightsQueryUtils.h"

namespace UE::Audio::Insights::Queries
{
	bool MatchesSignalFlowFilter(const FAudioInsightsSignalFlowFilter& InFilter, const FAudioInsightsSignalFlowNode& InNode)
	{
		const bool bMatchesNodeType = InFilter.NodeTypes.IsEmpty() || InFilter.NodeTypes.Contains(InNode.NodeType);
		const bool bMatchesEntryId  = InFilter.EntryIds.IsEmpty()  || InFilter.EntryIds.Contains(InNode.EntryId);

		return bMatchesNodeType && bMatchesEntryId && MatchesFilter(InFilter, InNode.AssetPath, InNode.DisplayName);
	}

	FAudioInsightsSignalFlowGraph SelectSignalFlow(const FAudioInsightsSignalFlowFilter& InFilter, TConstArrayView<FAudioInsightsSignalFlowNode> InNodes, TConstArrayView<FAudioInsightsSignalFlowConnection> InConnections)
	{
		TSet<int64> MatchedNodeIds;
		
		for (const FAudioInsightsSignalFlowNode& Node : InNodes)
		{
			if (MatchesSignalFlowFilter(InFilter, Node))
			{
				MatchedNodeIds.Add(Node.NodeId);
			}
		}

		TSet<int64> SelectedNodeIds = MatchedNodeIds;
		TArray<FAudioInsightsSignalFlowConnection> Connections;
		
		for (const FAudioInsightsSignalFlowConnection& Connection : InConnections)
		{
			if (MatchedNodeIds.Contains(Connection.FromNodeId) || MatchedNodeIds.Contains(Connection.ToNodeId))
			{
				SelectedNodeIds.Add(Connection.FromNodeId);
				SelectedNodeIds.Add(Connection.ToNodeId);
				Connections.Add(Connection);
			}
		}

		TArray<FAudioInsightsSignalFlowNode> Nodes;
		Algo::CopyIf(InNodes, Nodes, [&SelectedNodeIds](const FAudioInsightsSignalFlowNode& InNode) { return SelectedNodeIds.Contains(InNode.NodeId); });

		return FAudioInsightsSignalFlowGraph{ .Nodes = MoveTemp(Nodes), .Connections = MoveTemp(Connections) };
	}
} // namespace UE::Audio::Insights::Queries
