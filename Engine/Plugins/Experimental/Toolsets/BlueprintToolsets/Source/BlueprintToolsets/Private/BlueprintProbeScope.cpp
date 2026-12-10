// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintProbeScope.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/Package.h"

namespace UE::BlueprintToolsets
{
	FBlueprintProbeScope::FBlueprintProbeScope(UBlueprint& InBlueprint)
		: Blueprint(InBlueprint)
		, StatusBefore(InBlueprint.Status)
	{
		const UPackage* Package = Blueprint.GetOutermost();
		bWasDirty = Package && Package->IsDirty();

		TArray<UEdGraph*> Graphs;
		Blueprint.GetAllGraphs(Graphs);
		for (const UEdGraph* Graph : Graphs)
		{
			GraphsBefore.Add(Graph);
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				NodesBefore.Add(Node);
				if (Node != nullptr)
				{
					PositionsBefore.Emplace(Node, FIntPoint(Node->NodePosX, Node->NodePosY));
				}
			}
		}
	}

	FBlueprintProbeScope::~FBlueprintProbeScope()
	{
		TArray<UEdGraph*> Graphs;
		Blueprint.GetAllGraphs(Graphs);
		for (UEdGraph* Graph : Graphs)
		{
			if (!GraphsBefore.Contains(Graph))
			{
				continue;
			}
			// Copied because removal mutates the graph's node array.
			for (UEdGraphNode* Node : TArray<UEdGraphNode*>(Graph->Nodes))
			{
				if (Node != nullptr && !NodesBefore.Contains(Node))
				{
					FBlueprintEditorUtils::RemoveNode(&Blueprint, Node, /*bDontRecompile*/ true);
				}
			}
		}
		// Removing a node can take its bound graph with it, so ask again which graphs are left.
		Graphs.Reset();
		Blueprint.GetAllGraphs(Graphs);
		for (UEdGraph* Graph : Graphs)
		{
			if (!GraphsBefore.Contains(Graph))
			{
				FBlueprintEditorUtils::RemoveGraph(&Blueprint, Graph);
			}
		}

		// Creating an entry the Blueprint already has returns that node and places it at the probe position.
		for (const TPair<TWeakObjectPtr<UEdGraphNode>, FIntPoint>& Before : PositionsBefore)
		{
			if (UEdGraphNode* Node = Before.Key.Get())
			{
				Node->NodePosX = Before.Value.X;
				Node->NodePosY = Before.Value.Y;
			}
		}

		Blueprint.Status = StatusBefore;
		if (UPackage* Package = Blueprint.GetOutermost())
		{
			Package->SetDirtyFlag(bWasDirty);
		}
	}
}
