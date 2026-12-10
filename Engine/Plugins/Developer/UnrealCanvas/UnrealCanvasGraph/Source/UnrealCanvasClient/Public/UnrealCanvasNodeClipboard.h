// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;

/**
 * Copy, cut, paste and duplicate: what a selection of nodes becomes, and where the copies land.
 *
 * Duplicate is not a separate feature here, it is a paste of a payload nobody put on the clipboard.
 * That is deliberate and it is the reason this module exists rather than two command handlers: the
 * two gestures differ only in where the payload comes from and where the anchor sits, and every
 * other rule -- which fields a copy sheds, which pin ids get re-minted, which edges survive, where a
 * cluster goes when it would land on top of what it was copied from -- is identical. Written twice,
 * they would agree for about a week.
 *
 * The clipboard is IN-PROCESS, matching the web UI, which keeps its node clipboard in a module
 * variable (`useUndoRedo.ts`) and puts only a marker string on the OS clipboard. Two reasons, and
 * the second is the load-bearing one. A Unreal Canvas node payload on the OS clipboard would destroy
 * whatever text the user had there, for a paste only Unreal Canvas can consume. And it would buy nothing
 * across clients even so: the web reads its own module variable and never the OS clipboard, so
 * copy-in-Slate/paste-in-web needs a change on the other side before a serialiser here does
 * anything at all. Named as a gap rather than pre-built -- FPayload is plain JSON objects, so a
 * serialiser is an afternoon when someone asks for it.
 *
 * Headless (no Slate, no EdGraph), so the placement and re-minting rules are testable without an
 * editor and the widget layer cannot grow a second copy of them.
 */
namespace UnrealCanvasNodeClipboard
{
	/**
	 * A copied selection: the node entries, and the edges with BOTH ends inside it.
	 *
	 * Deep copies of the document's objects, not the document's own pointers. A shallow payload would
	 * be a live view of nodes the user is still editing -- edit a node after copying it and the paste
	 * would produce the edited version, or worse, delete it and the payload would hold objects
	 * nothing else references while the ids inside it name nodes that are gone.
	 */
	struct FPayload
	{
		/** Node entries in document order. */
		TArray<TSharedPtr<FJsonObject>> Nodes;

		/** Edges whose source AND target are both in Nodes. An edge from outside the selection is not
		 *  copied -- see the bakeSeveredInputs gap in Paste's comment. */
		TArray<TSharedPtr<FJsonObject>> Edges;

		/** Canvas the selection came from. Not used to place anything; carried so a paste can tell a
		 *  same-canvas paste from a cross-canvas one, which is what the unported severed-input bake
		 *  and frame-capture rules both key off. */
		FString CanvasId;

		bool IsValid() const { return Nodes.Num() > 0; }
	};

	/**
	 * Deep-copy the named nodes and their internal edges out of a document.
	 *
	 * Ignores ids the document does not have rather than failing, because the caller's selection can
	 * outlive a node (a delete and a copy in the same frame), and a copy that silently omits a node
	 * that no longer exists is the same answer as a copy taken a moment later.
	 */
	UNREALCANVASCLIENT_API FPayload Gather(const FUnrealCanvasBoardDoc& Doc, const TSet<FString>& NodeIds);

	/** A wire the caller should make in the graph, in NEW ids. */
	struct FLink
	{
		FString SourceNodeId;
		FString SourcePinId;
		FString TargetNodeId;
		FString TargetPinId;

		bool operator==(const FLink& Other) const
		{
			return SourceNodeId == Other.SourceNodeId && SourcePinId == Other.SourcePinId
				&& TargetNodeId == Other.TargetNodeId && TargetPinId == Other.TargetPinId;
		}
	};

	/** One node the paste produced, and the node it was copied from. */
	struct FPastedNode
	{
		/** Ready for UnrealCanvasBoardEdits::InsertNode. */
		TSharedPtr<FJsonObject> NodeJson;

		/** Id in the payload. For a caller that has to map a selection across the paste. */
		FString SourceNodeId;

		/** Freshly minted id, which is also NodeJson's `id`. */
		FString NodeId;
	};

	/** What a paste produced. */
	struct FPasteResult
	{
		TArray<FPastedNode> Nodes;

		/**
		 * Wires between the pasted nodes, as links to MAKE rather than edge JSON to insert.
		 *
		 * The document's edge writer is UnrealCanvasBoardEdits::SetPinEdges, which reconciles a whole input
		 * pin, mints edge ids and appends in the order the web appends. Handing back edge objects here
		 * would mean a second thing that writes `edges[]`, with its own opinion on all three -- so this
		 * hands back the user's intent and lets the one edge writer express it.
		 */
		TArray<FLink> Links;

