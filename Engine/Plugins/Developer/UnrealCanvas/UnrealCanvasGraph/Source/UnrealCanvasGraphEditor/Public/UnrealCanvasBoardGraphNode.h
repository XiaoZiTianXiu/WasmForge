// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "UnrealCanvasNodeRunState.h"

#include "UnrealCanvasBoardGraphNode.generated.h"

class FJsonObject;
class FJsonValue;
struct FUnrealCanvasNodeKind;

/**
 * One Unreal Canvas node, as an EdGraph node.
 *
 * This is a *view* of an entry in the canvas document's `nodes` array, not a copy of it. The node
 * holds the live `TSharedPtr<FJsonObject>` from the parsed document, so an edit made here is an
 * edit to the document, and every field this editor does not model stays exactly where it was.
 * That is the whole round-trip contract, made structural rather than remembered.
 *
 * The pin surface comes from the node's own `pins` array, NOT from the kind's default pin surface
 * in the manifest. Real Unreal Canvas nodes grow pins at runtime -- bundle ports mint one pin per
 * connected reference, container nodes derive theirs from the child canvas -- so the node's own
 * list is the only accurate answer. The manifest supplies display facts (label, colours) that the
 * node itself does not carry.
 */
UCLASS()
class UNREALCANVASGRAPHEDITOR_API UUnrealCanvasBoardGraphNode : public UEdGraphNode
{
	GENERATED_BODY()

public:
	/**
	 * Adopt one entry of the document's `nodes` array and build the pin surface from it.
	 *
	 * KindDef may be null: a canvas can legitimately contain a kind this build's manifest does not
	 * name (older server, newer canvas). Such a node still renders, with its raw kind as the
	 * subtitle, because a node the user can see and reason about beats a node that vanished.
	 */
	void InitFromJson(const TSharedPtr<FJsonObject>& InNodeJson, const FUnrealCanvasNodeKind* KindDef);

	/** The Unreal Canvas node id (`nodes[].id`). Stable across saves; this is what edges reference. */
	const FString& GetUnrealCanvasNodeId() const { return UnrealCanvasNodeId; }

	/** The raw `kind` string, whether or not the manifest knows it. */
	FName GetUnrealCanvasKind() const { return UnrealCanvasKind; }

	/** True when the manifest did not name this kind. Rendered, but flagged. */
	bool IsUnknownKind() const { return bUnknownKind; }

	/** The live document sub-object this node views. Never null after InitFromJson. */
	const TSharedPtr<FJsonObject>& GetNodeJson() const { return NodeJson; }

	/** Find a pin by its Unreal Canvas pin id (`pins[].id`), which is what edges reference. Null if absent
	 *  -- dangling edge endpoints are a real condition in real canvases, not an assertion failure. */
	UEdGraphPin* FindPinByUnrealCanvasId(const FString& PinId) const;

	/** The canvas this node belongs to, from the graph's document. Empty only if the node outlives its
	 *  graph. Node ids are unique within a canvas, so nothing about a run can be keyed without it. */
	FString GetCanvasId() const;

	/**
	 * What this node is doing: the live run if one is being tracked, else what the document recorded.
	 *
	 * One expression rather than two code paths (`live ? live : document`), so a simulated run, a real
	 * coordinator run and a week-old failure read back through exactly the same renderer.
	 */
	FUnrealCanvasNodeRunState GetRunState() const;

	/** The child canvas this node contains, or empty. Resolved once at init through
	 *  UnrealCanvasChildCanvas::ResolveLiveId, the single authority for the question. */
	const FString& GetChildCanvasId() const { return ChildCanvasId; }

	/** True when something inside this node's subgraph is running, at any depth. O(1): the run store
	 *  counts each running node against every canvas on its ancestor path, so this answers without a
	 *  single child document being loaded (they are fetched lazily -- walking them would be a fetch
	 *  storm for a chip). */
	bool IsChildRunning() const;

	/**
	 * Busy, counting the subgraph.
	 *
	 * The container case is not a nicety: a workflow node's own status stays idle for the whole run
	 * while the nodes inside it work, so a container gated on its own status alone would sit inert
	 * through the only thing the user is waiting for. Mirrors the web's `effectiveRunning`.
	 */
	bool IsEffectivelyRunning() const;

	/** When the work being shown started, in Unix-epoch ms: this node's own run, else the earliest run
	 *  inside its subgraph. 0 when unknown, which must draw no timer rather than "0:00". */
	double GetEffectiveRunStartedAtMs() const;

