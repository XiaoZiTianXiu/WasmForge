// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of a 12-function subset of BlueprintDslKismetOps.cpp from the
// GraphDsl plugin: VisiblePins, MakePinRef, PinTypeDisplay,
// GetNodes, BuildNodeInfo, GetNodeInfos, ListCommentBoxes, GetCommentInfo,
// AddCommentBox, RemoveCommentBox, SetCommentColor, and SetCommentFontSize --
// the FEditorToolsetLayoutKismetOps overrides the layered Blueprint layout path
// calls. Everything else (node creation and routing, connect/disconnect, pin
// values, reference lookup, notes, purity, dynamic pins, switch cases, delegates,
// graph infos, compile) stays behind; it lives in BlueprintDslOps, which creates
// nodes through the BlueprintEditorLibrary references, and is deliberately not
// forked again. Upstream declares FBlueprintDslKismetOps in its own
// BlueprintDslKismetOps.h, alongside the rest of its interface; rather than
// vendor a second declaration subset, FEditorToolsetLayoutKismetOps is
// declared in LayeredBlueprintLayoutOps.h instead, alongside the seam it
// implements. Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.

#include "LayeredBlueprintLayoutOps.h"

#include "BlueprintEditorLibrary.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node.h"
#include "Kismet2/BlueprintEditorUtils.h"

namespace
{
	// Pin identity uses visible pins in declaration order.

	TArray<UEdGraphPin*> VisiblePins(const UEdGraphNode* Node, EEdGraphPinDirection Direction)
	{
		TArray<UEdGraphPin*> Result;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bHidden && Pin->Direction == Direction)
			{
				Result.Add(Pin);
			}
		}
		return Result;
	}

	// Hidden pins have no DSL reference.
	FEditorToolsetLayoutPinRef MakePinRef(UEdGraphPin* Pin)
	{
		FEditorToolsetLayoutPinRef Ref;
		/**
		 * Unchecked: a stale LinkedTo entry can reference a pin whose node is gone, and the
		 * checked getter asserts on exactly that; unowned reads as unset, like hidden.
		 */
		UEdGraphNode* Owner = Pin->GetOwningNodeUnchecked();
		if (!Owner || Pin->bHidden)
		{
			return Ref;
		}
		int32 LogicalIndex = 0;
		for (const UEdGraphPin* NodePin : Owner->Pins)
		{
			if (!NodePin || NodePin->bHidden || NodePin->Direction != Pin->Direction)
			{
				continue;
			}
			if (NodePin == Pin)
			{
				Ref.Node = Owner;
				Ref.IndexId = LogicalIndex;
				Ref.Direction = Pin->Direction;
				break;
			}
			++LogicalIndex;
		}
		return Ref;
	}

	FString PinTypeDisplay(const UEdGraphPin* Pin)
	{
		// BEGIN DIV-source-pin-type - IsExecPin compares this with "Exec", so it must not be the translated text
		// (in a Korean editor exec edges got data weight and the chain was stacked in one column) (UE-414865).
		return GetDefault<UEdGraphSchema_K2>()->TypeToText(Pin->PinType).BuildSourceString();
		// END DIV-source-pin-type
	}
}

TArray<UEdGraphNode*> FEditorToolsetLayoutKismetOps::GetNodes(UEdGraph* Graph)
{
	TArray<UEdGraphNode*> Result;
	if (!Graph)
	{
		return Result;
	}
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Cast<UK2Node>(Node))
		{
			Result.Add(Node);
		}
	}
	return Result;
}

