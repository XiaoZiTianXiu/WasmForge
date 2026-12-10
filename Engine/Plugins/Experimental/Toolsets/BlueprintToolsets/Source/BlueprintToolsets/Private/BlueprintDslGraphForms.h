// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintDslOps.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GraphDsl/DslForm.h"

class UEdGraph;
class UEdGraphNode;

// Forms for graphs and graph parts beyond events and functions: macros, collapsed graphs and timeline tracks.
namespace UE::GraphDsl::BlueprintDsl
{
	/** A macro graph and a collapsed graph read as an entry whose head is (macro `Name` ...) or
	 *  (collapsed `Name` ...): the entry tunnel is the entry node, named by its graph, and each flow
	 *  into the exit tunnel is an (exit `Pin` :`Output` value ...) statement. */
	inline constexpr const TCHAR* MacroHead = TEXT("macro");
	inline constexpr const TCHAR* CollapsedHead = TEXT("collapsed");
	inline constexpr const TCHAR* ExitHead = TEXT("exit");

	// A collapsed node in its parent graph is an anchored call: (`Collapsed|Name` :`Input` value ...).
	inline constexpr const TCHAR* CollapsedAnchorPrefix = TEXT("Collapsed|");

	bool IsTunnelEntryHead(const FString& Head);

	// The head of the entry Graph's entry tunnel reads as: macro for a macro graph, collapsed otherwise.
	const TCHAR* TunnelEntryHead(const UEdGraph& Graph);

	/** True for the entry tunnel of a macro or collapsed graph: the bare tunnel with outputs and no inputs, which is its
	 *  graph's entry even with no exec output. */
	bool IsTunnelEntryInfo(const FBlueprintDslNodeInfo& Info);

	// The exit tunnel of a macro or collapsed graph: the bare tunnel with exec inputs; null when there is none.
	UEdGraphNode* FindExitTunnel(const UEdGraph& Graph);

	// The collapsed graph a collapsed node owns; null for any other node.
	UEdGraph* CollapsedGraphOf(const UEdGraphNode* Node);

	/** True for a collapsed node with an exec pin: it is an anchored call and its graph reads on its
	 *  own. A collapsed node without exec pins still dissolves into the expressions that read it. */
	bool IsCollapsedAnchor(const UEdGraphNode* Node);

	/** True for a node a read prints a comment box for: a statement or an exec reroute, the nodes with an exec input. A box
	 *  around only values, which read inline, or around only an entry, prints nowhere. */
	bool PrintsCommentBox(const FBlueprintDslNodeInfo& Info);

	/** True for a collapsed node without exec pins whose graph, or a pure collapsed graph inside it, holds a collapsed node
	 *  with exec pins: that graph reads as an entry of its own, so the pure node holding it stays. */
	bool HoldsCollapsedAnchor(const UEdGraphNode* Node);

	/** True for a statement of exactly (Head :!delete). With an anchored head, (`Timeline|Name` :!delete),
	 *  (`AddComponent|Name` :!delete) or (`Collapsed|Name` :!delete), it removes the existing node it names. */
	bool IsAnchorDeleteForm(const FDslForm& Form);

	/** A comment box with no member node, registered or inside its rectangle, is free-standing. Text spells it as a
	 *  one-semicolon header over `_` in the body of the entry it belongs to; see FreeCommentBoxEntry. */
	bool IsFreeCommentBox(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> GraphNodes);

	// True for an entry whose body is a statement list, the only kind a free-standing box belongs to.
	bool HasStatementBody(const FBlueprintDslNodeInfo& EntryInfo);

	/** The entry a free-standing box belongs to: the nearest of Entries (statement-body entry nodes), ties going to
	 *  the lower object path. Null when Entries is empty. */
	UEdGraphNode* FreeCommentBoxEntry(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> Entries);

	// Whether Entry and everything linked to it, directly or through other nodes, is an automatically placed ghost.
	bool LinksOnlyGhostNodes(const UEdGraphNode& Entry);

	/** The entries a free-standing box of Graph can belong to, the one set Read and Write both measure against: each
	 *  entry with a statement body in Graph or in a collapsed graph without exec pins, which dissolves into it, except
	 *  an editor-placed ghost event that links only to ghosts. In graph order. */
	TArray<UEdGraphNode*> FreeCommentBoxEntries(FBlueprintDslOps& Ops, UEdGraph* Graph);

	// Sorts the free-standing boxes of one entry into text order: nearest first, ties by object path.
	void SortFreeCommentBoxes(const UEdGraphNode& Entry, TArray<UEdGraphNode*>& Boxes);

	/**
	 * The title bar renders inside the rect and grows with the font (~2px per point); the
	 * creation rect's padding only clears the default size, so a larger font needs this much
	 * more room above the members.
	 */
	int32 CommentTitleExtension(int32 FromFontSize, int32 ToFontSize);

	/** Places the free-standing boxes of Entry in Graph, in text order, beside Entry: in the first free slots left of it
	 *  along its row, then along the rows above, then anywhere else over the graph and a margin around it, nearest first,
	 *  where a box encloses no node, overlaps no other free-standing box, and has Entry for its owner (FreeCommentBoxEntry
	 *  over FreeCommentBoxEntries), so the next read prints it in Entry's body. Each box sits farther from Entry than the
	 *  one before it. A box whose title is larger than the default keeps the room SetCommentFontSize gives it above its
	 *  slot. Returns false when no slot passes for some box, which the write reports as its error. */
	[[nodiscard]] bool PlaceFreeCommentBoxes(FBlueprintDslOps& Ops, UEdGraph* Graph, const UEdGraphNode& Entry, TArrayView<UEdGraphNode* const> Boxes);

	// The size a free-standing box takes when a write creates it.
	inline constexpr int32 FreeCommentBoxWidth = 400;
	inline constexpr int32 FreeCommentBoxHeight = 100;
	inline constexpr int32 FreeCommentBoxGap = 50;
	// How far left of every node a new free-standing box waits while the layout runs.
	inline constexpr int32 FreeCommentBoxParkingOffset = 100000;

	// The head of a timeline statement's track section: (tracks :length 2.0 (float `Alpha` (0.0 0.0) ...) (event `Fire` 1.0)).
	inline constexpr const TCHAR* TracksSectionHead = TEXT("tracks");

	// The (tracks ...) :length value of a timeline that ends at its last keyframe.
	inline constexpr const TCHAR* LastKeyframeLength = TEXT("last-keyframe");

	// The length a new timeline has; a timeline without tracks at this length prints no section.
	inline constexpr float DefaultTimelineLength = 5.f;

	bool IsTracksSection(const FDslForm& Form);

	// Builds the (tracks ...) section for Tracks; false when the timeline has nothing the section shows.
	bool MakeTracksSection(const FBlueprintDslTimelineTracks& Tracks, FDslForm& OutSection);

	// Reads a (tracks ...) section; false with OutError naming the malformed part.
	bool ParseTracksSection(const FDslForm& Section, FBlueprintDslTimelineTracks& OutTracks, FString& OutError);
}