	/**
	 * Push NodePosX/Y into the document and schedule the write. Returns true if anything changed.
	 *
	 * Lives on the node rather than in the widget because two callers need it and only one of them is a
	 * widget: a finished drag (SUnrealCanvasNode::MoveTo, once per node, inside the engine's own transaction)
	 * and an undo (PostEditUndo, where the transaction buffer has already restored NodePosX/Y and the
	 * document is the thing that has not heard about it). Putting it here is also what keeps the widget
	 * from knowing about documents and save queues at all.
	 */
	bool CommitPositionToDocument();

	/**
	 * Push NodeWidth/NodeHeight into the document and schedule the write. Returns true if it changed.
	 *
	 * The size twin of CommitPositionToDocument, with the same two callers -- a finished drag and an
	 * undo -- and one difference worth stating: a resize is committed on mouse UP rather than per step.
	 * SGraphNodeResizable calls ResizeNode on every snap increment of the drag, so committing there
	 * would put a document edit and a queued PUT behind every 16 pixels of a gesture that has not
	 * finished happening yet.
	 */
	bool CommitSizeToDocument();

	/**
	 * Push NodeName into the document and schedule the write. Returns true if it changed.
	 *
	 * The third of the commit trio, and it exists for exactly the reason the other two do: undo. The
	 * name is held in a UPROPERTY so the transaction buffer carries it for free -- the same trick
	 * NodePosX/Y and NodeWidth/NodeHeight use, and a much cheaper one than the serialised-snapshot
	 * dance params needed -- which leaves the document as the only thing that has not heard about the
	 * undo. Its two callers are the same pair: a finished edit (through SetNameInDocument) and
	 * PostEditUndo.
	 */
	bool CommitNameToDocument();

	/**
	 * Rename the node inside a transaction, and schedule the save. True when the document changed.
	 *
	 * Refuses an empty name, matching the web (`NodeFloatingLabel.tsx` commits only a non-empty trim):
	 * a user who clears the box and presses Enter meant to cancel, and clearing the key is a different
	 * intention that no UI offers. An undo BACK to a name that was never set does clear the key, which
	 * is why UnrealCanvasBoardEdits::SetNodeName can express what this refuses.
	 *
	 * Divergence from the web, recorded rather than papered over: the web's `renameNode` also stamps
	 * `identity.modifiedAt`/`modifiedBy`, and Slate has no user identity to write. Inventing one would
	 * put a wrong author on the record; omitting it leaves the previous stamp standing, which is at
	 * least not a false claim.
	 */
	bool SetNameInDocument(const FString& NewName);

	/**
	 * Write one param into the document inside a transaction, and schedule the save.
	 *
	 * Returns true when the document changed; false for a no-op edit, a stale graph or a document that
	 * cannot be saved -- the same three refusals as CommitPositionToDocument, for the same reasons.
	 * A null `Value` clears the key (see UnrealCanvasBoardEdits::SetNodeParam on why that is not JSON null).
	 *
	 * Undo needs help here in a way node positions did not. `NodePosX/Y` are UPROPERTYs, so the
	 * transaction buffer restores them for free and PostEditUndo only has to push them back down. Params
	 * live in a `TSharedPtr<FJsonObject>` the transaction system cannot see at all, so this records the
	 * node's params as a serialised string in a UPROPERTY (ParamsSnapshot) before each edit, and undo
	 * replays that whole object back into the document.
	 *
	 * The cost of that choice, stated because it is real: an undo replaces the node's params wholesale,
	 * so it would also revert a param some *other* writer changed in between. Nothing in this editor
	 * writes params from anywhere else today, the window is a user's undo keystroke, and redo puts it
	 * back -- but if a background writer ever does touch params, this becomes per-key undo instead.
	 */
	bool SetParamInDocument(const FString& Key, const TSharedPtr<FJsonValue>& Value, const FText& TransactionLabel);

	/** This node's `params` as the document holds them now, or null when it has none. */
	TSharedPtr<FJsonObject> GetParams() const;

	/**
	 * Take this node out of the document, along with every edge touching it, and remember where it was.
	 *
	 * The graph half of a delete is the caller's (`DestroyNode`, inside the graph's structure edit); this
	 * is only the document half, so that the two can be sequenced by whoever owns the transaction.
	 */
	bool RemoveFromDocument();

	/** Put this node back in the document at the index RemoveFromDocument recorded. The undo half. */
	bool RestoreToDocument();

