// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslOps.h from the GraphDsl plugin.
// This is a hand-assembled declaration subset, not a full copy --
// it keeps only the value structs and virtuals the layered Blueprint layout
// path calls. Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// Deviation from upstream's file layout: FEditorToolsetLayoutKismetOps, the
// concrete implementation of the seam above, is declared below rather than in
// its own header. Upstream declares it in BlueprintDslKismetOps.h alongside
// the rest of its interface; vendoring a second declaration subset for the
// kept methods was not worth a second file, so it is appended here instead
// -- one header, one seam, one implementation.
//
// Doc comments referring to upstream code this subset does not take have been
// reworded so they stand alone.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "EdGraph/EdGraphNode.h"

class UEdGraph;

// Identifies a pin by node, direction, and position among the node's visible pins in declared order.
struct FEditorToolsetLayoutPinRef
{
	UEdGraphNode* Node = nullptr;
	int32 IndexId = INDEX_NONE;
	EEdGraphPinDirection Direction = EGPD_Input;
};

// A pin summary. Value contains the pin's serialized default.
struct FEditorToolsetLayoutPinInfo
{
	FString Name;
	// BEGIN DIV-exec-type-locale - IsExecPin compares this against the literal "Exec", but the
	// production provider fills it from UEdGraphSchema_K2::TypeToText, which is localized display
	// text. Outside an English editor nothing matches, every exec edge drops to weight 1, and the
	// execution chain stops being held in one row -- silently. Documented rather than fixed; see
	// the known-issues note, which carries both fix directions.
	/** The pin's type as display text. Localized -- like Title, it is unsafe as identity, but
	 *  IsExecPin currently treats it as such. */
	FString TypeId;
	// END DIV-exec-type-locale
	FEditorToolsetLayoutPinRef PinId;
	TArray<FEditorToolsetLayoutPinRef> ConnectedPins;
	FString Value;
};

struct FEditorToolsetLayoutNodeInfo
{
	// BEGIN DIV-no-palette-typeid - the providers here no longer set this, so the contract on the
	// seam has to say it is optional; see the matching block in LayeredBlueprintLayoutOps.cpp.
	/** The node-type identity string, in "Category|Title" form. Providers may leave it empty when
	 *  no consumer needs it; the providers in this module do, because the layout path never reads
	 *  it. */
	FString TypeId;
	// END DIV-no-palette-typeid

	/** The exact node class name, such as "K2Node_Composite". This distinguishes shapes
	 *  that share a type id. Providers may leave it empty when no consumer needs it. */
	FString NodeClass;

	UEdGraphNode* Node = nullptr;

	FIntPoint Position = FIntPoint::ZeroValue;

	/** The node's displayed title. Localized text; use it for size estimates, never as
	 *  identity. */
	FString Title;

	// The node's note (comment bubble) text, empty when none.
	FString Note;

	// Whether the note bubble is pinned (always visible).
	bool bNotePinned = false;

	TArray<FEditorToolsetLayoutPinInfo> InputPins;
	TArray<FEditorToolsetLayoutPinInfo> OutputPins;
};

// BEGIN DIV-result-contract-scope - this promise covers the result structs only. The three
// virtuals returning a bare TArray (GetNodes, GetNodeInfos, ListCommentBoxes) have no success
// channel at all, so an unimplemented one returns an empty array and the layout path reads it as a
// successful layout of an empty graph.
// Operation results default to failure so unimplemented providers cannot report success.
// END DIV-result-contract-scope
struct FEditorToolsetLayoutOpResult
{
	bool bSuccess = false;
	FString Error;
};

struct FEditorToolsetLayoutNodeResult
{
	bool bSuccess = false;
	FString Error;
	UEdGraphNode* Node = nullptr;
};

/**
 * A comment box's full summary: label text, color, title font size, serialized geometry, and
 * the box's registered members (NodesUnderComment). Registered membership is runtime editor
 * state and is empty on a freshly loaded asset, so the dialect falls back to geometric
 * containment.
 */
// BEGIN DIV-cold-box-membership - the fallback does NOT read the Position and Size reported here,
// which is what this comment used to claim. NodesInBoxRect takes the comment node itself and reads
// its NodePosX/NodePosY/NodeWidth/NodeHeight directly. A substituted provider that reports geometry
// through this struct without those values matching the underlying node would yield an empty
// membership set and no error.
// END DIV-cold-box-membership
struct FEditorToolsetLayoutCommentInfo
{
	bool bSuccess = false;
	FString Error;
	FString Text;
	FLinearColor Color = FLinearColor::White;
	int32 FontSize = 18;
	FIntPoint Position = FIntPoint::ZeroValue;
	FIntPoint Size = FIntPoint::ZeroValue;
	TArray<UEdGraphNode*> RegisteredMembers;
};

