// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"

#include "UnrealCanvasBoardGraph.generated.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class UEdGraphPin;
class UUnrealCanvasBoardGraphNode;

/** What a rebuild actually managed to represent. Reported, not just logged: the gap between what a
 *  canvas contains and what this editor can draw is the honest measure of coverage. */
struct FUnrealCanvasGraphRebuildStats
{
	int32 Nodes = 0;
	int32 Edges = 0;

	/** Edges whose endpoint node or pin id was not found. Real canvases carry a few; a canvas where
	 *  this number is large means the document and this editor disagree about the pin surface. */
	int32 DanglingEdges = 0;

	/** Nodes whose `kind` the manifest does not name. They still render. */
	int32 UnknownKindNodes = 0;
};

/** One operation a host can perform on one of its nodes. */
DECLARE_DELEGATE_OneParam(FUnrealCanvasGraphNodeOp, UUnrealCanvasBoardGraphNode&);

/** See UUnrealCanvasBoardGraph::SetHostOps. Unbound means "this host cannot do that". */
struct FUnrealCanvasGraphHostOps
{
	FUnrealCanvasGraphNodeOp Maximize;
};

/**
 * The EdGraph view of one Unreal Canvas canvas document.
 *
 * Built from the document, never the other way around: the graph is disposable and the JSON is the
 * source of truth. Rebuilding is therefore always safe, and a Unreal Canvas canvas can be re-opened after
 * any amount of graph-side confusion by throwing the graph away.
 */