		/** User-facing reasons some nodes were not pasted, deduplicated. A non-empty Refusals with a
		 *  non-empty Nodes is the normal partial case: the rest of the selection pasted fine. */
		TArray<FText> Refusals;

		/** Where the cluster's bounding-box top-left was placed. Reported so a test or a debug channel
		 *  can see WHICH placement rule fired without re-deriving it from node positions. */
		FIntPoint Anchor = FIntPoint::ZeroValue;

		bool IsValid() const { return Nodes.Num() > 0; }
	};

	/**
	 * Re-mint a payload for insertion into DestDoc, placing it near Cursor.
	 *
	 * Does not touch the document. The caller opens a transaction and applies the result, which is
	 * what keeps this testable and what lets duplicate and paste share it.
	 *
	 * `DestDoc` is read for two things: the neighbours the reroute probe has to avoid, and (through
	 * the payload's CanvasId) whether this is a same-canvas paste.
	 *
	 * **An unset `Cursor` means "beside the source" and is the whole of what makes duplicate a
	 * different gesture from paste.** With a cursor, the web's rules apply verbatim: nudge by
	 * PasteMargin, and if the cluster would land on what it was copied from, reroute it PlaceGap
	 * right or below -- and if neither is free, accept landing on top, because a paste that jumps
	 * somewhere far from where the user pointed is worse. Without a cursor there is no pointed-at
	 * place to honour and that last fallback becomes actively wrong: an invisible copy exactly over
	 * its original is the one outcome a user cannot see happened. So duplicate asks for the
	 * right-of-source slot directly, unconditionally, and never probes -- it may overlap a
	 * *neighbour*, which is what every EdGraph's Ctrl+D does, but never its own source.
	 *
	 * **Container nodes are refused**, one refusal per distinct message, and the rest of the selection
	 * still pastes. The reason is UnrealCanvasNodeMint::Reminted's and it is a real gap: a copied container
	 * has to bring its child canvas tree with it, deep-copied under fresh canvas ids, or the copy and
	 * the original share one interior and every edit to either lands on both. Closing it needs a
	 * create-a-canvas capability that no layer between here and the container interface has yet.
	 *
	 * Three more rules the web applies and this does not, each named because the rule is genuinely
	 * absent rather than skipped:
	 *  - `bakeSeveredInputs`: a copy carries only edges internal to the selection, so a
	 *    pasted node loses whatever an unselected upstream node was feeding it. The web snapshots
	 *    those values onto the clone so its cache key survives and a forced re-run still has the
	 *    inherited prompt or image. Here the pasted node simply has an unconnected input.
	 *  - `relocatePastedResults`: results are content-addressed blobs, so a duplicate naming the
	 *    original's files is one file with the same content on both rather than two owners -- but the
	 *    cache INDEX entries are per-canvas paths, and the web copies them out-of-band so a storage
	 *    sweep of the original cannot orphan the copy.
	 *  - the surface pin policy (`applyPastePinPolicy`): a canvas surface lands nodes pinless and
	 *    drops top-level wires. The manifest's `surfaces` block publishes only styling, so this client
	 *    cannot know which surfaces those are.
	 */
	UNREALCANVASCLIENT_API FPasteResult Paste(
		const FPayload& Payload,
		const FUnrealCanvasBoardDoc& DestDoc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		TOptional<FIntPoint> Cursor);

	/**
	 * The one clipboard, module-scoped.
	 *
	 * Here rather than on the graph widget because it has to outlive one: copy in a canvas, close the
	 * tab, open another, paste. A widget-owned clipboard would lose the payload at exactly the moment
	 * a user is most likely to want it.
	 */
	UNREALCANVASCLIENT_API void Set(FPayload Payload);
	UNREALCANVASCLIENT_API const FPayload& Get();

	/**
	 * Diagonal nudge from the cursor to the pasted cluster's top-left, and the gap used when the
	 * cluster has to be rerouted off the source it would land on.
	 *
	 * Both are the web's own constants (`clonePastedNodes.PASTE_MARGIN`, `frameContainment.PLACE_GAP`)
	 * and are exposed so tests assert against the value rather than baking a literal, exactly as the
	 * web's do.
	 */
	constexpr int32 PasteMargin = 10;
	constexpr int32 PlaceGap = 32;
}
