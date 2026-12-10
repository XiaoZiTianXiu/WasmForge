// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EdGraph/TG_EditorGraphNodeFactory.h"

#include "EdGraph/TG_EdGraphNode.h"
#include "EdGraph/STG_EditorGraphNode.h"

TSharedPtr<SGraphNode> FTG_EditorGraphNodeFactory::CreateNode(UEdGraphNode* InNode) const
{
	if (UTG_EdGraphNode* GraphNode = Cast<UTG_EdGraphNode>(InNode))
	{
		TSharedRef<SGraphNode> VisualNode =
			SNew(STG_EditorGraphNode, GraphNode);

		VisualNode->SlatePrepass();

		return VisualNode;
	}

	return nullptr;
}
