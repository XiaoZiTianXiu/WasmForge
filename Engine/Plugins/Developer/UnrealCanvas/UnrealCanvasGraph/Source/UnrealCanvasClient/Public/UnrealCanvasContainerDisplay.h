// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FUnrealCanvasNodeKindManifest;

/**
 * What does a container node SHOW?
 *
 * A subgraph, subcanvas or workflow node produces a `type: "snapshot"` version, and a snapshot names
 * a canvas rather than a file -- so asking the container's own result what to draw yields nothing,
 * every time, on every container that has ever run. The web UI answers the question one level down
 * instead: it follows the container's primary output into the child canvas and displays the result of
 * whichever inner node feeds it (`getDisplayNode` / `resolveSubgraphOutput` in
 * `src/lib/canvas/resolveSubgraphOutput.ts`). That is the `displayNode` pattern this product is built
 * on, and it is what makes a subgraph read as "the thing it produces" rather than as a grey box.
 *
 * Measured before it was written: a sweep of the real canvas corpus found 59 blank node bodies across
 * 11 canvases whose only stated reason was "subgraph result" -- the largest single display gap, and
 * concentrated on exactly the graphs a demo would open.
 *
 * ── Why this is a resolver and not a widget ──────────────────────────────────
 * The walk is pure document arithmetic (find the primary output port, follow one edge, recurse when
 * the source is itself a container) and it belongs beside the other document readers so it can be
 * tested against the corpus with no editor, no server and no Slate. What it CANNOT do is fetch: a
 * child canvas is a separate document that may not be in hand yet, and a resolver that blocked on
 * HTTP would stall the frame that is trying to draw. So it reports `NeedsCanvas` and names the id,
 * and the caller -- which owns a cache and a rebuild -- fetches and asks again. One canvas per round
 * trip, which walks nesting one level at a time; the same shape `SUnrealCanvasFace` already uses for its
 * tiles.
 */
namespace UnrealCanvasContainerDisplay
{
	/**
	 * Node kind of a child canvas's output port.
	 *
	 * The one Unreal Canvas kind literal in this module, and it is here rather than spread across the walk so
	 * that when the node-kind manifest grows a way to declare "this kind is a canvas output port"
	 * there is a single line to delete. The manifest cannot express it today -- it carries labels,
	 * colours, pins and generated params, none of which distinguish a port from any other pin-less
	 * Composition kind -- and the web hardcodes the same string in the same place
	 * (`findPrimaryOutputPin`), so this matches rather than invents.
	 *
	 * Containers themselves are NOT identified by kind: `UnrealCanvasChildCanvas::ResolveLiveId` answers
	 * that from the document, which is both kind-free and the rule the rest of this editor already
	 * follows.
	 */
	UNREALCANVASCLIENT_API extern const TCHAR* const OutputPortKind;

	/** How deep the walk follows containers into containers before giving up. Matches the web's
	 *  `maxDepth = 5`; real graphs nest two or three deep and a cycle must not hang a frame. */
	static constexpr int32 DefaultMaxDepth = 5;

	enum class EStatus : uint8
	{
		/** The node carries no child-canvas pointer. Nothing here applies; draw its own result. */
		NotAContainer,

		/** A canvas document is needed to go further. `PendingCanvasId` names it. Fetch, then re-ask. */
		NeedsCanvas,

		/** The child canvas is in hand and names no deliverable -- no output port, or nothing wired
		 *  into it. Distinct from NeedsCanvas because it is a final answer: fetching more will not
		 *  change it, and the honest presentation is the container's own summary, not a spinner. */
		NoOutput,

		/** An inner producer was found. It may still have produced nothing -- that is the producer's
		 *  own empty state to explain, and it is the same explanation any other node would give. */
		Resolved,
	};

	struct UNREALCANVASCLIENT_API FResult
	{
		EStatus Status = EStatus::NotAContainer;

		/** Set for NeedsCanvas. Never guessed: an empty pending id would send the caller fetching
		 *  nothing forever. */
		FString PendingCanvasId;

		/** Set for Resolved: the inner producer's node JSON, borrowed from the cached document. */
		TSharedPtr<FJsonObject> SourceNode;

		/** The canvas that DIRECTLY holds SourceNode -- not necessarily the container's own child,
		 *  when the walk passed through nested containers. Load-bearing: the result cache is keyed by
		 *  (canvas, node, version), so resolving files against the wrong canvas id finds nothing while
		 *  looking entirely correct. */
		FString SourceCanvasId;

		FString SourceNodeId;

		/** The inner producer's OUTPUT pin feeding the port, when the edge named one. Carried because
		 *  several of a container's outputs can resolve to the same inner node and the same result --
		 *  an Unreal Render's Beauty/Depth/Normal -- and the pin is the only thing that tells them
		 *  apart. Nothing consumes it yet; it is recorded rather than recomputed later from an edge
		 *  this function has already discarded. */
		FString SourcePinId;

