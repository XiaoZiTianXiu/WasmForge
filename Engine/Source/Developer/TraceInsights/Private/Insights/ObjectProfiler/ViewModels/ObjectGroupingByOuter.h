// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

// TraceInsightsCore
#include "InsightsCore/Table/ViewModels/BaseTreeNode.h"
#include "InsightsCore/Table/ViewModels/TableTreeNode.h"
#include "InsightsCore/Table/ViewModels/TreeNodeGrouping.h"

namespace UE::Insights::ObjectProfiler
{

class FObjectNode;

class FObjectGroupingByOuter : public FTreeNodeGrouping
{
	INSIGHTS_DECLARE_RTTI(FObjectGroupingByOuter, FTreeNodeGrouping)

public:
	FObjectGroupingByOuter();
	virtual ~FObjectGroupingByOuter() override;

	virtual void GroupNodes(const TArray<FTableTreeNodePtr>& Nodes, FTableTreeNode& ParentGroup, TWeakPtr<FTable> InParentTable, IAsyncOperationProgress& InAsyncOperationProgress) const override;

private:
	TSharedPtr<FObjectNode> AddObject(FObjectNode& ObjNode) const;
	TSharedPtr<FCustomTableTreeNode> CreateObjectGroupNode(FObjectNode& ObjNode) const;

	bool bCreateChildrenSubGroups = false;
	mutable FTableTreeNode* ParentGroupPtr = nullptr;
	mutable TArray<TSharedPtr<FObjectNode>> ObjectNodes;
};

} // namespace UE::Insights::ObjectProfiler
