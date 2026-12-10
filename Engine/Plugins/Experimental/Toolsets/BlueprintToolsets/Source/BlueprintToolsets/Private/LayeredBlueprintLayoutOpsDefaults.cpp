// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslOps.cpp from the GraphDsl plugin.
// This is a nine-function body subset, not a full copy -- it
// keeps only the default (failure-by-default) bodies for GetNodes,
// GetNodeInfos, GetNodeInfo, ListCommentBoxes, GetCommentInfo, AddCommentBox,
// RemoveCommentBox, SetCommentColor, and SetCommentFontSize -- the kept
// FEditorToolsetLayoutOps virtuals the layered Blueprint layout path uses.
// Renamed to avoid symbol and reflection collisions when both copies link
// into one editor. Expected to be dropped for the original once that lands,
// so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#include "LayeredBlueprintLayoutOps.h"

// Defaults fail safely so incomplete providers cannot appear to succeed.
// BEGIN DIV-result-contract-scope - true only of the ones returning a result struct. GetNodes,
// GetNodeInfos, GetNodeInfo and ListCommentBoxes have no failure channel, so leaving any of them
// unoverridden reads downstream as a successful layout of an empty graph, not as an unimplemented
// operation. Same caveat as on the seam declaration in LayeredBlueprintLayoutOps.h.
// END DIV-result-contract-scope

	TArray<UEdGraphNode*> FEditorToolsetLayoutOps::GetNodes(UEdGraph*)
	{
		return TArray<UEdGraphNode*>();
	}

	TArray<FEditorToolsetLayoutNodeInfo> FEditorToolsetLayoutOps::GetNodeInfos(const TArray<UEdGraphNode*>& Nodes)
	{
		TArray<FEditorToolsetLayoutNodeInfo> Results;
		Results.SetNum(Nodes.Num());
		return Results;
	}

	FEditorToolsetLayoutNodeInfo FEditorToolsetLayoutOps::GetNodeInfo(UEdGraphNode* Node)
	{
		const TArray<FEditorToolsetLayoutNodeInfo> Results = GetNodeInfos({ Node });
		return Results.Num() == 1 ? Results[0] : FEditorToolsetLayoutNodeInfo();
	}

	TArray<UEdGraphNode*> FEditorToolsetLayoutOps::ListCommentBoxes(UEdGraph*)
	{
		return TArray<UEdGraphNode*>();
	}

	FEditorToolsetLayoutCommentInfo FEditorToolsetLayoutOps::GetCommentInfo(UEdGraphNode*)
	{
		FEditorToolsetLayoutCommentInfo Result;
		Result.Error = TEXT("GetCommentInfo is not implemented");
		return Result;
	}

	FEditorToolsetLayoutNodeResult FEditorToolsetLayoutOps::AddCommentBox(UEdGraph*, const FString&, const TArray<UEdGraphNode*>&)
	{
		FEditorToolsetLayoutNodeResult Result;
		Result.Error = TEXT("AddCommentBox is not implemented");
		return Result;
	}

	FEditorToolsetLayoutOpResult FEditorToolsetLayoutOps::RemoveCommentBox(UEdGraphNode*)
	{
		FEditorToolsetLayoutOpResult Result;
		Result.Error = TEXT("RemoveCommentBox is not implemented");
		return Result;
	}

	FEditorToolsetLayoutOpResult FEditorToolsetLayoutOps::SetCommentColor(UEdGraphNode*, FLinearColor)
	{
		FEditorToolsetLayoutOpResult Result;
		Result.Error = TEXT("SetCommentColor is not implemented");
		return Result;
	}

	FEditorToolsetLayoutOpResult FEditorToolsetLayoutOps::SetCommentFontSize(UEdGraphNode*, int32)
	{
		FEditorToolsetLayoutOpResult Result;
		Result.Error = TEXT("SetCommentFontSize is not implemented");
		return Result;
	}
