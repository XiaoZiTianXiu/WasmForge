// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FJsonValue;

/**
 * A workflow node's *face*: the arrangement of tiles the user sees instead of the graph inside.
 *
 * The face is already declarative data in the canvas document, so this is a reader and a solver, not
 * a design. Two params carry it: `exposedNodes` says WHICH inner nodes are surfaced and how each
 * tile is sized, and `faceLayout` says WHERE they sit -- a binary split tree of weighted children,
 * not a grid. (`gridPosition` on an entry survives from the pre-split-tree wizard; it still decides
 * whether a tile is *placed*, and a workflow that predates authored layouts is migrated from it.)
 *
 * Ported from the web UI's `src/lib/workflows/faceLayout.ts`, which is the definition of record for
 * both halves. The solver below mirrors the flex rules that file emits rather than inventing a
 * layout: a face authored in the web UI has to come out the same shape here or coexistence is a
 * claim rather than a fact.
 *
 * No Slate here on purpose. This is arithmetic over a document, which makes it testable headless
 * against the real corpus -- and the same numbers will be needed by anything that measures a face
 * without drawing it (thumbnailing, a future designer, resize floors).
 */

/** Which surface a layout leaf points at. A node can own two leaves: its tile and its run button. */
enum class EUnrealCanvasFaceRefKind : uint8
{
	/** The inner node's own tile -- its input control or its result viewer. */
	Node,

	/** A standalone "Generate" button for a trigger-flagged entry, placed and sized independently. */
	Trigger,

	/** A read-only preview of one of the workflow node's own input pins (`exposedInputPreviews`). */
	Preview,
};

/** Split axis. `Row` lays children left-to-right and is measured by width; `Column` stacks them. */
enum class EUnrealCanvasFaceAxis : uint8
{
	Row,
	Column,
};

/** What a layout leaf displays. Ids are node ids for Node/Trigger and pin ids for Preview. */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceTileRef
{
	EUnrealCanvasFaceRefKind Kind = EUnrealCanvasFaceRefKind::Node;
	FString Id;

	/** Kind-prefixed, so a node's viewer tile and its trigger tile never alias on the same node id. */
	FString Key() const;

	/** CASE-SENSITIVE on the id, which FString's own `==` is not. Ids come from a JavaScript writer
	 *  where they are compared with `===`, so two ids differing only in case are two different tiles
	 *  there and have to stay two here -- the same trap that silently ate a field on load and put 51
	 *  canvases into read-only (see FUnrealCanvasBoardDoc::FindUnrepresentableFields). Cheap to get right
	 *  once, invisible if got wrong. */
	bool operator==(const FUnrealCanvasFaceTileRef& Other) const
	{
		return Kind == Other.Kind && Id.Equals(Other.Id, ESearchCase::CaseSensitive);
	}
	bool operator!=(const FUnrealCanvasFaceTileRef& Other) const { return !(*this == Other); }
};

struct FUnrealCanvasFaceLayoutNode;

/** One child of a split, with its share of the split axis. */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceChild
{
	float Weight = 1.f;
	TSharedPtr<FUnrealCanvasFaceLayoutNode> Node;
};

/** A node of the layout tree: either a leaf holding one tile ref, or a split holding children. */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceLayoutNode
{
	bool bLeaf = false;

	/** Leaf only. */
	FUnrealCanvasFaceTileRef Ref;

	/** Split only. */
	EUnrealCanvasFaceAxis Direction = EUnrealCanvasFaceAxis::Column;
	TArray<FUnrealCanvasFaceChild> Children;

	static TSharedPtr<FUnrealCanvasFaceLayoutNode> MakeLeaf(const FUnrealCanvasFaceTileRef& InRef);

	/** Parses one `faceLayout` node. Returns null for anything malformed, so a damaged layout reads
	 *  as "no face" rather than as a half-built tree. */
	static TSharedPtr<FUnrealCanvasFaceLayoutNode> FromJson(const TSharedPtr<FJsonValue>& Value);

	/**
	 * Writes the tree back in the web's `faceLayout` shape, for a designer that has to store what it
	 * authored. Null in, null out -- an emptied face stores an explicit JSON null, and that null is
	 * what keeps the workflow marked as authored (see FromNodeJson).
	 *
	 * NOT a byte-for-byte inverse of FromJson, and deliberately: the reader canonicalises (a
	 * one-child split collapses to its child, a malformed child is dropped), so a damaged document
	 * comes back repaired rather than preserved. It IS a fixpoint after one pass, which is the
	 * property that matters -- opening and saving a face twice changes nothing the second time.
	 */
	static TSharedPtr<FJsonValue> ToJson(const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Node);

	/** Every leaf ref, depth-first in reading order. */
	void CollectLeafRefs(TArray<FUnrealCanvasFaceTileRef>& Out) const;
};