	/**
	 * Grow the pin surface by one: create the EdGraph pin AND append the entry to the document.
	 *
	 * Unreal Canvas nodes grow pins at runtime -- a bundle receptacle absorbing a second reference mints a
	 * member pin (UnrealCanvasBundlePorts::GrowMember) -- and this is how that arrives without rebuilding the
	 * graph, which would destroy the widget mid-gesture and take the drag with it.
	 *
	 * The caller must already hold a transaction and have Modify()'d this node, for the same reason every
	 * other write here does: PinsSnapshot is the only representation of the pin array undo can restore,
	 * and Modify() is what captures its pre-edit value.
	 *
	 * Returns the new pin, or null when the graph cannot be edited or the entry has no usable id.
	 */
	UEdGraphPin* AddPinFromJson(const TSharedPtr<FJsonObject>& PinObject, const FUnrealCanvasNodeKind* KindDef);

	/**
	 * Bring the pin surface in line with the model this node is currently set to. Returns the number of
	 * pins added or removed, so the caller knows whether the graph has to be told anything.
	 *
	 * A generator's inputs are a property of its SCHEMA, not of its kind -- a videoGenerator on Ray 3 has
	 * `start_frame`/`end_frame`, the same node on Ray 3.2 has those plus `source_video` and a keyframe
	 * family, and only in the modes that declare them. So a model change that left the pins alone would
	 * leave the user wiring into inputs the provider never reads. What to add and drop is decided
	 * headlessly by UnrealCanvasSchemaPins::PlanForSchema (which also explains why a WIRED pin the new model
	 * does not declare is kept rather than severed); this is only the EdGraph and document half.
	 *
	 * Called for EVERY param write rather than only for the model key, which is not laziness: a schema's
	 * pins are `visibleIf`-gated on other params too (Luma's `lumaVideoMode` decides whether `start_frame`
	 * exists at all), so gating this on the model key would reconcile half the cases and no more. It is a
	 * no-op for the overwhelming majority of writes.
	 *
	 * The caller must already hold a transaction and have Modify()'d this node -- same contract as
	 * AddPinFromJson, and for the same reason: PinsSnapshot is the only thing undo can carry.
	 */
	int32 ReconcileSchemaPins();

	// ── UEdGraphNode ─────────────────────────────────────────────────────────
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	/**
	 * Deletable, and duplicable unless this is a container kind.
	 *
	 * The container exception matches what UnrealCanvasNodeMint::Reminted refuses, deliberately and not just
	 * as caution: duplicating a container means duplicating the canvas tree it points at, or the copy
	 * and the original share one interior and every edit to either lands on both. Gated on the KIND's
	 * claim rather than on whether this node's document happens to name a child canvas, because
	 * `Reminted` gates on the kind -- a menu entry that is offered and then declines is worse than one
	 * that was never offered.
	 *
	 * Note what this gate does NOT decide: copy. Copying a container is harmless (it is a read), and a
	 * mixed selection pastes everything it can and reports what it could not -- so the refusal lives at
	 * paste, where the user can see which nodes arrived.
	 */
	virtual bool CanUserDeleteNode() const override { return true; }
	virtual bool CanDuplicateNode() const override { return !bContainerKind; }

	/**
	 * Renameable whenever the canvas can be written.
	 *
	 * Gated on the DOCUMENT rather than on the kind, because a name is not a capability -- every node
	 * in Unreal Canvas has one, including the ones this build has never heard of. The refusals it does honour
	 * are the same three every write path here honours: a graph the view has navigated away from, a
	 * document that failed to load, and a document that loaded lossily (the case-collision canvases,
	 * which open read-only). SGraphNode consults this for both the inline editor's read-only state and
	 * RequestRename, so a read-only canvas shows its titles and simply will not enter edit mode.
	 */
	virtual bool GetCanRenameNode() const override;

	virtual void PostEditUndo() override;

	/**
	 * Take the size the widget dragged to.
	 *
	 * UEdGraphNode::ResizeNode is an empty body -- a node is only resizable if it says what that means,
	 * which is why a Blueprint comment implements this too. Storing it in NodeWidth/NodeHeight rather
	 * than straight into the JSON is deliberate: those are UPROPERTYs, so the transaction buffer carries
	 * them across an undo for free, and the document write is then one commit at the end of the gesture
	 * (CommitSizeToDocument) instead of one per snap increment.
	 */
	virtual void ResizeNode(const FVector2f& NewSize) override;

private:
	/**
	 * Build ONE EdGraph pin from one entry of the node's `pins` array, and index it.
	 *
	 * Extracted from InitFromJson so that a pin minted after init (AddPinFromJson) is built by the same
	 * code as the pins built at load. A second reading of "what a pin entry means" is exactly how a
	 * grown member pin would end up with a subtly different type or shape from its siblings.
	 *
	 * Does NOT touch the document -- the caller decides whether this pin is being mirrored from the
	 * document or added to it.
	 */
	UEdGraphPin* CreatePinFromJson(const TSharedPtr<FJsonObject>& PinObject, const FUnrealCanvasNodeKind* KindDef);