		/**
		 * A historical snapshot canvas that MIGHT hold a better answer than the one above, and is not
		 * in hand. Set alongside a Resolved (or NoOutput) status, never instead of it.
		 *
		 * Separate from PendingCanvasId because the two ask for different things. PendingCanvasId means
		 * "nothing can be answered without this"; this one means "there is an answer, and fetching this
		 * may improve it" -- which is the re-run case, where the live child has been re-pointed at a
		 * fresh empty clone and the previous run's image is the thing worth keeping on screen. A caller
		 * that ignores this field gets a correct, slightly emptier UI; a caller that treated it as
		 * PendingCanvasId would throw away a usable result to wait for a maybe.
		 */
		FString FallbackCanvasId;

		bool IsResolved() const { return Status == EStatus::Resolved && SourceNode.IsValid(); }
	};

	/**
	 * Looks up a canvas document's ROOT json by id, WITHOUT fetching. Returning null is the normal
	 * answer for a document not yet in hand, and it is what produces `NeedsCanvas`.
	 *
	 * A root object rather than an FUnrealCanvasBoardDoc so tests can hand it documents parsed from
	 * strings, and so nothing about this walk depends on where a canvas came from.
	 */
	using FCanvasLookup = TFunctionRef<TSharedPtr<FJsonObject>(const FString& CanvasId)>;

	/**
	 * The inner producer whose result this container should display.
	 *
	 * Mirrors `resolveSubgraphOutput`, including its fallback: when the live child's producer has
	 * produced nothing (a re-run has already re-pointed `params.subgraphId` at a fresh clone), it
	 * walks `versions[]` BACKWARDS for the newest snapshot naming a different canvas and resolves
	 * that instead -- which is what keeps the last good image on screen while the next one generates.
	 * Backwards from the end rather than from `activeVersionIndex`, because during a re-run the
	 * pointer has moved and the index has not.
	 */
	UNREALCANVASCLIENT_API FResult Resolve(
		const TSharedPtr<FJsonObject>& ContainerNodeJson,
		const FCanvasLookup& Lookup,
		int32 MaxDepth = DefaultMaxDepth);

	/**
	 * The deliverable of one specific canvas: its primary output port, the edge into it, and the node
	 * on the other end -- recursing when that node is itself a container.
	 *
	 * Exposed separately because it is the half with no version fallback, which is the honest way to
	 * ask "has THIS canvas produced its deliverable" (the fallback would answer for a previous one).
	 * Same split, and the same reason, as the web's exported `resolveCanvasDeliverable`.
	 */
	UNREALCANVASCLIENT_API FResult ResolveCanvasDeliverable(
		const FString& CanvasId,
		const FCanvasLookup& Lookup,
		int32 MaxDepth = DefaultMaxDepth);

	/**
	 * The primary output port pin of a canvas: the first input pin marked `primary` on any output
	 * port node, else the first input pin of the leftmost-then-topmost one.
	 *
	 * Returns the pin id; empty when the canvas has no output port carrying an input pin. Position
	 * order matters and is not decoration -- it is what makes "the primary output" stable for the
	 * majority of canvases, which mark nothing.
	 */
	UNREALCANVASCLIENT_API FString FindPrimaryOutputPinId(const TSharedPtr<FJsonObject>& CanvasRoot);

	/**
	 * Has this node produced bytes of its own? True when `versions[]` holds at least one entry of
	 * type "result" -- the two types a version can have are "result" and "snapshot", and a snapshot
	 * names a canvas rather than a file.
	 *
	 * This is the document-only reading of the web's `sourceNode.results.length > 0`, and it is
	 * equivalent rather than merely similar: a canvas is SAVED with `results: []` and the array is
	 * rehydrated on load from the result cache, filtered against exactly the result-typed versions
	 * (`reconcileRestoredResults` / `versionGovernedResultIds`). Measured over the reference corpus,
	 * 0 of 1566 nodes carry a persisted `results[]` at all, so reading that field here would be a
	 * branch that never fires -- the version list is where the fact actually lives.
	 */
	UNREALCANVASCLIENT_API bool HasProducedResult(const TSharedPtr<FJsonObject>& NodeJson);

	// ── The summary grid ────────────────────────────────────────────────────────
	//
	// A container whose child canvas wires no output port has no deliverable to show, and NoOutput is
	// the correct answer to "what does it produce" -- but it is a useless thing to DRAW. The web shows
	// a recency-ranked grid of the child canvas's most recent work instead
	// (`SubcanvasSummaryGrid` + `canvas/containerDisplayTargets.ts`), which is what a subgraph
	// mid-construction and every subcanvas actually look like. Measured after the deliverable walk
	// landed: 37 of the 115 blank node bodies on real user canvases are exactly this case, and three
	// canvases ("Meerkat Shots 2/3/4") account for 33 of them at 11 blanks each.
	//
	// The ranking reads only `versions[].timestamp`, which is persisted -- so the candidate set is
	// fully computable at load time, before a single result has been read off disk. That is the
	// property that lets this live here rather than in the widget.

	/** Cells the grid draws. More would be illegible at node size. Matches the web's MAX_CELLS. */
	static constexpr int32 MaxGridCells = 6;

