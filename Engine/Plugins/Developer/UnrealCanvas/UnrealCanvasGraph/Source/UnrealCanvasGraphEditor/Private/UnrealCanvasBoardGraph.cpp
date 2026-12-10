// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardGraph.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasBoardGraphSchema.h"
#include "UnrealCanvasBoardSaveQueue.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasNodeKindManifest.h"

FUnrealCanvasGraphRebuildStats UUnrealCanvasBoardGraph::RebuildFromDocument(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FUnrealCanvasNodeKindManifest& Manifest)
{
	FUnrealCanvasGraphRebuildStats Stats;

	Document = Doc;
	Schema = UUnrealCanvasBoardGraphSchema::StaticClass();

	// Nodes are UObjects owned by this graph; dropping the array is enough to orphan them for GC.
	Nodes.Reset();

	if (!Doc->IsLoaded())
	{
		return Stats;
	}

	const TSharedPtr<FJsonObject>& Root = Doc->GetRoot();

	const TArray<TSharedPtr<FJsonValue>>* NodeArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("nodes"), NodeArray) || !NodeArray)
	{
		return Stats;
	}

	// Unreal Canvas node ids are the only stable handle; edges reference them and nothing else does.
	TMap<FString, UUnrealCanvasBoardGraphNode*> NodesById;
	NodesById.Reserve(NodeArray->Num());

	for (const TSharedPtr<FJsonValue>& Value : *NodeArray)
	{
		const TSharedPtr<FJsonObject>* NodeObject = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(NodeObject) || !NodeObject)
		{
			continue;
		}

		UUnrealCanvasBoardGraphNode* Node = CreateNodeFromJson(*NodeObject, Manifest);
		if (!Node)
		{
			continue;
		}

		NodesById.Add(Node->GetUnrealCanvasNodeId(), Node);

		++Stats.Nodes;
		if (Node->IsUnknownKind())
		{
			++Stats.UnknownKindNodes;
		}
	}

	// ── Edges ────────────────────────────────────────────────────────────────
	const TArray<TSharedPtr<FJsonValue>>* EdgeArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("edges"), EdgeArray) || !EdgeArray)
	{
		return Stats;
	}

	for (const TSharedPtr<FJsonValue>& Value : *EdgeArray)
	{
		const TSharedPtr<FJsonObject>* EdgeObject = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(EdgeObject) || !EdgeObject)
		{
			continue;
		}

		FString SourceNodeId;
		FString SourcePinId;
		FString TargetNodeId;
		FString TargetPinId;
		(*EdgeObject)->TryGetStringField(TEXT("sourceNodeId"), SourceNodeId);
		(*EdgeObject)->TryGetStringField(TEXT("sourcePinId"), SourcePinId);
		(*EdgeObject)->TryGetStringField(TEXT("targetNodeId"), TargetNodeId);
		(*EdgeObject)->TryGetStringField(TEXT("targetPinId"), TargetPinId);

		UUnrealCanvasBoardGraphNode* const* SourceNode = NodesById.Find(SourceNodeId);
		UUnrealCanvasBoardGraphNode* const* TargetNode = NodesById.Find(TargetNodeId);

		UEdGraphPin* SourcePin = SourceNode ? (*SourceNode)->FindPinByUnrealCanvasId(SourcePinId) : nullptr;
		UEdGraphPin* TargetPin = TargetNode ? (*TargetNode)->FindPinByUnrealCanvasId(TargetPinId) : nullptr;

		if (!SourcePin || !TargetPin)
		{
			// Counted rather than dropped silently. An edge that references a pin the node does not
			// have means the document and this editor's reading of it have diverged, and a graph
			// that quietly shows fewer wires than the canvas has is the worst possible way to
			// discover that.
			++Stats.DanglingEdges;
			continue;
		}

		SourcePin->MakeLinkTo(TargetPin);
		++Stats.Edges;
	}

	// The tape starts true. Anything else and the first undo of the session would restore a wiring
	// state that never existed -- an empty string means "no edges", which is a claim about the
	// document, not an absence of information.
	EdgesSnapshot = UnrealCanvasBoardEdits::SerializeEdges(*Doc);

	NotifyGraphChanged();

	return Stats;
}

