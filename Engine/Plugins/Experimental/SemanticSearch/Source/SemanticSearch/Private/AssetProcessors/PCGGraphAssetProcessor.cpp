// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProcessors/PCGGraphAssetProcessor.h"

#include "AssetProcessors/AssetProcessorUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Dom/JsonObject.h"

#include "PCGEdge.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGSettings.h"
#include "PCGSubgraph.h"

namespace UE::SemanticSearch::Private
{

UClass& FPCGGraphProcessor::GetSupportedClass() const
{
	return *UPCGGraph::StaticClass();
}

bool FPCGGraphProcessor::SupportDerivedClasses() const
{
	return false;
}

TSharedPtr<FJsonObject> FPCGGraphProcessor::GetGraphJson(const TSharedRef<const FAssetData>& InAsset) const
{
	const UPCGGraph* Graph = Cast<UPCGGraph>(InAsset->GetAsset());
	if (!Graph)
	{
		return nullptr;
	}

	// Build the captioning payload directly from PCG types — keep the semantic
	// skeleton (Name, NodeType, non-trivial Title, non-empty Comment, edges) and
	// drop layout / identity bookkeeping plus per-node parameter overrides.
	// Metadata-heavy nodes (PCGMetadataMaths, PCGMetadataVector, ...) carry large
	// ParamOverrides bags that dominate the payload and time the captioning
	// request out, so we never emit them.
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("Name"), Graph->GetFName().ToString());
	Json->SetStringField(TEXT("Description"), Graph->Description.ToString());

	TArray<UPCGNode*> GraphNodes = Graph->GetNodes();
	GraphNodes.Add(Graph->GetInputNode());
	GraphNodes.Add(Graph->GetOutputNode());

	TArray<TSharedPtr<FJsonValue>> NodesJson;
	NodesJson.Reserve(GraphNodes.Num());
	for (const UPCGNode* GraphNode : GraphNodes)
	{
		if (!GraphNode || !GraphNode->GetSettings())
		{
			continue;
		}

		const UPCGSettings* Settings = GraphNode->GetSettings();
		FString NodeType;
		if (const UPCGSubgraphSettings* SubgraphSettings = Cast<UPCGSubgraphSettings>(Settings))
		{
			const UPCGGraph* Subgraph = SubgraphSettings->GetSubgraph();
			NodeType = Subgraph
				? FString::Format(TEXT("Subgraph({0})"), {Subgraph->GetFName().ToString()})
				: TEXT("Subgraph");
		}
		else
		{
			NodeType = GraphNode->GetDefaultTitle().ToString();
		}

		const FString Name = GraphNode->GetFName().ToString();
		const FString Title = GraphNode->GetNodeTitle(EPCGNodeTitleType::ListView).ToString();
		const FString Comment = GraphNode->NodeComment;

		TSharedRef<FJsonObject> NodeJson = MakeShared<FJsonObject>();
		NodeJson->SetStringField(TEXT("Name"), Name);
		NodeJson->SetStringField(TEXT("NodeType"), NodeType);
		if (!Title.IsEmpty() && !Title.Equals(Name) && !Title.Equals(NodeType))
		{
			NodeJson->SetStringField(TEXT("Title"), Title);
		}
		if (!Comment.TrimStartAndEnd().IsEmpty())
		{
			NodeJson->SetStringField(TEXT("Comment"), Comment);
		}
		NodesJson.Add(MakeShared<FJsonValueObject>(NodeJson));
	}
	Json->SetArrayField(TEXT("Nodes"), NodesJson);

	const TArray<UPCGEdge*> Edges = Graph->GetAllEdges();
	TArray<TSharedPtr<FJsonValue>> EdgesJson;
	EdgesJson.Reserve(Edges.Num());
	for (const UPCGEdge* Edge : Edges)
	{
		if (!Edge || !Edge->GetInputNode() || !Edge->GetOutputNode())
		{
			continue;
		}
		TSharedRef<FJsonObject> EdgeJson = MakeShared<FJsonObject>();
		EdgeJson->SetStringField(TEXT("SrcNode"), Edge->GetInputNode()->GetFName().ToString());
		EdgeJson->SetStringField(TEXT("SrcPin"), Edge->GetInputPinLabel().ToString());
		EdgeJson->SetStringField(TEXT("DestNode"), Edge->GetOutputNode()->GetFName().ToString());
		EdgeJson->SetStringField(TEXT("DestPin"), Edge->GetOutputPinLabel().ToString());
		EdgesJson.Add(MakeShared<FJsonValueObject>(EdgeJson));
	}
	Json->SetArrayField(TEXT("Edges"), EdgesJson);

	return Json;
}

TSharedPtr<FJsonObject> FPCGGraphProcessor::GetMetadata(const TSharedRef<const FAssetData>& InAsset) const
{
	TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();

	// Title is only meaningful when the author opted into overriding it.
	FString OverrideTitle;
	if (InAsset->GetTagValue(FName(TEXT("bOverrideTitle")), OverrideTitle) && OverrideTitle == TEXT("True"))
	{
		SetMetadata(Metadata, InAsset, FName(TEXT("Title")), TEXTVIEW("Title"));
	}

	SetMetadata(Metadata, InAsset, FName(TEXT("Category")), TEXTVIEW("Category"));
	SetMetadata(Metadata, InAsset, FName(TEXT("bIsTemplate")), TEXTVIEW("Is Template"));
	SetMetadata(Metadata, InAsset, FName(TEXT("GraphUsageContext")), TEXTVIEW("Usage"));

	return Metadata;
}

}