	/**
	 * How deep a cell may itself be a mini-grid. depth 0 is the grid in the node body, depth 1 a
	 * mini-grid inside one of its cells; depth 2 cells would already be ~5-10px, so it stops.
	 * Matches the web's MAX_NESTED_DEPTH.
	 */
	static constexpr int32 MaxNestedGridDepth = 2;

	/** One cell of a grid, in draw order. */
	struct UNREALCANVASCLIENT_API FGridCell
	{
		/** The eligible node itself, and the canvas holding it. */
		TSharedPtr<FJsonObject> Node;
		FString CanvasId;
		FString NodeId;

		/**
		 * The node whose result the cell paints: `Node` itself, or -- for a cell that is a WIRED
		 * container -- the inner producer feeding its output. A wired subcanvas shows the image it
		 * generated rather than its own (empty) snapshot, which is the same `displayNode` hop the node
		 * body makes; and it lives in a DIFFERENT canvas, hence the separate ids.
		 */
		TSharedPtr<FJsonObject> DisplayNode;
		FString DisplayCanvasId;
		FString DisplayNodeId;

		/**
		 * The cell's own child canvas, when it has one AND nesting is still allowed at this depth.
		 * Empty otherwise.
		 *
		 * A fallback, not an instruction: a cell renders its image if it has one, and only falls back
		 * to a mini-grid over this canvas if it does not. That decision needs the result cache (is
		 * there a file on disk?), which is a widget's business, so the recursion is left to the caller
		 * -- it also means nothing resolves a nested grid the widget will never draw.
		 */
		FString NestedCanvasId;
	};

	struct UNREALCANVASCLIENT_API FGridResolution
	{
		/** Eligible nodes by recency descending, ties broken by document order, capped at MaxGridCells. */
		TArray<FGridCell> Cells;

		/**
		 * Canvas documents that were not in hand. Unlike the single-deliverable walk, this is a SET and
		 * not one id: six cells can each be a container needing a different document, and answering one
		 * per rebuild would take six rebuilds to settle a grid the user is looking at now.
		 *
		 * Cells are still returned alongside it. The grid is a ranking, so a missing document costs
		 * accuracy (a cell that would have out-ranked another) rather than correctness, and drawing the
		 * best current answer beats drawing nothing until every child has arrived.
		 */
		TSet<FString> MissingCanvasIds;

		bool IsEmpty() const { return Cells.Num() == 0; }
	};

	/**
	 * Does this node hold anything of its own -- any version, a live result, or a legacy result array?
	 *
	 * Deliberately broader than {@link HasProducedResult}, which asks only about produced BYTES: here a
	 * container carrying nothing but a snapshot version counts, because it has been run and the grid's
	 * question is "is this worth a tile". Mirrors the web's `hasOwnContent`.
	 */
	UNREALCANVASCLIENT_API bool HasOwnContent(const TSharedPtr<FJsonObject>& NodeJson);

	/** Newest timestamp across a node's versions and live result, or 0. Milliseconds since the epoch,
	 *  as a double, because that is what the web writes and JSON has no integer type. */
	UNREALCANVASCLIENT_API double NodeRecency(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * Is this node worth a grid cell? Own content, or a resolved output with content, or (recursively,
	 * to MaxNestedGridDepth) a child canvas holding a descendant that is.
	 *
	 * `Manifest` supplies the kind-level exclusions -- ports, constants, static value sources and
	 * anything with no execution path never produce a tile. Passing null drops the exclusions, which
	 * is a degradation and not a mode: measured on the reference corpus it admits 122 extra cells
	 * (119 `bundle`, 3 `appendBundles`) that hold collected results but are not artifacts. Callers
	 * with a manifest cache should ensure it is loaded rather than pass null.
	 *
	 * Any canvas id it needed and did not get is added to OutMissingCanvasIds when one is supplied; a
	 * false answer reached that way is provisional, and re-asking after the fetch may flip it.
	 */
	UNREALCANVASCLIENT_API bool HasGridContent(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FCanvasLookup& Lookup,
		const FUnrealCanvasNodeKindManifest* Manifest,
		int32 Depth = 0,
		TSet<FString>* OutMissingCanvasIds = nullptr);

	/**
	 * The cells a grid over `ChildCanvasId` draws, in the order it draws them.
	 *
	 * Ranked by the newest timestamp of the node OR of its resolved display node -- so a container
	 * cell sorts by the age of the image it is showing, not by the age of the snapshot wrapping it.
	 */
	UNREALCANVASCLIENT_API FGridResolution ResolveGrid(
		const FString& ChildCanvasId,
		const FCanvasLookup& Lookup,
		const FUnrealCanvasNodeKindManifest* Manifest,
		int32 Depth = 0);

	/**
	 * Columns x rows for a cell count, given the body's aspect ratio (width / height).
	 *
	 * Transliterated from the web's `chooseLayout`, including the two aspect thresholds that are not
	 * derivable from anything (a 3-cell grid goes single-row only past 1.4; 2 cells split along the
	 * longer axis at 1.0). Counts above MaxGridCells are laid out as MaxGridCells.
	 */
	UNREALCANVASCLIENT_API FIntPoint ChooseGridLayout(int32 CellCount, float Aspect);
}
