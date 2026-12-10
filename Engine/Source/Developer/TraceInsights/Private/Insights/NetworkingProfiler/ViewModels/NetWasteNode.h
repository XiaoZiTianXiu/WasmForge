// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// TraceServices
#include "TraceServices/Model/NetProfiler.h"

// TraceInsightsCore
#include "InsightsCore/Table/ViewModels/BaseTreeNode.h"

namespace UE::Insights::NetworkingProfiler
{

class FNetWasteNode;
typedef TSharedPtr<class FNetWasteNode> FNetWasteNodePtr;

class FNetWasteNode : public FBaseTreeNode
{
	INSIGHTS_DECLARE_RTTI(FNetWasteNode, FBaseTreeNode)

public:
	using FNetProfilerAggregatedTypeStats = TraceServices::FNetProfilerAggregatedTypeStats;
	using FNetProfilerNameIndexType = TraceServices::FNetProfilerNameIndexType;

	FNetWasteNode(FNetProfilerNameIndexType InTypeNameIndex, const FText& InDisplayName, const FNetProfilerAggregatedTypeStats& InStats)
		: FBaseTreeNode(false)
		, DisplayName(InDisplayName)
		, AggregatedStats(InStats)
	{
		AggregatedStats.TypeNameIndex = InTypeNameIndex;
	}

	virtual const FText GetDisplayName() const override
	{
		return DisplayName;
	}

	FNetProfilerNameIndexType GetTypeNameIndex() const { return AggregatedStats.TypeNameIndex; }
	const FNetProfilerAggregatedTypeStats& GetAggregatedStats() const { return AggregatedStats; }

	FText GetTextForPollCount() const;
	FText GetTextForPollWasteCount() const;
	FText GetTextForPollWastePct() const;
	FText GetTextForWriteCount() const;
	FText GetTextForWriteWasteCount() const;
	FText GetTextForSendWastePct() const;
	FText GetTextForWriteBytes() const;
	FText GetTextForWriteWasteBytes() const;
	FText GetTextForBandwidthWastePct() const;

private:
	FText DisplayName;
	FNetProfilerAggregatedTypeStats AggregatedStats;
};

} // namespace UE::Insights::NetworkingProfiler
