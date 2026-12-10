// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFaceLayout.h"

/**
 * What a face designer DOES to a layout: drop a tile onto another tile or onto the face's edge, drag
 * a tile somewhere else, take one off, drag a divider between two.
 *
 * Ported from the web designer's own operation set (`src/lib/workflows/faceLayoutEdits.ts` and
 * `faceDropZones.ts`), which is already headless -- pure functions over the layout tree, no React,
 * no store. That is the whole reason a native designer is cheap: the semantics of authoring a face
 * are not tangled up in the web UI's widgets, so they transliterate here and get held to the same
 * corpus gate the solver is (`scripts/slate-drive/face-layout-check.mjs --edits`), rather than being
 * re-derived by eye and drifting.
 *
 * Trees are persistent: an operation returns a NEW tree that shares every untouched subtree with the
 * input by pointer, exactly as the TypeScript does. So nothing here mutates a node in place, and
 * nothing that holds a `TSharedPtr<FUnrealCanvasFaceLayoutNode>` may either -- treat the tree as immutable
 * and replace it wholesale. That is what makes a drag's live preview free (keep the drag-start tree
 * around, hand it back on cancel) and what makes one undo step out of a hundred mouse-moves.
 *
 * Sizing is NOT here. Where a dropped tile gets its pixels from is arithmetic over the solver plus
 * the node's own box (the web's `sizedForPlacement` / `bodyGrowthPatch`), so it belongs with a
 * designer that knows the node it is editing; these operations only decide SHAPE.
 */

/** Which edge of a tile -- or of the face itself -- a drop is aimed at. */
enum class EUnrealCanvasFaceDropEdge : uint8
{
	Left,
	Right,
	Top,
	Bottom,
};

namespace UnrealCanvasFaceEdits
{
	/** A newly dropped tile's share of the split it creates. The web designer's default. */
	inline constexpr float DefaultNewWeight = 0.35f;

	/** Fraction of a tile's depth each edge drop-zone occupies, per axis. */
	inline constexpr float DefaultDropBand = 0.3f;

	/** The split axis an edge implies: left/right divide horizontally, top/bottom vertically. */
	UNREALCANVASCLIENT_API EUnrealCanvasFaceAxis AxisOf(EUnrealCanvasFaceDropEdge Edge);

	/** Whether the new tile lands BEFORE the existing content along that axis. */
	UNREALCANVASCLIENT_API bool IsLeadingEdge(EUnrealCanvasFaceDropEdge Edge);

	/**
	 * Which edge drop-zone a pointer at (X, Y) inside a W x H tile is over, or unset in the central
	 * dead zone. Corners resolve to the nearer edge by NORMALISED distance -- normalised, so a wide
	 * short tile's corner does not always answer "top", and so the four zones never overlap
	 * ambiguously.
	 */
	UNREALCANVASCLIENT_API TOptional<EUnrealCanvasFaceDropEdge> DropZoneAt(
		float X, float Y, float W, float H, float Band = DefaultDropBand);

	/** Ref identity, case-sensitive on the id -- see FUnrealCanvasFaceTileRef::operator==. */
	UNREALCANVASCLIENT_API bool RefsEqual(const FUnrealCanvasFaceTileRef& A, const FUnrealCanvasFaceTileRef& B);

	/** Structural equality: same shape, same refs, same weights. Weights compare EXACTLY, matching
	 *  the web's own `layoutsEqual` -- it exists to answer "did this drag actually move anything",
	 *  and a tolerance there would swallow a one-pixel divider nudge the user did make. */
	UNREALCANVASCLIENT_API bool LayoutsEqual(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& A, const TSharedPtr<FUnrealCanvasFaceLayoutNode>& B);