/**
 * One `exposedNodes` entry: an inner node surfaced on the face, plus how its tile is sized.
 *
 * Sizes are per-axis and optional, and that is the whole sizing model: a set axis is a HARD px
 * target the tile neither grows past nor shrinks below, and an unset axis fills. Nothing else here
 * decides size, which is why the solver can answer "how big will this tile be" without measuring.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceTile
{
	FString NodeId;

	/** Author's override for the tile's label. Empty means fall back to the inner node's name. */
	FString Label;

	/** `role: "input"` -- the user fills this tile. Otherwise it is a viewer showing a result. */
	bool bInputRole = false;

	/** Carries a "Generate" button. Stored as a flag on a viewer entry for storage back-compat, so an
	 *  older reader degrades it to a plain result tile rather than losing it. */
	bool bTrigger = false;

	/** Trigger with no result surface: the button IS the tile, and there is no Node leaf. */
	bool bTriggerOnly = false;

	bool bHideLabel = false;

	/**
	 * True when the entry carries a `gridPosition`.
	 *
	 * Placement predates the split tree and is no longer where a tile SITS, but it is still what
	 * marks an entry as being on the face at all -- an unplaced entry is exposed-but-not-shown, and
	 * the runtime face filters on exactly this.
	 */
	bool bPlaced = false;

	/** Legacy grid placement, used only to migrate a workflow that was never authored in the designer. */
	int32 GridRow = 0;
	int32 GridCol = 0;
	int32 GridRowSpan = 1;
	int32 GridColSpan = 1;

	/** `tile.width` / `tile.height`: the Node leaf's fixed px per axis. Unset means fill. */
	TOptional<float> Width;
	TOptional<float> Height;

	/** `triggerTile.width` / `.height`: the Trigger leaf's sizes, independent of the tile's. */
	TOptional<float> TriggerWidth;
	TOptional<float> TriggerHeight;

	/**
	 * `tile.control`: the author's presentation override for an INPUT tile's editor.
	 *
	 * One field serving two families, because a tile's output type decides which values apply and the
	 * two sets can therefore never collide: numeric tiles read `"input"` (a number field, the default)
	 * and `"slider"` (a range using Min/Max/Step below); choice tiles read `"segmented"` and
	 * `"dropdown"`, with absent meaning "auto" -- the option picker's own count rule.
	 *
	 * Kept as the raw string rather than parsed to an enum: it is a presentation HINT, an unrecognised
	 * value must degrade to the default rather than to an error, and a widget that does not implement a
	 * style should be free to ignore it without this layer having taken a position.
	 */
	FString Control;

	/** `tile.min` / `.max` / `.step`: the range for a `control: "slider"` tile. Unset falls back to the
	 *  resolved param spec's own bounds -- these are the author's OVERRIDE, not the definition. */
	TOptional<double> Min;
	TOptional<double> Max;
	TOptional<double> Step;

	/** `tile.hintText`: placeholder for an empty text input tile. Absent leaves the control's own
	 *  placeholder (the resolved spec's, then the generic prompt). */
	FString HintText;

	/** The leaves this entry owns -- its tile unless trigger-only, plus its button when flagged. */
	void CollectOwnedRefs(TArray<FUnrealCanvasFaceTileRef>& Out) const;
};