	/**
	 * Rebuild PinsByUnrealCanvasId from the pins the node actually has right now.
	 *
	 * Needed because the index is plain C++ state that the transaction buffer cannot see, while the `Pins`
	 * array it indexes IS transacted. That asymmetry was harmless while the only pin edit was additive --
	 * an undone add leaves a stale entry that resolves to null through FEdGraphPinReference -- but a model
	 * change REMOVES pins, and undoing one brings the pin back with no entry pointing at it, so every edge
	 * and every details-panel lookup keyed on that id would answer "no such pin" on a pin the user can see.
	 */
	void RebuildPinIndex();

	/** Live pointer into the parsed document. */
	TSharedPtr<FJsonObject> NodeJson;

	FString UnrealCanvasNodeId;
	FName UnrealCanvasKind;

	/**
	 * The document's `name`, verbatim, empty when the node has none.
	 *
	 * A UPROPERTY for the same reason NodePosX/Y are: it is what makes a rename undoable at no cost.
	 * Kept RAW rather than pre-resolved against the fallback so that "unset" survives the round trip --
	 * a node with no name whose title reads "Image Generator" must not acquire `"name": "Image
	 * Generator"` the first time an undo commits it back down.
	 */
	UPROPERTY()
	FString NodeName;

	/** What the title reads when NodeName is empty: the kind's manifest label, or the bare kind for a
	 *  kind this build has never heard of. Not transacted -- it cannot change without a reload. */
	FText TitleFallback;

	/** Header colour from the manifest; the EdGraph default when the kind declares none. */
	FLinearColor TitleColor = FLinearColor(0.12f, 0.12f, 0.12f);
	bool bHasTitleColor = false;

	bool bUnknownKind = false;

	/** The kind's hasChildCanvas claim, cached at init because CanDuplicateNode is asked while a context
	 *  menu is being built and has no manifest to hand. Unknown kinds answer false: re-minting one is
	 *  already the safe direction (see UnrealCanvasNodeMint::Reminted), and refusing a kind this build has
	 *  never heard of would block duplicate on every canvas a newer server writes. */
	bool bContainerKind = false;

	/** The run state the document itself records. Parsed once: a node that failed last week keeps
	 *  saying so with no server, no coordinator and no per-frame JSON reads. */
	FUnrealCanvasNodeRunState DocumentRunState;

	/** Cached at init, because the answer cannot change without the document changing, and a container
	 *  is asked "is your subgraph busy" on every paint. */
	FString ChildCanvasId;

	/**
	 * The node's `params` object, serialised, as of the last write this node made or saw at init.
	 *
	 * A UPROPERTY purely so the transaction buffer carries it: this is the only representation of the
	 * params that undo can restore, because the params themselves live in shared JSON the transaction
	 * system does not know about. Never read as truth -- the document is truth. It is a tape, not a
	 * cache, and PostEditUndo is the only reader.
	 */
	UPROPERTY()
	FString ParamsSnapshot;

	/** Put ParamsSnapshot back into the document. The undo half of SetParamInDocument. */
	bool RestoreParamsFromSnapshot();

	/**
	 * The node's `pins` array, serialised, as of the last write this node made or saw at init.
	 *
	 * ParamsSnapshot's twin, for the same reason and with the same warning: the pins live in shared JSON
	 * the transaction system cannot see, so this string is the only thing an undo can carry. Note the
	 * EdGraph half needs no such help -- UEdGraphNode::Serialize writes its own `Pins` array
	 * (UEdGraphPin::SerializeAsOwningNode), so undo removes a grown pin from the node for free, and this
	 * is only the document catching up.
	 */
	UPROPERTY()
	FString PinsSnapshot;

	/** Put PinsSnapshot back into the document. The undo half of AddPinFromJson. */
	bool RestorePinsFromSnapshot();

	/**
	 * Where this node sat in the document's `nodes` array when it was removed, so an undo puts it back
	 * in the same place rather than at the end.
	 *
	 * A UPROPERTY for the same reason ParamsSnapshot is: the transaction buffer is the only thing that
	 * can carry a value across an undo, and this one has to survive the delete that produced it.
	 */
	UPROPERTY()
	int32 DocumentIndex = INDEX_NONE;

	/** Unreal Canvas pin id -> pin. Built once at init; edges resolve through it rather than by scanning,
	 *  because a 41-node canvas resolving 19 edges by linear scan is 800 string compares for no
	 *  reason, and a real canvas has hundreds of both. */
	TMap<FName, FEdGraphPinReference> PinsByUnrealCanvasId;
};
