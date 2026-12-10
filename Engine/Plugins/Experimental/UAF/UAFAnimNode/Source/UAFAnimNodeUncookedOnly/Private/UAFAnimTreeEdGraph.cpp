// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeEdGraph.h"

#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "EdGraphNode_Comment.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeEdGraph)

UUAFAnimTreeEdGraphOutputNode* UUAFAnimTreeEdGraph::FindOutputNode() const
{
	for (UEdGraphNode* Node : Nodes)
	{
		if (UUAFAnimTreeEdGraphOutputNode* OutputNode = Cast<UUAFAnimTreeEdGraphOutputNode>(Node))
		{
			return OutputNode;
		}
	}

	return nullptr;
}

UE::UAF::UUAFAnimTree* UUAFAnimTreeEdGraph::GetAnimTree() const
{
	return GetTypedOuter<UE::UAF::UUAFAnimTree>();
}

void UUAFAnimTreeEdGraph::MarkModifiedForCompile()
{
	bModifiedSinceCompile = true;

	// Setting the flag alone only makes the toolbar badge go stale; the asset also has to be told, or auto compile
	// never fires. Every edit routes through here so the two cannot drift apart.
	if (UUAFAnimTree_EditorData* EditorData = GetTypedOuter<UUAFAnimTree_EditorData>())
	{
		EditorData->NotifyAnimTreeGraphModified();
	}
}

void UUAFAnimTreeEdGraph::GatherNonCommentNodes(TArray<const UEdGraphNode*>& OutNodes) const
{
	OutNodes.Reset();
	for (const UEdGraphNode* Node : Nodes)
	{
		if (Node != nullptr && !Node->IsA<UEdGraphNode_Comment>())
		{
			OutNodes.Add(Node);
		}
	}
}

void UUAFAnimTreeEdGraph::PreEditUndo()
{
	Super::PreEditUndo();

	GatherNonCommentNodes(NonCommentNodesBeforeUndo);
}

void UUAFAnimTreeEdGraph::PostEditUndo()
{
	Super::PostEditUndo();

	// Only an undo that adds or removes nodes other than comments can change the compiled tree here. Changes to the
	// nodes themselves - links included, since pins belong to their node - are marked by the nodes' own undo.
	TArray<const UEdGraphNode*> NonCommentNodes;
	GatherNonCommentNodes(NonCommentNodes);
	if (NonCommentNodes != NonCommentNodesBeforeUndo)
	{
		MarkModifiedForCompile();
	}
	NonCommentNodesBeforeUndo.Reset();

	// An undo that adds or removes nodes leaves the panel showing the pre-undo widget set, so rebuild it. Doing this
	// on the graph rather than on each node means one rebuild per undo however many nodes it restored.
	NotifyGraphChanged();
}