/**
 * The gap between two adjacent children of a split -- where a designer puts a resize grip.
 *
 * The web never computes this: its dividers ARE the gaps, in-flow flex items of exactly `gap` px,
 * so the browser positions them and the geometry is free. A solver-arranged face has no flow to put
 * a widget into, so the gaps come out of the same walk that places the leaves. Deriving them
 * anywhere else would be a second implementation of the arrangement, which is the mistake
 * SUnrealCanvasFacePanel exists to have already stopped making.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceDivider
{
	/** Child indices from the root to the SPLIT this divider belongs to -- what SetWeightsAtPath takes. */
	TArray<int32> Path;

	/** The divider sits between children `Index` and `Index + 1`. */
	int32 Index = 0;

	/** The split's direction: Row means the children sit side by side, so the grip drags on X. */
	EUnrealCanvasFaceAxis Axis = EUnrealCanvasFaceAxis::Row;

	/** The gap itself, in the same space as the leaf rects: `Gap` thick along the axis, spanning the
	 *  split across it. */
	FBox2f Rect;

	/** The split's extent along its own axis. A drag converts pointer px to weight against this, so it
	 *  has to be the container's size and not the face's. */
	float SplitExtent = 0.f;

	/** The split's current child weights, in order -- the array DividerWeights shifts. */
	TArray<float> Weights;

	/**
	 * False when either neighbour is a fixed leaf along the axis.
	 *
	 * The web's rule (`WorkflowFaceLayout.tsx`: `fixedInfos[i-1] || fixedInfos[i]` renders an inert
	 * spacer instead of a grip). A fixed slot has no weight to shift, and the tile's own edge handles
	 * already sit on that exact boundary -- a grip there would be a third handle over the same edge.
	 */
	bool bAdjustable = true;
};

/** Everything a designer needs to place a face: where the tiles go, and where the seams between them
 *  are. Both fall out of one walk, which is the only reason the two can never disagree. */
struct UNREALCANVASCLIENT_API FUnrealCanvasFaceArrangement
{
	TMap<FString, FBox2f> LeafRects;
	TArray<FUnrealCanvasFaceDivider> Dividers;
};

