// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasGraphEdges.h"

class FJsonObject;
class FJsonValue;
class FUnrealCanvasBoardDoc;

/**
 * The write half of the canvas document: every edit this editor makes to a canvas goes through here.
 *
 * One place, for two reasons that only look like the same reason. The first is round-trip safety --
 * an edit has to touch the smallest set of JSON values that expresses it and leave the rest of the
 * document byte-for-byte alone, and that discipline is easy to state once and easy to forget at
 * eleven call sites. The second is that every function here answers "did the document actually
 * change?", which is what lets the caller decide whether to schedule a save. A function that marks
 * the document dirty for a no-op edit costs a PUT per mouse-up on a node nobody moved.
 *
 * Headless on purpose (no Slate, no EdGraph), so the rules are testable without an editor and so the
 * widget layer above cannot grow its own second copy of them.
 */
namespace UnrealCanvasBoardEdits
{
	/**
	 * Write a node's position into the document. Returns true when a value actually changed.
	 *
	 * The rounding contract is the interesting part. Unreal Canvas stores positions as JSON numbers and the
	 * web UI writes fractional values freely, while `UEdGraphNode::NodePosX/Y` are ints -- so a
	 * document round-tripped through this editor would gain a diff on every node the moment it opened,
	 * if the write were unconditional. It is not: a node whose stored position rounds to the position
	 * being written is left exactly as it was, fraction and all. Only a node the user actually dragged
	 * somewhere else acquires a change.
	 *
	 * Marks the document dirty itself, so no caller can move a node and forget. Does nothing and
	 * returns false for a document that is not loaded or has no such node.
	 */
	UNREALCANVASCLIENT_API bool SetNodePosition(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32 X, int32 Y);

	/**
	 * Write a node's `width`/`height` into the document, or clear them. True when a value changed.
	 *
	 * Same rounding contract as SetNodePosition, and for the same reason: a canvas the web sized to
	 * 240.5px must not acquire a diff from being opened in an editor whose sizes are ints.
	 *
	 * An axis of zero or less REMOVES its key rather than writing 0, because those are different facts
	 * in Unreal Canvas exactly as they are for params. A node with no `width` is sized by its content in both
	 * UIs; a node with `width: 0` is a node the web renders as a sliver. Undo makes this reachable --
	 * resizing a never-sized node and pressing Ctrl+Z restores the axis to "unset" -- so the API has to
	 * be able to express it.
	 */
	UNREALCANVASCLIENT_API bool SetNodeSize(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32 Width, int32 Height);

	/**
	 * Write a node's `name`, or clear it. Returns true when the document actually changed.
	 *
	 * An empty string **removes** the key rather than writing `""`, for the same reason a null param
	 * clears rather than stores: those are different facts. A node with no `name` is titled by its
	 * kind's label in both UIs and keeps following that label if the kind is ever relabelled; a node
	 * whose `name` is `""` is a node the web UI draws with an empty title bar. Undo makes the
	 * distinction reachable -- renaming a never-named node and pressing Ctrl+Z has to restore "unset",
	 * not "empty" -- so the API has to be able to express it.
	 *
	 * Compares CASE-SENSITIVELY, unlike most FString work: `Hero` → `hero` is a rename a user made on
	 * purpose, and FString's default comparison would silently swallow it.
	 */
	UNREALCANVASCLIENT_API bool SetNodeName(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Name);

	/**
	 * Write one param on a node, or clear it. Returns true when the document actually changed.
	 *
	 * A null `Value` **removes** the key rather than writing JSON null, because in Unreal Canvas those are
	 * different facts: an absent param runs at whatever the schema's default is today and keeps doing
	 * so after a model switch, while a stored null is a value that gets sent to the provider. A control
	 * offering "reset to default" has to be able to express the first one, so the API has to be able to.
	 *
	 * No-ops when the stored value is already equal -- type included, so a param stored as the string
	 * `"1"` is not quietly replaced by the number `1`. That is the same `===` discipline
	 * UnrealCanvasParamSpec::Matches applies to visibility gates, extended to objects and arrays by comparing
	 * their contents: the question here is "would the file change?", not JS's "is this the same object?".
	 *
	 * Creates the `params` object if the node has none. Marks the document dirty itself.
	 */
	UNREALCANVASCLIENT_API bool SetNodeParam(
		FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Key, const TSharedPtr<FJsonValue>& Value);