FEditorToolsetLayoutNodeInfo FEditorToolsetLayoutKismetOps::BuildNodeInfo(UEdGraphNode* Node)
{
	FEditorToolsetLayoutNodeInfo Info;
	// BEGIN DIV-no-palette-typeid - the palette lookup is the only tie to the forked palette module,
	// and layout never reads TypeId. Its owning-Blueprint lookup went with it: nothing below reads
	// the graph or the Blueprint, and gating on them meant a fully populated node in a graph with no
	// UBlueprint outer returned a default-constructed info. That is indistinguishable from a real
	// node with no pins, since the struct carries no success flag, so the consumer kept the node but
	// dropped every edge incident on it and laid it out as an isolated island.
	// END DIV-no-palette-typeid
	Info.Node = Node;
	Info.NodeClass = Node->GetClass()->GetName();
	Info.Position = FIntPoint(Node->NodePosX, Node->NodePosY);
	Info.Title = Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
	Info.Note = UBlueprintEditorLibrary::GetNodeComment(Node);
	Info.bNotePinned = UBlueprintEditorLibrary::IsNodeCommentPinned(Node);
	for (const EEdGraphPinDirection Direction : { EGPD_Input, EGPD_Output })
	{
		TArray<FEditorToolsetLayoutPinInfo>& Bucket = Direction == EGPD_Input ? Info.InputPins : Info.OutputPins;
		const TArray<UEdGraphPin*> Pins = VisiblePins(Node, Direction);
		for (int32 Index = 0; Index < Pins.Num(); ++Index)
		{
			UEdGraphPin* Pin = Pins[Index];
			FEditorToolsetLayoutPinInfo PinInfo;
			PinInfo.Name = Pin->PinName.ToString();
			PinInfo.TypeId = PinTypeDisplay(Pin);
			PinInfo.PinId.Node = Node;
			PinInfo.PinId.IndexId = Index;
			PinInfo.PinId.Direction = Direction;
			PinInfo.Value = Pin->GetDefaultAsString();
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (!Linked)
				{
					continue;
				}
				const FEditorToolsetLayoutPinRef Ref = MakePinRef(Linked);
				if (Ref.Node)
				{
					/**
					 * A far end that is hidden (or unowned) never lists the link either;
					 * the text model reads the wire consistently as no-connection.
					 */
					PinInfo.ConnectedPins.Add(Ref);
				}
			}
			Bucket.Add(MoveTemp(PinInfo));
		}
	}
	return Info;
}

TArray<FEditorToolsetLayoutNodeInfo> FEditorToolsetLayoutKismetOps::GetNodeInfos(const TArray<UEdGraphNode*>& Nodes)
{
	TArray<FEditorToolsetLayoutNodeInfo> Infos;
	Infos.Reserve(Nodes.Num());
	for (UEdGraphNode* Node : Nodes)
	{
		Infos.Add(Node ? BuildNodeInfo(Node) : FEditorToolsetLayoutNodeInfo());
	}
	return Infos;
}

TArray<UEdGraphNode*> FEditorToolsetLayoutKismetOps::ListCommentBoxes(UEdGraph* Graph)
{
	TArray<UEdGraphNode*> Result;
	if (!Graph)
	{
		return Result;
	}
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Cast<UEdGraphNode_Comment>(Node))
		{
			Result.Add(Node);
		}
	}
	return Result;
}

FEditorToolsetLayoutCommentInfo FEditorToolsetLayoutKismetOps::GetCommentInfo(UEdGraphNode* CommentBox)
{
	FEditorToolsetLayoutCommentInfo Result;
	UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
	if (!Box)
	{
		Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
			CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
		return Result;
	}
	Result.Text = UBlueprintEditorLibrary::GetCommentText(Box);
	Result.Color = UBlueprintEditorLibrary::GetCommentColor(Box);
	Result.FontSize = Box->GetFontSize();
	Result.Position = FIntPoint(Box->NodePosX, Box->NodePosY);
	Result.Size = FIntPoint(Box->NodeWidth, Box->NodeHeight);
	for (UK2Node* Member : UBlueprintEditorLibrary::GetNodesInComment(Box))
	{
		Result.RegisteredMembers.Add(Member);
	}
	Result.bSuccess = true;
	return Result;
}

