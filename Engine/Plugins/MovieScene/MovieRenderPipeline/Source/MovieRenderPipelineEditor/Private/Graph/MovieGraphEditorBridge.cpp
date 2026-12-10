// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphEditorBridge.h"

#include "AssetToolsModule.h"
#include "EdGraphNode_Comment.h"
#include "Graph/MovieEdGraph.h"
#include "IAssetTools.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "MovieGraphEditorBridge"

namespace UE::MovieGraph::Private::EditorBridge
{
	UEdGraphNode_Comment* FindCommentNode(const UMovieGraphConfig* InGraph, const FGuid& InCommentBoxId)
	{
		if (!InGraph->PipelineEdGraph)
		{
			return nullptr;
		}

		for (const TObjectPtr<UEdGraphNode>& Node : InGraph->PipelineEdGraph->Nodes)
		{
			UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node);
			if (CommentNode && CommentNode->NodeGuid == InCommentBoxId)
			{
				return CommentNode;
			}
		}

		return nullptr;
	}

	FMovieGraphCommentBox MakeCommentBox(const UEdGraphNode_Comment* InCommentNode)
	{
		FMovieGraphCommentBox CommentBox;
		CommentBox.Id = InCommentNode->NodeGuid;
		CommentBox.Text = InCommentNode->NodeComment;
		CommentBox.Position = FVector2D(InCommentNode->NodePosX, InCommentNode->NodePosY);
		CommentBox.Size = FVector2D(InCommentNode->NodeWidth, InCommentNode->NodeHeight);
		CommentBox.Color = InCommentNode->CommentColor;
		CommentBox.FontSize = InCommentNode->FontSize;
		return CommentBox;
	}

	void ApplyCommentBox(const FMovieGraphCommentBox& InCommentBox, UEdGraphNode_Comment* InCommentNode)
	{
		InCommentNode->Modify();
		InCommentNode->NodeComment = InCommentBox.Text;
		InCommentNode->NodePosX = FMath::RoundToInt32(InCommentBox.Position.X);
		InCommentNode->NodePosY = FMath::RoundToInt32(InCommentBox.Position.Y);
		InCommentNode->NodeWidth = FMath::RoundToInt32(InCommentBox.Size.X);
		InCommentNode->NodeHeight = FMath::RoundToInt32(InCommentBox.Size.Y);
		InCommentNode->CommentColor = InCommentBox.Color;
		InCommentNode->FontSize = InCommentBox.FontSize;
	}
}

TArray<FMovieGraphCommentBox> FMovieGraphEditorBridge::GetCommentBoxes(const UMovieGraphConfig* InGraph) const
{
	TArray<FMovieGraphCommentBox> CommentBoxes;

	// Don't create the editor graph just to read from it; a graph without one has no comment boxes
	if (!InGraph->PipelineEdGraph)
	{
		return CommentBoxes;
	}

	for (const TObjectPtr<UEdGraphNode>& Node : InGraph->PipelineEdGraph->Nodes)
	{
		if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node))
		{
			CommentBoxes.Add(UE::MovieGraph::Private::EditorBridge::MakeCommentBox(CommentNode));
		}
	}

	return CommentBoxes;
}

FMovieGraphCommentBox FMovieGraphEditorBridge::AddCommentBox(UMovieGraphConfig* InGraph, const FMovieGraphCommentBox& InCommentBox)
{
	const FScopedTransaction Transaction(LOCTEXT("AddCommentBox", "Add Comment Box"));

	UMoviePipelineEdGraph* EdGraph = UMoviePipelineEdGraph::GetOrCreateEditorGraph(InGraph);
	const FVector2f Location(InCommentBox.Position);
	UEdGraphNode_Comment* CommentNode = EdGraph->AddCommentNode(NewObject<UEdGraphNode_Comment>(), Location);

	// Applied after spawning so the requested position isn't snapped to the grid, matching UpdateCommentBox()
	UE::MovieGraph::Private::EditorBridge::ApplyCommentBox(InCommentBox, CommentNode);
	EdGraph->NotifyGraphChanged();

	return UE::MovieGraph::Private::EditorBridge::MakeCommentBox(CommentNode);
}

bool FMovieGraphEditorBridge::UpdateCommentBox(UMovieGraphConfig* InGraph, const FMovieGraphCommentBox& InCommentBox)
{
	UEdGraphNode_Comment* CommentNode = UE::MovieGraph::Private::EditorBridge::FindCommentNode(InGraph, InCommentBox.Id);
	if (!CommentNode)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("UpdateCommentBox", "Update Comment Box"));
	UE::MovieGraph::Private::EditorBridge::ApplyCommentBox(InCommentBox, CommentNode);

	// Rebuilds the node widgets, which cache the comment's size, if the graph is open in the editor
	InGraph->PipelineEdGraph->NotifyGraphChanged();

	return true;
}

bool FMovieGraphEditorBridge::RemoveCommentBox(UMovieGraphConfig* InGraph, const FGuid& InCommentBoxId)
{
	UEdGraphNode_Comment* CommentNode = UE::MovieGraph::Private::EditorBridge::FindCommentNode(InGraph, InCommentBoxId);
	if (!CommentNode)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveCommentBox", "Remove Comment Box"));
	InGraph->PipelineEdGraph->RemoveNode(CommentNode);

	return true;
}

bool FMovieGraphEditorBridge::IsGraphWritable(const UMovieGraphConfig* InGraph) const
{
	const FAssetToolsModule& AssetToolsModule = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools");
	return AssetToolsModule.Get().AllPassWritableFolderFilter({ InGraph->GetPackage()->GetName() });
}

#undef LOCTEXT_NAMESPACE