UCLASS()
class UNREALCANVASGRAPHEDITOR_API UUnrealCanvasBoardGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	/**
	 * Replace this graph's contents with the document's nodes and edges.
	 *
	 * The manifest is used for display facts only (labels, header colours) and for flagging kinds it
	 * does not name. A node whose kind is unknown is still built, from its own pin array, because
	 * the node's pins are a property of the node rather than of the manifest.
	 */
	FUnrealCanvasGraphRebuildStats RebuildFromDocument(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FUnrealCanvasNodeKindManifest& Manifest);

	/**
	 * Build one graph node from one entry of the document's `nodes` array and add it to this graph.
	 *
	 * Shared by the rebuild loop and by node creation, which is the point: a node the palette mints has
	 * to arrive in the graph the same way a node read off disk does, or the two paths grow different
	 * ideas of what a node object is initialised with. Null for an entry with no id -- see the body.
	 *
	 * Does NOT touch the document. The caller owns that half and the transaction around it.
	 */
	UUnrealCanvasBoardGraphNode* CreateNodeFromJson(
		const TSharedPtr<FJsonObject>& NodeObject, const FUnrealCanvasNodeKindManifest& Manifest);

	/** The document this graph was last built from. Null before the first rebuild. */
	TSharedPtr<FUnrealCanvasBoardDoc> GetDocument() const { return Document; }

	/**
	 * True while a view is showing this graph.
	 *
	 * Needed because the undo buffer outlives the graph. Nodes are transactional so their positions can
	 * be undone, and the transaction buffer holds a strong reference to every node it recorded -- so
	 * after navigating into a subgraph and back, a Ctrl+Z can reach a node object belonging to a graph
	 * that was replaced. Its document pointer is very likely still good (documents are cached), which
	 * makes the write succeed and the divergence silent: the JSON moves, the node on screen does not.
	 * Marking the abandoned graph dead is the cheap half of the fix; the other half is that the live
	 * graph's own nodes are unaffected, because they are different objects with their own records.
	 */
	bool IsLive() const { return bLive; }

	/** Called by the view when it stops showing this graph. One-way: a graph is never re-shown, it is
	 *  rebuilt. */
	void MarkAbandoned() { bLive = false; }

	/**
	 * True when this graph may be edited: live, with a document that is loaded and saveable.
	 *
	 * One test, asked by every write path, so a case-collision canvas (which opens read-only, see
	 * FUnrealCanvasBoardDoc::CanSave) is refused at the same place for wiring as it is for params. A refusal
	 * here is silent by design -- the view's own IsEditable already greys the graph out, and this is the
	 * backstop for gestures that reach the schema another way.
	 */
	bool CanEdit() const;

	/**
	 * Open a structural edit -- one that changes which nodes or edges exist.
	 *
	 * Returns false when the graph cannot be edited, in which case nothing was touched and the caller
	 * must not proceed. On true, the graph has been Modify()'d, which snapshots `Nodes` and the edge
	 * tape as they are NOW -- that is, before the edit. See EdgesSnapshot.
	 *
	 * Deliberately does NOT open a transaction -- it is callable from gestures that already run inside
	 * one (`FDragConnection::DroppedOnPin` opens GraphEd_CreateConnection) and from ones that do not
	 * (Alt+LeftClick on a pin), and a nested FScopedTransaction joins its parent rather than nesting.
	 *
	 * WHICH MAKES THE CALLER'S ORDERING LOAD-BEARING: a transaction must already be open when this is
	 * called, because the Modify() above is the only thing that puts the graph, and therefore the edge
	 * tape PostEditUndo restores from, into the undo record. Called outside a transaction it records
	 * nothing, and the failure is a quiet one -- the engine transacts the PINS by itself
	 * (UEdGraphPin::BreakLinkTo), so an undo redraws the wires while the document keeps the edit and no
	 * save is scheduled. Screen and file disagree, and the next reload settles it the wrong way.
	 */
	bool BeginStructureEdit();

	/** Close a structural edit: refresh the tape to the post-edit state and schedule a save. Call once
	 *  per BeginStructureEdit that returned true, after the document has been mutated. */
	void EndStructureEdit();

	/**
	 * Write one INPUT pin's current links into the document.
	 *
	 * Takes the pin AFTER the engine has finished changing it, and makes the document say the same
	 * thing -- see UnrealCanvasBoardEdits::SetPinEdges for why reconciling beats applying deltas. Output
	 * pins are ignored rather than refused: a break gesture hands over both ends of a wire and only
	 * one of them owns the edge in the document.
	 */
	void CommitPinLinks(UEdGraphPin* Pin);

	/** CommitPinLinks over a set, skipping duplicates and pins whose node has since been destroyed. */
	void CommitPinLinks(const TArray<UEdGraphPin*>& Pins);

	/**
	 * Replays the restored edge tape into the document.
	 *
	 * Same pattern, and same reason, as UUnrealCanvasBoardGraphNode::PostEditUndo: the document is a
	 * TSharedPtr<FJsonObject> the transaction system cannot see, so the transaction carries a
	 * serialised copy of the wiring and the undo puts it back. The engine has already restored this
	 * graph's `Nodes` array and every node's own record by the time this runs, so the document write
	 * and the graph agree without a rebuild.
	 */
	virtual void PostEditUndo() override;

	/**
	 * What the view showing this graph is able to do to a node, for widgets that are not the view.
	 *
	 * A node widget is made by a process-wide factory (FUnrealCanvasGraphNodeFactory) and has no route back
	 * to the SUnrealCanvasGraphView hosting it, but its toolbar has to offer Maximize and Delete -- both of
	 * which are the view's operations, not the node's. The graph object is the one thing that is both
	 * per-view and reachable from a node, so the view leaves its capabilities here.
	 *
	 * UNBOUND MEANS "THIS HOST CANNOT DO THAT", and that is the load-bearing part: UnrealCanvasNodeActions
	 * gates each action on whether its operation is bound, so a surface that cannot maximize simply
	 * does not draw a Maximize -- instead of every surface filtering the registry by action id, which
	 * is the per-surface conditional this codebase keeps deleting.
	 */
	void SetHostOps(const FUnrealCanvasGraphHostOps& InOps) { HostOps = InOps; }
	const FUnrealCanvasGraphHostOps& GetHostOps() const { return HostOps; }

private:
	/** Not a UPROPERTY: delegates to a Slate view have no business in the undo buffer, and the view
	 *  outlives the graph it set them on (it replaces the graph, never the other way round). */
	FUnrealCanvasGraphHostOps HostOps;

	TSharedPtr<FUnrealCanvasBoardDoc> Document;

	bool bLive = true;

	/**
	 * The document's `edges` array, serialised, as of the last structural edit.
	 *
	 * The tape trick, exactly as UUnrealCanvasBoardGraphNode::ParamsSnapshot does it for params: `Modify()`
	 * records this property at its CURRENT value, which is the pre-edit wiring; the document is then
	 * changed and this is refreshed to match. An undo restores the pre-edit string and PostEditUndo
	 * writes it back into the JSON. A redo restores the post-edit string the same way, because the
	 * transaction recorded both sides.
	 *
	 * Whole-array rather than per-edge because an undo has to be able to remove an edge that was
	 * ADDED, and there is no per-edge write that expresses that. The cost is the same as the params
	 * one: an undo replaces the canvas's wiring wholesale, so an edge added by another client between
	 * the edit and the undo would be reverted along with it. Acceptable while this editor is the only
	 * writer of a document it has open; the fix, when it is needed, is the same one -- edits become
	 * operations the document can invert, not snapshots.
	 */
	UPROPERTY()
	FString EdgesSnapshot;
};
