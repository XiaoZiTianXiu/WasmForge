// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardGraphSchemaActions.h"

#include "EdGraph/EdGraphPin.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardGraph.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasBoardGraphSchema.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeMint.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardGraphSchemaActions"

namespace
{
	/**
	 * Wire the new node to the pin the user dragged from, if any pin on it will take the connection.
	 *
	 * Asks the schema rather than comparing data types here: the schema already owns bundle rules,
	 * direction and the replace-an-existing-input case, and a second opinion on any of that is a second
	 * implementation waiting to disagree. First acceptable pin in render order wins, which matches what
	 * the web's connection palette does -- the pin surface is authored in the order a user expects to
	 * fill it.
	 */
	void AutoWire(const UUnrealCanvasBoardGraphSchema& Schema, UEdGraphPin* FromPin, UEdGraphNode& NewNode)
	{
		if (!FromPin)
		{
			return;
		}

		for (UEdGraphPin* Candidate : NewNode.Pins)
		{
			if (!Candidate || Candidate->bHidden || Candidate->Direction == FromPin->Direction)
			{
				continue;
			}

			if (Schema.CanCreateConnection(FromPin, Candidate).Response != CONNECT_RESPONSE_DISALLOW)
			{
				Schema.TryCreateConnection(FromPin, Candidate);
				return;
			}
		}

		// Silent: dragging into empty space and picking a kind that happens not to take this wire is a
		// legitimate way to place a node, and refusing to place it would be the surprising answer.
	}
}

UEdGraphNode* FUnrealCanvasSchemaAction_NewNode::PerformAction(
	UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(ParentGraph);
	if (!Graph)
	{
		return nullptr;
	}

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();
	const FUnrealCanvasNodeKind* KindDef = Manifest.FindKind(Kind);
	if (!KindDef)
	{
		// The manifest was refetched between the menu being built and an entry being picked. Rare, and
		// the right answer is to do nothing rather than mint a node from a kind this build no longer has.
		return nullptr;
	}

	// Opened before BeginStructureEdit, always. The Modify() inside it is what puts the graph's node
	// array and edge tape into the undo record, and a Modify() outside a transaction records nothing --
	// see UUnrealCanvasBoardGraph::BeginStructureEdit. The action menu brings no transaction of its own.
	const FScopedTransaction Transaction(
		FText::Format(LOCTEXT("AddNodeFmt", "Add {0}"), FText::FromString(KindDef->Label)));

	if (!Graph->BeginStructureEdit())
	{
		return nullptr;
	}

	const UnrealCanvasNodeMint::FMintedNode Minted = UnrealCanvasNodeMint::MakeNode(
		*KindDef, FMath::RoundToInt(Location.X), FMath::RoundToInt(Location.Y));

	if (!Minted.IsValid())
	{
		return nullptr;
	}

	if (Minted.ChildCanvasIds.Num() > 0)
	{
		// A container node is a POINTER, and this path mints only the pointer. Placing it would leave a
		// node that opens onto a canvas which does not exist, in both UIs. The palette does not offer
		// container kinds for exactly this reason (see UUnrealCanvasBoardGraphSchema::GetGraphContextActions);
		// reaching here means something else built the action, so refuse rather than place the wreck.
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"[UnrealCanvasGraphEditor] Refusing to create '%ls': it needs %d child canvas(es) this path cannot "
			"create.", *Kind.ToString(), Minted.ChildCanvasIds.Num());
		return nullptr;
	}

	if (!UnrealCanvasBoardEdits::InsertNode(*Graph->GetDocument(), Minted.NodeJson, INDEX_NONE))
	{
		return nullptr;
	}

	UUnrealCanvasBoardGraphNode* NewNode = Graph->CreateNodeFromJson(Minted.NodeJson, Manifest);
	if (!NewNode)
	{
		// The graph half failed after the document half succeeded. Undo the document rather than leave an
		// entry no widget is showing -- the next reload would surface it as a node that appeared from
		// nowhere.
		int32 Unused = INDEX_NONE;
		UnrealCanvasBoardEdits::RemoveNode(*Graph->GetDocument(), Minted.NodeId, Unused);
		return nullptr;
	}

	// Modify() so the node's own record is in the transaction. Without it PostEditUndo is never called
	// on this node, and an undo would remove it from the graph while leaving it in the document -- the
	// exact asymmetry the delete path already had to solve, in the other direction.
	NewNode->Modify();

	AutoWire(*CastChecked<UUnrealCanvasBoardGraphSchema>(Graph->GetSchema()), FromPin, *NewNode);

	Graph->EndStructureEdit();
	Graph->NotifyGraphChanged();

	if (bSelectNewNode)
	{
		// The node the user just asked for is the node they want to configure next, and the details panel
		// follows selection.
		//
		// `bFromUI` reads like provenance metadata and is not: it is the flag that decides whether the
		// selection SURVIVES. The NotifyGraphChanged above sets SGraphPanel::bVisualUpdatePending, and a
		// select action arriving while an update is pending is discarded outright unless it is marked
		// user-invoked, in which case the panel stashes it in UserSelectedNodes and re-applies it after
		// the rebuild (SGraphPanel.cpp: OnGraphChanged's bWasSelectAction branch, consumed by Update).
		// Without it the node is created correctly, appears correctly, and is simply not selected -- so
		// the details panel shows the previous selection, or nothing.
		Graph->SelectNodeSet({ NewNode }, /*bFromUI*/ true);
	}

	return NewNode;
}

#undef LOCTEXT_NAMESPACE
