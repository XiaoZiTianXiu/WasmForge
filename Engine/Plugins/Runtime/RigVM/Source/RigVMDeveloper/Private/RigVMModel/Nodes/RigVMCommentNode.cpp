// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMCommentNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMCommentNode)

URigVMCommentNode::URigVMCommentNode()
{
	Size = FVector2D(400.f, 300.f);
	FontSize = 18;
	bBubbleVisible = false;
	bColorBubble = false;
}

FString URigVMCommentNode::GetCommentText() const
{
	return CommentText;
}

int32 URigVMCommentNode::GetCommentFontSize() const
{
	return FontSize;
}

bool URigVMCommentNode::GetCommentBubbleVisible() const
{
	return bBubbleVisible;
}

bool URigVMCommentNode::GetCommentColorBubble() const
{
	return bColorBubble;
}

