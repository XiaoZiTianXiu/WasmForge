// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslGraphUtil.h"

#include "AnimBlueprintDslShared.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/Package.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	namespace
	{
		constexpr int32 ColumnSpacing = 320;
		constexpr int32 RowSpacing = 130;
	}

	void DestroyGraphNode(UEdGraphNode* Node)
	{
		if (UAnimBlueprint* Blueprint = OwningAnimBlueprint(Node))
		{
			FBlueprintEditorUtils::RemoveNode(Blueprint, Node, /*bDontRecompile*/ true);
		}
		else
		{
			Node->BreakAllNodeLinks();
		}
		// The object lingers until garbage collection; moving it out frees its name for a rebuilt node.
		// The rename is recorded in the transaction, so an undo puts the node back under its graph.
		Node->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
	}

	void LayoutNewNodesLeftOf(UEdGraph* Graph, const TArray<UEdGraphNode*>& NewNodes, const UEdGraphNode* Anchor)
	{
		TMap<const UEdGraphNode*, int32> Depths;
		Depths.Add(Anchor, 0);
		TFunction<int32(const UEdGraphNode*)> DepthOf;
		DepthOf = [&Depths, &DepthOf](const UEdGraphNode* Node) -> int32
		{
			if (const int32* Known = Depths.Find(Node))
			{
				return *Known;
			}
			// Provisional entry guards against a cycle in malformed input.
			Depths.Add(Node, 1);
			int32 Depth = 1;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction != EGPD_Output)
				{
					continue;
				}
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					Depth = FMath::Max(Depth, DepthOf(Linked->GetOwningNode()) + 1);
				}
			}
			Depths.Add(Node, Depth);
			return Depth;
		};

		TMap<int32, int32> RowsPerDepth;
		for (UEdGraphNode* Node : NewNodes)
		{
			const int32 Depth = DepthOf(Node);
			const int32 Row = RowsPerDepth.FindOrAdd(Depth)++;
			Node->NodePosX = Anchor->NodePosX - Depth * ColumnSpacing;
			Node->NodePosY = Anchor->NodePosY + Row * RowSpacing;
		}
	}
}