	/**
	 * Splits the leaf holding `Target` to make room for `NewRef`, which takes `NewWeight` of the new
	 * split while the existing content keeps the remainder. Left/right make a row, top/bottom a
	 * column. A target that is not in the tree leaves it untouched.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> SplitAtLeaf(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout,
		const FUnrealCanvasFaceTileRef& Target,
		EUnrealCanvasFaceDropEdge Edge,
		const FUnrealCanvasFaceTileRef& NewRef,
		float NewWeight = DefaultNewWeight);

	/**
	 * Adds `NewRef` as a new TOP-LEVEL band -- a full-width row or full-height column across the
	 * whole face, however the inside is subdivided.
	 *
	 * When the root split already runs the same way the leaf joins it as a first/last child instead
	 * of nesting a redundant split. Its weight is not `NewWeight`: weights are relative WITHIN a
	 * split, so for the newcomer to take fraction f against an existing weight sum S it must weigh
	 * S*f/(1-f). Getting that wrong is invisible on a two-child face and wrong on every other one.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> SplitRoot(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout,
		EUnrealCanvasFaceDropEdge Edge,
		const FUnrealCanvasFaceTileRef& NewRef,
		float NewWeight = DefaultNewWeight);

	/** Removes the leaf holding `Ref`. A split left with one child collapses to that child; removing
	 *  the last leaf returns null, which is a face that is authored and empty, not a face with no
	 *  layout. */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> RemoveLeaf(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout, const FUnrealCanvasFaceTileRef& Ref);

	/** Drops every leaf whose ref is not in `Keep`, collapsing as it goes. Only ever REMOVES: a ref
	 *  in `Keep` that is not already in the tree is not added, so newly-roled nodes are not
	 *  auto-placed behind the author's back. */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> PruneToRefs(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout, const TArray<FUnrealCanvasFaceTileRef>& Keep);

	/** A divider never shrinks either neighbour below this fraction of their combined weight. Dragging
	 *  a sibling to nothing is a REMOVE, and doing it by accident with a grip is not. */
	inline constexpr float DividerMinShare = 0.08f;

	/**
	 * A divider drag, as weights: shifts `DeltaPx` of `SplitExtent` between children `Index` and
	 * `Index + 1`, holding their combined weight constant so nothing outside the pair moves.
	 *
	 * Pure, and separate from SetWeightsAtPath, because this is the part a Slate grip and a DOM grip
	 * have to agree on. Both measure a pointer against the split's own extent -- not the face's -- and
	 * convert through the weight SUM, so a split whose weights happen to total 3 moves at the same
	 * speed as one that totals 1.
	 *
	 * `Weights` is taken from the drag's START, not from the live tree: re-reading it each move would
	 * compound the clamp, and the pointer would drift away from the grip once a neighbour hit its
	 * floor. Returns the input unchanged if the index or extent make no sense.
	 */
	UNREALCANVASCLIENT_API TArray<float> DividerWeights(
		const TArray<float>& Weights, int32 Index, float DeltaPx, float SplitExtent);

	/**
	 * Replaces the direct-children weights of the split at `Path` (child indices from the root; empty
	 * = the root itself). This is a divider drag, and the path is how a divider names the split it
	 * belongs to.
	 *
	 * A path that does not land on a split, or a weight count that does not match the split's arity,
	 * is a no-op rather than a partial write -- a stale path from a layout that changed mid-drag must
	 * not reweight some other split.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> SetWeightsAtPath(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout,
		const TArray<int32>& Path,
		const TArray<float>& Weights);

	/**
	 * A drop, as the designer performs it: onto `Target`'s edge, or -- with no target -- onto the
	 * face's own edge as a new band. An empty face takes the tile as its whole layout.
	 *
	 * The composite rather than the primitives, because the three-way choice IS the operation and
	 * splitting it across call sites is how two call sites end up disagreeing about the empty-face
	 * case. Mirrors the layout half of the web's `placeTile`.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> PlaceTile(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout,
		const FUnrealCanvasFaceTileRef* Target,
		EUnrealCanvasFaceDropEdge Edge,
		const FUnrealCanvasFaceTileRef& NewRef,
		float NewWeight = DefaultNewWeight);

	/**
	 * Moves an already-placed tile: out of its slot, then dropped like any other. One operation, so
	 * one undo step for one drag -- doing it as remove-then-place would record two.
	 *
	 * The removal happens FIRST, so a tile dropped onto its own former neighbour divides the face as
	 * it will look, not as it looked.
	 *
	 * A move that cannot land is REFUSED, not half-applied: dropping a tile onto itself, or onto a
	 * target that left the tree mid-drag, would otherwise remove it and then split nothing, and the
	 * tile would be gone. This is the one deliberate divergence from the TypeScript, which has the
	 * same hole and plugs it in the designer component instead; every drop the web can actually make
	 * behaves identically here. See the implementation.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FUnrealCanvasFaceLayoutNode> MoveTile(
		const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Layout,
		const FUnrealCanvasFaceTileRef& Ref,
		const FUnrealCanvasFaceTileRef* Target,
		EUnrealCanvasFaceDropEdge Edge,
		float NewWeight = DefaultNewWeight);
}