	/**
	 * Replace a node's whole `params` object. Returns true when anything changed.
	 *
	 * For undo, and only for undo. A transaction restores the params as they were, and replaying that
	 * key by key cannot express a key the edit *added* -- there is no value to write that removes one.
	 * Everything a user does goes through SetNodeParam, which touches one key.
	 *
	 * A null `Params` removes the object entirely, which is how a node that had no params at all gets
	 * back to having none.
	 */
	UNREALCANVASCLIENT_API bool ReplaceNodeParams(
		FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const TSharedPtr<FJsonObject>& Params);

	/**
	 * A node entry's `params` serialised, for a transaction to carry across an undo.
	 *
	 * Takes the node JSON rather than the document because the caller that needs it -- a graph node
	 * recording its own pre-edit state -- already holds exactly that and may not have a live document.
	 * Returns the empty string for a node with no params, which ParseParams reads back as "no object".
	 */
	UNREALCANVASCLIENT_API FString SerializeNodeParams(const TSharedPtr<FJsonObject>& NodeJson);

	/** The inverse of SerializeNodeParams. Null for an empty or unparseable string. */
	UNREALCANVASCLIENT_API TSharedPtr<FJsonObject> ParseParams(const FString& Json);

	/**
	 * Value equality as the *file* sees it: same JSON type, same contents, all the way down.
	 *
	 * Exposed because the widget layer asks the same question before it bothers committing, and because
	 * UnrealCanvasParamSpec::Matches -- which is deliberately JS `===`, and so answers false for two identical
	 * arrays -- is the right test for a visibility gate and the wrong one for "is this a real edit?".
	 */
	UNREALCANVASCLIENT_API bool JsonValuesEqual(const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B);

	// ── Wiring ───────────────────────────────────────────────────────────────────

	/**
	 * Make the document's incoming edges on one INPUT pin be exactly `Sources`. Returns true when the
	 * document changed.
	 *
	 * Reconcile rather than add/remove, and that is the whole design. The graph editor is the thing that
	 * decides what a gesture means -- a drop onto a scalar input replaces, a break removes, a link move
	 * does both at once -- and every one of those decisions is already expressed in the pin's `LinkedTo`
	 * by the time this is called. Mirroring the *result* means one primitive covers connect, disconnect,
	 * replace and delete, and none of them can drift from what the user is looking at. Applying deltas
	 * instead would mean four primitives, each with its own way of being wrong.
	 *
	 * Existing edges are reused where the same source still feeds this pin, so an edge's `id` and any
	 * fields this editor does not model (`data.waypoints`, which the web writes for hand-routed wires)
	 * survive a reconcile that did not actually touch them. New edges are appended, matching where the
	 * web puts them, so a document edited in both places keeps one edge order.
	 */
	UNREALCANVASCLIENT_API bool SetPinEdges(
		FUnrealCanvasBoardDoc& Doc,
		const FString& TargetNodeId,
		const FString& TargetPinId,
		const TArray<FUnrealCanvasEdgeEnd>& Sources);

	/** The `edges` array serialised, for a transaction to carry across an undo. The empty string for a
	 *  document with no edges, which ReplaceEdges reads back as "no wires". */
	UNREALCANVASCLIENT_API FString SerializeEdges(const FUnrealCanvasBoardDoc& Doc);

	/** The inverse of SerializeEdges: replace the whole `edges` array. True when anything changed.
	 *
	 *  Wholesale, for the same reason ReplaceNodeParams is: an undo has to be able to express an edge
	 *  that was ADDED, and there is no per-edge write that removes one. */
	UNREALCANVASCLIENT_API bool ReplaceEdges(FUnrealCanvasBoardDoc& Doc, const FString& Json);

	// ── Nodes ────────────────────────────────────────────────────────────────────

