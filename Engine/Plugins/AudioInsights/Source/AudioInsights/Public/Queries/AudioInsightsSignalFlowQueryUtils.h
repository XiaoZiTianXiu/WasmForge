// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Queries/AudioInsightsQueryTypes.h"

#define UE_API AUDIOINSIGHTS_API

// Signal flow query logic over plain data, shared by FSignalFlowTraceProvider and the tests.
namespace UE::Audio::Insights::Queries
{
	// Entry ids are only unique per node type, so the type goes in the upper 32 bits.
	inline int64 MakeSignalFlowNodeId(const EAudioInsightsSignalFlowNodeType InNodeType, const uint32 InEntryId)
	{
		return (static_cast<int64>(InNodeType) << 32) | static_cast<int64>(InEntryId);
	}

	// Applies the signal flow filter on top of MatchesFilter: NodeTypes must list the node's type, EntryIds is an exact match.
	UE_API bool MatchesSignalFlowFilter(const FAudioInsightsSignalFlowFilter& InFilter, const FAudioInsightsSignalFlowNode& InNode);

	// Keeps the nodes InFilter matches, every node directly connected to one, and the connections that touch a matched node. Nodes keep their
	// order. Every connection end must be one of InNodes.
	UE_API FAudioInsightsSignalFlowGraph SelectSignalFlow(const FAudioInsightsSignalFlowFilter& InFilter, TConstArrayView<FAudioInsightsSignalFlowNode> InNodes, TConstArrayView<FAudioInsightsSignalFlowConnection> InConnections);
} // namespace UE::Audio::Insights::Queries

#undef UE_API
