// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigDependencyGraph/RigDependencyGraphPanelNodeFactory.h"

#include "EdGraph/EdGraphNode.h"
#include "RigDependencyGraph/RigDependencyGraph.h"
#include "RigDependencyGraph/RigDependencyGraphNode.h"
#include "RigDependencyGraph/SRigDependencyGraphNode.h"
#include "SGraphNode.h"
#include "Templates/Casts.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

TSharedPtr<SGraphNode> FRigDependencyGraphPanelNodeFactory::CreateNode(UEdGraphNode* Node) const
{
	if (URigDependencyGraphNode* RigDependencyGraphNode = Cast<URigDependencyGraphNode>(Node))
	{
		TSharedRef<SGraphNode> GraphNode = SNew(SRigDependencyGraphNode, RigDependencyGraphNode);
		GraphNode->SlatePrepass();
		RigDependencyGraphNode->SetDimensions(GraphNode->GetDesiredSize());
		return GraphNode;
	}
	return nullptr;
}