FEditorToolsetLayoutNodeResult FEditorToolsetLayoutKismetOps::AddCommentBox(UEdGraph* Graph, const FString& Text,
	const TArray<UEdGraphNode*>& Nodes)
{
	FEditorToolsetLayoutNodeResult Result;
	UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
	if (!Blueprint)
	{
		Result.Error = TEXT("Graph has no owning Blueprint.");
		return Result;
	}
	// BEGIN DIV-add-box-diagnostic - one message covered both an empty array and an array whose every
	// entry failed the UK2Node cast below, which are different mistakes. RebuildBoxes copies this
	// string to OutError and aborts the layout, so it is all anyone gets to work from.
	if (Nodes.IsEmpty())
	{
		Result.Error = TEXT("A comment box needs member nodes to wrap, but none were given.");
		return Result;
	}
	// END DIV-add-box-diagnostic
	/**
	 * Enclose the member rectangles with 50 pixels of padding. Estimate dimensions for nodes
	 * that have not yet been measured by a graph widget.
	 */
	constexpr int32 Padding = 50;
	int32 MinX = TNumericLimits<int32>::Max();
	int32 MinY = TNumericLimits<int32>::Max();
	int32 MaxX = TNumericLimits<int32>::Min();
	int32 MaxY = TNumericLimits<int32>::Min();
	TArray<UK2Node*> Members;
	for (UEdGraphNode* Node : Nodes)
	{
		UK2Node* K2Node = Cast<UK2Node>(Node);
		if (!K2Node)
		{
			continue;
		}
		Members.Add(K2Node);
		const int32 Width = Node->NodeWidth > 0
			? Node->NodeWidth : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeWidth(Node));
		const int32 Height = Node->NodeHeight > 0
			? Node->NodeHeight : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeHeight(Node));
		MinX = FMath::Min(MinX, Node->NodePosX);
		MinY = FMath::Min(MinY, Node->NodePosY);
		MaxX = FMath::Max(MaxX, Node->NodePosX + Width);
		MaxY = FMath::Max(MaxY, Node->NodePosY + Height);
	}
	// BEGIN DIV-add-box-diagnostic
	if (Members.IsEmpty())
	{
		TSet<FString> Classes;
		for (const UEdGraphNode* Node : Nodes)
		{
			Classes.Add(Node ? Node->GetClass()->GetName() : TEXT("<null>"));
		}
		Result.Error = FString::Printf(
			TEXT("A comment box needs UK2Node members to measure; none of the %d nodes given "
				 "qualified (classes: %s) in graph %s."),
			Nodes.Num(), *FString::Join(Classes.Array(), TEXT(", ")), *Graph->GetPathName());
		return Result;
	}
	if (MinX > MaxX || MinY > MaxY)
	{
		Result.Error = FString::Printf(
			TEXT("Comment box members produced an empty rectangle in graph %s."),
			*Graph->GetPathName());
		return Result;
	}
	// END DIV-add-box-diagnostic
	UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(Graph);
	CommentNode->SetFlags(RF_Transactional);
	CommentNode->NodePosX = MinX - Padding;
	CommentNode->NodePosY = MinY - Padding;
	CommentNode->NodeWidth = (MaxX - MinX) + Padding * 2;
	CommentNode->NodeHeight = (MaxY - MinY) + Padding * 2;
	/**
	 * PostPlacedNewNode only syncs display properties and assigns no NodeGuid; the text is
	 * set after it, which resets NodeComment to a default.
	 */
	CommentNode->CreateNewGuid();
	CommentNode->PostPlacedNewNode();
	CommentNode->AllocateDefaultPins();
	CommentNode->NodeComment = Text;
	Graph->Modify();
	Graph->AddNode(CommentNode, /*bFromUI*/ true, /*bSelectNewNode*/ false);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	for (UK2Node* Member : Members)
	{
		CommentNode->AddNodeUnderComment(Member);
	}
	Result.Node = CommentNode;
	Result.bSuccess = true;
	return Result;
}

FEditorToolsetLayoutOpResult FEditorToolsetLayoutKismetOps::RemoveCommentBox(UEdGraphNode* CommentBox)
{
	FEditorToolsetLayoutOpResult Result;
	UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
	UEdGraph* Graph = Box ? Box->GetGraph() : nullptr;
	UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
	// BEGIN DIV-remove-box-diagnostic - one message covered both guards, so a real comment box that
	// failed only for want of a graph or an owning Blueprint was reported as "not a comment box".
	// RebuildBoxes assigns this string to OutError and aborts the layout, so it is the only
	// diagnostic anyone sees.
	if (!Box)
	{
		Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
			CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
		return Result;
	}
	if (!Blueprint)
	{
		Result.Error = FString::Printf(
			TEXT("Comment box has no owning Blueprint (graph: %s): %s"),
			Graph ? *Graph->GetPathName() : TEXT("<none>"), *Box->GetPathName());
		return Result;
	}
	// END DIV-remove-box-diagnostic
	Graph->Modify();
	Graph->RemoveNode(Box);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	Result.bSuccess = true;
	return Result;
}

FEditorToolsetLayoutOpResult FEditorToolsetLayoutKismetOps::SetCommentColor(UEdGraphNode* CommentBox, FLinearColor Color)
{
	FEditorToolsetLayoutOpResult Result;
	UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
	if (!Box)
	{
		Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
			CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
		return Result;
	}
	UBlueprintEditorLibrary::SetCommentColor(Box, Color);
	Result.bSuccess = true;
	return Result;
}

FEditorToolsetLayoutOpResult FEditorToolsetLayoutKismetOps::SetCommentFontSize(UEdGraphNode* CommentBox, int32 FontSize)
{
	FEditorToolsetLayoutOpResult Result;
	UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
	if (!Box)
	{
		Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
			CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
		return Result;
	}
	Box->Modify();
	Box->FontSize = FontSize;
	Result.bSuccess = true;
	return Result;
}