UUnrealCanvasBoardGraphNode* UUnrealCanvasBoardGraph::CreateNodeFromJson(
	const TSharedPtr<FJsonObject>& NodeObject, const FUnrealCanvasNodeKindManifest& Manifest)
{
	if (!NodeObject.IsValid())
	{
		return nullptr;
	}

	FString Kind;
	NodeObject->TryGetStringField(TEXT("kind"), Kind);

	// RF_Transactional, so a node move can be undone. The graph itself is transient and disposable,
	// which is not a contradiction: the transaction buffer records the node object's properties, and
	// what makes the undo meaningful is that the node writes its restored position back to the
	// document (UUnrealCanvasBoardGraphNode::PostEditUndo), which is not transient at all.
	UUnrealCanvasBoardGraphNode* Node = NewObject<UUnrealCanvasBoardGraphNode>(this, NAME_None, RF_Transactional);
	Node->CreateNewGuid();
	Node->InitFromJson(NodeObject, Manifest.FindKind(FName(*Kind)));

	if (Node->GetUnrealCanvasNodeId().IsEmpty())
	{
		// An id-less node cannot be an edge endpoint and cannot be saved back to the right place.
		// It is a corrupt entry, not a node; leaving it out is the only safe read.
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"[UnrealCanvasGraphEditor] Skipping a '%ls' node with no id.", *Kind);
		return nullptr;
	}

	AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
	return Node;
}

bool UUnrealCanvasBoardGraph::CanEdit() const
{
	if (!bLive || !Document.IsValid() || !Document->IsLoaded())
	{
		return false;
	}
	return Document->CanSave();
}

bool UUnrealCanvasBoardGraph::BeginStructureEdit()
{
	if (!CanEdit())
	{
		return false;
	}

	// Captures `Nodes` (a UPROPERTY, so a node added or removed is undone for free) and EdgesSnapshot
	// at its pre-edit value. Nodes still need their own Modify() -- this records the array, not the
	// objects in it.
	Modify();
	return true;
}

void UUnrealCanvasBoardGraph::EndStructureEdit()
{
	if (!Document.IsValid())
	{
		return;
	}

	EdgesSnapshot = UnrealCanvasBoardEdits::SerializeEdges(*Document);
	FUnrealCanvasBoardSaveQueue::Get().Schedule(Document.ToSharedRef());
}

void UUnrealCanvasBoardGraph::CommitPinLinks(UEdGraphPin* Pin)
{
	if (!Pin || Pin->Direction != EGPD_Input || !Document.IsValid())
	{
		return;
	}

	const UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Pin->GetOwningNodeUnchecked());
	if (!Node || Node->GetUnrealCanvasNodeId().IsEmpty())
	{
		return;
	}

	// LinkedTo IS the answer, in the order the engine holds it. Every gesture -- make, break, and the
	// BREAK_OTHERS replacement a second wire into a scalar input triggers -- has already been applied
	// to it by the time this runs, so there is nothing left to interpret.
	TArray<FUnrealCanvasEdgeEnd> Sources;
	Sources.Reserve(Pin->LinkedTo.Num());
	for (const UEdGraphPin* Linked : Pin->LinkedTo)
	{
		const UUnrealCanvasBoardGraphNode* SourceNode =
			Linked ? Cast<UUnrealCanvasBoardGraphNode>(Linked->GetOwningNodeUnchecked()) : nullptr;
		if (!SourceNode || SourceNode->GetUnrealCanvasNodeId().IsEmpty())
		{
			continue;
		}
		Sources.Add(FUnrealCanvasEdgeEnd{ SourceNode->GetUnrealCanvasNodeId(), Linked->PinName.ToString() });
	}

	UnrealCanvasBoardEdits::SetPinEdges(*Document, Node->GetUnrealCanvasNodeId(), Pin->PinName.ToString(), Sources);
}

void UUnrealCanvasBoardGraph::CommitPinLinks(const TArray<UEdGraphPin*>& Pins)
{
	TSet<UEdGraphPin*> Seen;
	for (UEdGraphPin* Pin : Pins)
	{
		bool bAlready = false;
		Seen.Add(Pin, &bAlready);
		if (!bAlready)
		{
			CommitPinLinks(Pin);
		}
	}
}

void UUnrealCanvasBoardGraph::PostEditUndo()
{
	Super::PostEditUndo();

	// The IsLive check is what keeps an undo that reaches an abandoned graph from writing to a
	// document some other graph is now showing -- see IsLive. CanEdit covers it and the read-only case
	// in one.
	if (!CanEdit())
	{
		return;
	}

	if (UnrealCanvasBoardEdits::ReplaceEdges(*Document, EdgesSnapshot))
	{
		FUnrealCanvasBoardSaveQueue::Get().Schedule(Document.ToSharedRef());
	}
}
