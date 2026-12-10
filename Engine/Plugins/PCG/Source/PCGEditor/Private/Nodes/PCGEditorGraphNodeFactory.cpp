// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGEditorGraphNodeFactory.h"

#include "SPCGEditorGraphNode.h"
#include "Nodes/PCGEditorGraphNodeBase.h"

TSharedPtr<SGraphNode> FPCGEditorGraphNodeFactory::CreateNode(UEdGraphNode* InNode) const
{
	if (TSharedPtr<SGraphNode> VisualNode = InNode->CreateVisualWidget())
	{
		VisualNode->SlatePrepass();
		return VisualNode;
	}

	return nullptr;
}
