// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScribbleEdGraphPanelNodeFactory.h"

#include "EdGraph/EdGraphNode.h"
#include "ScribbleEdGraphNode.h"
#include "SScribbleGraphNode.h"
#include "SGraphNode.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

TSharedPtr<SGraphNode> FScribbleEdGraphPanelNodeFactory::CreateNode(UEdGraphNode* Node) const
{
	if (UScribbleEdGraphNode* ScribbleEdGraphNode = Cast<UScribbleEdGraphNode>(Node))
	{
		TSharedRef<SGraphNode> GraphNode = SNew(SScribbleGraphNode, ScribbleEdGraphNode);
		//GraphNode->SlatePrepass();
		//ScribbleEdGraphNode->SetDimensions(GraphNode->GetDesiredSize());
		return GraphNode;
	}
	return nullptr;
}
