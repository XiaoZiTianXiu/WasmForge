// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowSCommentNode.h"

#include "EdGraphNode_Comment.h"
#include "Dataflow/DataflowEdNode.h"
#include "Dataflow/DataflowNodeFactory.h"
#include "Dataflow/DataflowObject.h"
#include "Dataflow/DataflowCore.h"
#include "Logging/LogMacros.h"
#include "Widgets/Layout/SBorder.h"
#include "Settings/EditorStyleSettings.h"
#include "ScopedTransaction.h"
#include "Dataflow/DataflowAssetEditUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowSCommentNode)

#define LOCTEXT_NAMESPACE "SDataflowEdNodeComment"

void SDataflowEdNodeComment::UpdateGraphNode()
{
	// bCommentBubbleVisible and bCommentBubblePinned are editor only, so a cooked package brings them back as their class default (true) instead of the false we saved, 
	// and the template graphs end up drawing the zoom invariant bubble over the comment text in UEFN. 
	// bCommentBubbleVisible_InDetailsPanel does survive the cook so let's drive both from it , the same way UEdGraphNode_Comment::PostEditChangeProperty does
	UEdGraphNode_Comment* const CommentNode = CastChecked<UEdGraphNode_Comment>(GraphNode);
	CommentNode->bCommentBubbleVisible = CommentNode->bCommentBubbleVisible_InDetailsPanel;
	CommentNode->bCommentBubblePinned = CommentNode->bCommentBubbleVisible_InDetailsPanel;

	Super::UpdateGraphNode();
}

//
// Add a menu option to create a graph node.
//
TSharedPtr<FAssetSchemaAction_Dataflow_CreateCommentNode_DataflowEdNode> FAssetSchemaAction_Dataflow_CreateCommentNode_DataflowEdNode::CreateAction(UEdGraph* ParentGraph, const TSharedPtr<SGraphEditor>& GraphEditor)
{
	return MakeShared<FAssetSchemaAction_Dataflow_CreateCommentNode_DataflowEdNode>(GraphEditor);
}

//
//  Created comment node
//
UEdGraphNode* FAssetSchemaAction_Dataflow_CreateCommentNode_DataflowEdNode::PerformAction(class UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	constexpr float MinSizeX = 500.f;
	constexpr float MinSizeY = 250.f;

	// set default bounds 
	FSlateRect Bounds
	{
		Location.X,
		Location.Y,
		Location.X + MinSizeX,
		Location.Y + MinSizeY
	};
	GraphEditor->GetBoundsForSelectedNodes(Bounds, 50.0f);

	return UE::Dataflow::FEditAssetUtils::AddNewComment(ParentGraph, Bounds.GetTopLeft(), Bounds.GetSize());
}

#undef LOCTEXT_NAMESPACE