	/**
	 * Remove a node and every edge touching either end of it. True when the node was there.
	 *
	 * `OutIndex` receives where it sat in `nodes[]`, which is what puts it back in the same place on an
	 * undo. Order in that array is not semantic -- nothing reads it -- but a delete that reshuffles the
	 * document is a delete that shows up as a diff across every node after it, and the round-trip
	 * contract is that an edit touches the smallest set of values that expresses it.
	 *
	 * Deliberately leaves the node's results alone. Its versions live in the blob tree and its cache
	 * index entries live under the canvas, and neither is reachable from another canvas that happens to
	 * reference the same blob -- so deleting them here would be this editor guessing at a
	 * whole-project question that Settings > Storage already answers deliberately.
	 */
	UNREALCANVASCLIENT_API bool RemoveNode(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32& OutIndex);

	/**
	 * Put a node entry back into `nodes[]` at `Index`. True when it was inserted.
	 *
	 * Takes the live `TSharedPtr` rather than a serialised copy on purpose: the undo path already holds
	 * the exact object it removed (the graph node kept it alive), so putting that pointer back is what
	 * keeps the node widget, the details panel and the document all looking at one object. Re-parsing a
	 * copy would restore the same *values* into a different object, and every view still holding the old
	 * one would edit a node the document no longer contains.
	 *
	 * A no-op when a node with the same id is already present, which is what makes it safe to call from
	 * a PostEditUndo that cannot know whether it is undoing a delete or something else entirely.
	 */
	UNREALCANVASCLIENT_API bool InsertNode(FUnrealCanvasBoardDoc& Doc, const TSharedPtr<FJsonObject>& NodeJson, int32 Index);

	// ── Pins ─────────────────────────────────────────────────────────────────────

	/**
	 * Append a pin entry to a node record.
	 *
	 * Node-level rather than document-level because the caller that needs it most has a node and no
	 * document: UnrealCanvasBundlePorts::PlanCreate grows a member pin onto a feeder it is still MINTING, which
	 * by definition is not in `nodes[]` yet. Appends unconditionally -- the pin's id is the caller's to
	 * mint (UnrealCanvasNodeMint::NewId) and its uniqueness the caller's to guarantee.
	 *
	 * Append, not insert, and that is a compatibility rule rather than convenience. A node's `pins` order
	 * is what both UIs draw down the side of it, so putting a grown member anywhere but the end would
	 * reorder someone's node the next time they opened it in the web.
	 */
	UNREALCANVASCLIENT_API void AppendPin(const TSharedPtr<FJsonObject>& NodeJson, const TSharedPtr<FJsonObject>& PinJson);

	/** AppendPin against a node already in the document, marking it dirty. True when appended. */
	UNREALCANVASCLIENT_API bool AppendNodePin(
		FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const TSharedPtr<FJsonObject>& PinJson);

	/**
	 * Drop one pin entry from a node record by pin ID. True when a pin was there to drop.
	 *
	 * The counterpart AppendNodePin went without until a model change needed it: switching a generator's
	 * model retires the pins the previous schema declared (UnrealCanvasSchemaPins), and until now the only pin
	 * edit in the editor was additive. **It does not touch edges** -- an edge into a removed pin would be
	 * left dangling -- which is safe only because its one caller removes UNWIRED pins exclusively; a
	 * caller that wants to remove a wired pin must delete the edges first.
	 */
	UNREALCANVASCLIENT_API bool RemoveNodePin(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& PinId);

	/**
	 * A node entry's `pins` array serialised, for a transaction to carry across an undo.
	 *
	 * Needed because the pins array is JSON the transaction system cannot see. `ParamsSnapshot` exists for
	 * exactly the same reason and this is its sibling: growing a bundle member ADDS a pin, and a
	 * transaction that restores everything except that pin leaves a node whose widget has an input the
	 * document does not.
	 */
	UNREALCANVASCLIENT_API FString SerializeNodePins(const TSharedPtr<FJsonObject>& NodeJson);

	/** The inverse: replace a node's whole `pins` array. True when anything changed. Wholesale for the
	 *  same reason ReplaceNodeParams is -- an undo has to be able to express a pin that was added. */
	UNREALCANVASCLIENT_API bool ReplaceNodePins(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Json);
}