/**
 * A workflow node's face, read from the node's params.
 *
 * `IsValid()` is the question the node body asks: false means this node has nothing to draw as a
 * face and should fall back to its own result (or to the workflow's name).
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasFace
{
	/** `subgraphId` -- the canvas holding the inner nodes the tiles point at. */
	FString ChildCanvasId;

	TArray<FUnrealCanvasFaceTile> Tiles;

	/** `exposedInputPreviews[].pinId`, in document order. */
	TArray<FString> PreviewPinIds;

	/** The resolved tree: the authored `faceLayout`, or one migrated from grid placement. */
	TSharedPtr<FUnrealCanvasFaceLayoutNode> Layout;

	bool IsValid() const { return Layout.IsValid() && (HasPlacedTiles() || PreviewPinIds.Num() > 0); }
	bool HasPlacedTiles() const;

	/** The entry for a node id, or null. Only PLACED entries are found -- see FUnrealCanvasFaceTile::bPlaced.
	 *  This is the CONTENT question ("does this leaf have a tile to draw"), not the sizing one. */
	const FUnrealCanvasFaceTile* FindPlacedTile(const FString& NodeId) const;

	/** The entry for a node id regardless of placement. Sizing reads through this rather than through
	 *  FindPlacedTile because the web's `fixedLeafSizeFor` is built over the WHOLE `exposedNodes` array:
	 *  once a layout names a leaf, the leaf is on the face and its authored px applies whether or not the
	 *  entry still carries the legacy placement. Filtering here would silently turn such a tile into a
	 *  filling one and reflow every sibling around it. */
	const FUnrealCanvasFaceTile* FindTile(const FString& NodeId) const;

	/**
	 * Reads a face off a canvas node's JSON.
	 *
	 * Never fails: a node with no face params comes back with an invalid face, which is exactly what
	 * every non-workflow node should produce. Nothing here asks what KIND the node is -- a face is a
	 * property of the document, so any node that grows one renders it with no change here.
	 */
	static FUnrealCanvasFace FromNodeJson(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * Reads a face off the params object itself, for a holder that is not a web canvas node.
	 *
	 * The same reader, entered one level down. A Canvas container stores these params as their own
	 * field rather than inside a `params` blob it does not otherwise have, and wrapping them back up in
	 * a synthetic node object just to unwrap them here would be a second shape for one thing --
	 * the shape that then has to be remembered at every call site, and got wrong at one of them.
	 *
	 * `FromNodeJson` is this, plus the `params` lookup. Note what does NOT move down here: the
	 * absent-versus-null rule on `faceLayout` (see the comment at the end of the implementation) is
	 * part of reading the params, so both entry points get it and neither can drift from the other.
	 */
	static FUnrealCanvasFace FromParamsJson(const TSharedPtr<FJsonObject>& Params);

	/** The same, from the params object's serialised text. Empty or unparseable reads as no face, which
	 *  is what an un-authored container holds. */
	static FUnrealCanvasFace FromParamsString(const FString& ParamsJson);

	// ── Solver ───────────────────────────────────────────────────────────────
	// Mirrors faceLayout.ts. Keep the two in step: this is what lets a face authored in the web UI
	// render at the same proportions here, and what lets non-drawing code predict a tile's size.

	/** The leaf's hard px target along an axis, or unset when it fills. Previews always fill. */
	TOptional<float> FixedLeafSize(const FUnrealCanvasFaceTileRef& Ref, EUnrealCanvasFaceAxis Axis) const;

	/**
	 * The extent a subtree REQUIRES along an axis, driven entirely by fixed leaves (fill leaves
	 * contribute nothing -- they can squeeze to zero). Along the split's own axis targets accumulate,
	 * plus the gaps between children; across it the largest child wins.
	 *
	 * The gaps count only when a child under them demands something: a split that can squeeze to
	 * nothing requires nothing, seams included.
	 *
	 * PAIRED WITH THE WEB, and it has to stay paired. This mirrored the web's unconditional
	 * `Gap * (n-1)` for exactly as long as the web had it, because a solver that is 8px per nested
	 * split away from the browser is worse than one that is faithfully wrong. `MinSize > 0` is the
	 * test both sides use for "this subtree carries fixed content", so charging for empty seams also
	 * gave the web's `faceFixedDemand` a phantom resize floor on 21 corpus axes and cost
	 * `faceLayoutLeafBoxes` an entire grow share. Fixed in `src/lib/workflows/faceLayout.ts`
	 * (the web frontend repo) and here in the same breath; `scripts/slate-drive/face-layout-check.mjs` is the
	 * gate that says they still agree -- run it against a `UNREALCANVAS_FACE_DUMP` after touching either.
	 */
	float MinSize(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis, float Gap) const;

	/** Whether a subtree can USE extra space along an axis: true iff some leaf under it fills that
	 *  axis. An all-fixed subtree cannot, so free space has to flow to a fill sibling instead of
	 *  pooling as emptiness inside it. */
	bool CanGrow(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis) const;

	/** The px a subtree's slot should be pinned to, or unset to stretch. A subtree that can neither
	 *  grow nor shrink has a fully determined extent, so its slot is sized to exactly that -- which is
	 *  what makes a tile's border hug its contents instead of floating in dead space. */
	TOptional<float> PinnedExtent(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis, float Gap) const;

	/** The smallest face box that fits every fixed tile, including the root's inset on both sides.
	 *  Zero on an axis with no fixed content, so a caller can fold it into a floor unconditionally. */
	FVector2f FixedDemand(float Gap) const;

	/**
	 * Per-axis scale-to-fit for a face drawn into Width x Height. 1 on an axis that has any fill tile,
	 * and Avail/PinnedExtent on an axis where EVERY tile is fixed.
	 *
	 * An all-fixed axis has nothing that can absorb the leftover space, so holding the authored pixels
	 * would strand it as dead space against the node's edge; scaling keeps the authored proportions and
	 * fills the body. Because such an axis is fixed all the way down, every term along it -- each target
	 * and each gap -- scales by this one factor, which is why the widget can apply it at the point of use
	 * and still land on exactly the boxes SolveLeafBoxes reports.
	 *
	 * (The web writes the same rule as `availW / rootPinW` guarded by a truthiness test. A body narrower
	 * than its own inset makes that negative, i.e. a mirrored transform; here it clamps to 1 instead --
	 * that is a rendering bug in the source, not a behaviour worth reproducing.)
	 */
	FVector2f ScaleToFit(float Width, float Height, float Gap) const;

	/**
	 * Solves every leaf's rendered rect -- offset AND size -- for a face laid into Width x Height,
	 * scale-to-fit included. Rects are in the coordinate space of that same box, with the face's inset
	 * already applied, so a caller hands over the whole body and arranges from these directly: one place
	 * decides the inset, and it is the place that also decides the gaps.
	 *
	 * This is the ONE layout implementation. The widget positions its leaves from these rects rather
	 * than rebuilding the arrangement out of nested SHorizontalBox/SVerticalBox slots, because that
	 * mirror was a second implementation of the same rules and the two disagreed exactly where it
	 * mattered: an OVER-CONSTRAINED face, whose fixed content exceeds the body it is drawn into.
	 * There the web (and this solver) collapse the fill leaves to zero and let the fixed ones
	 * overflow, while Slate's box panels floor a slot at its content's desired size -- a real corpus
	 * face rendered a 0px leaf at 39px, pushing 513px of tiles through a 386px body. 3 of the 33
	 * corpus faces have such a leaf. Arranging from the solved rects makes that divergence
	 * unrepresentable rather than fixed.
	 */
	TMap<FString, FBox2f> SolveLeafRects(float Width, float Height, float Gap) const;

	/**
	 * SolveLeafRects plus the seams between siblings -- the whole arrangement, from one walk.
	 *
	 * A renderer only needs the leaves; a DESIGNER needs the gaps too, because that is where a resize
	 * grip lives. They come out of the same traversal so that a grip cannot end up on a boundary the
	 * tiles are not actually drawn at. `SolveLeafRects` is this, minus the dividers.
	 */
	FUnrealCanvasFaceArrangement SolveArrangement(float Width, float Height, float Gap) const;

	/**
	 * Solves every leaf's rendered box for a face laid into Width x Height, scale-to-fit included.
	 *
	 * The sizes of SolveLeafRects, for callers that only measure -- a tile can be sized (to pick a
	 * preview mip) without being placed -- and the assertion surface the corpus gate compares
	 * against the web's own layout code.
	 *
	 * Mirrors the web's RENDERER (`WorkflowFaceLayout.tsx`'s `LayoutNode` flex), not its
	 * `faceLayoutLeafBoxes` predictor, and the two do not agree. The renderer gives a subtree flex
	 * `${grow} ${fixedAlong?0:1} ${childTarget}px` -- basis AND grow, additively -- while the
	 * predictor makes them exclusive (`targets[i] > 0 ? targets[i] : growShare`). Two shapes hit
	 * that: a split child holding a fixed tile *and* a fill tile (on screen it claims room for the
	 * fixed one and still grows for the other; the predictor stops at the fixed one), and -- a
	 * separate root cause -- any multi-child split at all, because MinSize's gap term makes
	 * `childTarget` nonzero with no fixed tile anywhere under it. Both are common: over the 283-canvas
	 * corpus (33 faces) the first shape is in 12 faces, the second in 16, and 22 faces come out
	 * numerically different between the two models -- worst case 548px on one tile.
	 * The renderer is what the user sees, so it is what this reproduces. (Same reason a fixed leaf reports exactly its
	 * authored px -- times ScaleToFit -- rather than the web predictor's `Math.max(handed, fixed)`: on
	 * the canvas the renderer pins BOTH axes of a fixed leaf, so the space it was handed is not its size.
	 * The predictor omits the scale too, and the designer, which is where it is used, does not scale.)
	 */
	TMap<FString, FVector2f> SolveLeafBoxes(float Width, float Height, float Gap) const;
};

namespace UnrealCanvasFace
{
	/** Gap between sibling tiles, and the face's own inset from the body edge on all four sides.
	 *  One constant so the renderer and the fixed-demand arithmetic cannot disagree about geometry. */
	static constexpr float TileGap = 8.f;
}