/** The value-struct boundary between the Blueprint dialect and Kismet. Calls run on the game
 *  thread; failures use result values. FEditorToolsetLayoutKismetOps is the production
 *  implementation; the interface exists so it can be substituted for testing. */
// BEGIN DIV-ops-not-exported - this header is private to the module and every user of the seam
// lives in it, so exporting the class fails the Check Exports validator. The derived
// FEditorToolsetLayoutKismetOps below already carries no tag.
class FEditorToolsetLayoutOps
// END DIV-ops-not-exported
{
public:
	virtual ~FEditorToolsetLayoutOps() = default;

	// Node operations.

	virtual TArray<UEdGraphNode*> GetNodes(UEdGraph* Graph);

	/** Node summaries, one result per input in the same order. A null or invalid node
	 *  yields a default-constructed info. */
	virtual TArray<FEditorToolsetLayoutNodeInfo> GetNodeInfos(const TArray<UEdGraphNode*>& Nodes);

	// Single-node convenience over GetNodeInfos; providers implement only the batch operation.
	FEditorToolsetLayoutNodeInfo GetNodeInfo(UEdGraphNode* Node);

	// Comment boxes remain UEdGraphNode pointers to keep the UnrealEd type out of this module.

	virtual TArray<UEdGraphNode*> ListCommentBoxes(UEdGraph* Graph);

	virtual FEditorToolsetLayoutCommentInfo GetCommentInfo(UEdGraphNode* CommentBox);

	// BEGIN DIV-nested-box-nesting - the production provider measures and registers only UK2Node
	// members, so any other UEdGraphNode passed in Nodes -- a nested comment box above all -- is
	// silently dropped from both the rectangle and the membership. That gap is why RebuildBoxes has
	// to expand a parent box over its children itself.
	/** Create a comment box wrapping Nodes: the bounds of the UK2Node members plus the standard
	 *  50px padding. Members that are not UK2Nodes are neither measured nor registered. */
	// END DIV-nested-box-nesting
	virtual FEditorToolsetLayoutNodeResult AddCommentBox(UEdGraph* Graph, const FString& Text, const TArray<UEdGraphNode*>& Nodes);

	virtual FEditorToolsetLayoutOpResult RemoveCommentBox(UEdGraphNode* CommentBox);

	virtual FEditorToolsetLayoutOpResult SetCommentColor(UEdGraphNode* CommentBox, FLinearColor Color);

	virtual FEditorToolsetLayoutOpResult SetCommentFontSize(UEdGraphNode* CommentBox, int32 FontSize);
};

/** Implements the layout operation interface with Kismet APIs. Pin references use the
 *  index among non-hidden pins of the same direction. Links to hidden pins are omitted
 *  because neither endpoint can be addressed.
 */
class FEditorToolsetLayoutKismetOps : public FEditorToolsetLayoutOps
{
public:
	virtual TArray<UEdGraphNode*> GetNodes(UEdGraph* Graph) override;
	virtual TArray<FEditorToolsetLayoutNodeInfo> GetNodeInfos(const TArray<UEdGraphNode*>& Nodes) override;
	virtual TArray<UEdGraphNode*> ListCommentBoxes(UEdGraph* Graph) override;
	virtual FEditorToolsetLayoutCommentInfo GetCommentInfo(UEdGraphNode* CommentBox) override;
	virtual FEditorToolsetLayoutNodeResult AddCommentBox(UEdGraph* Graph, const FString& Text,
		const TArray<UEdGraphNode*>& Nodes) override;
	virtual FEditorToolsetLayoutOpResult RemoveCommentBox(UEdGraphNode* CommentBox) override;
	virtual FEditorToolsetLayoutOpResult SetCommentColor(UEdGraphNode* CommentBox, FLinearColor Color) override;
	virtual FEditorToolsetLayoutOpResult SetCommentFontSize(UEdGraphNode* CommentBox, int32 FontSize) override;

private:
	FEditorToolsetLayoutNodeInfo BuildNodeInfo(UEdGraphNode* Node);
};
