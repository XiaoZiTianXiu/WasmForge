// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/PCGGraphComment.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGGraphComment)

#if WITH_EDITOR
void FPCGGraphCommentNodeData::InitializeFromCommentNode(const UEdGraphNode_Comment& CommentNode)
{
	NodePosX = CommentNode.NodePosX;
	NodePosY = CommentNode.NodePosY;
	NodeWidth = CommentNode.NodeWidth;
	NodeHeight = CommentNode.NodeHeight;
	NodeComment = CommentNode.NodeComment;
	CommentColor = CommentNode.CommentColor;
	FontSize = CommentNode.FontSize;
	bCommentBubbleVisible_InDetailsPanel = CommentNode.bCommentBubbleVisible_InDetailsPanel;
	bColorCommentBubble = CommentNode.bColorCommentBubble;
	MoveMode = static_cast<uint8>(CommentNode.MoveMode);
	NodeDetails = CommentNode.NodeDetails;
	CommentDepth = CommentNode.CommentDepth;
	GUID = CommentNode.NodeGuid;
	bCommentBubblePinned = CommentNode.bCommentBubblePinned;
	bCommentBubbleVisible = CommentNode.bCommentBubbleVisible;
}
#endif // WITH_EDITOR
