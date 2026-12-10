// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasDisplaySource.h"
#include "UnrealCanvasNodeActions.h"
#include "UnrealCanvasNodeRunState.h"
#include "SGraphNodeResizable.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class SBox;
class UUnrealCanvasBoardGraphNode;

/**
 * What a node body actually resolved to, recorded by the node that built it.
 *
 * Exists so a harness can ask "did this canvas draw" of a whole canvas at once, which is the one
 * question a widget mirror cannot answer at scale: an empty body and a body still decoding look
 * identical from outside, and a body that fell through to "no viewer claims .npy" looks identical to
 * a node that has simply never run. Grouping 283 canvases by the *reason* they are blank is how a
 * display gap gets found, and none of these fields can be derived from the mirror.
 *
 * Recorded rather than recomputed. Re-deriving it in the debug channel would be a second
 * implementation of the presentation rules, and the two would agree right up until one was touched --
 * which is exactly the failure the presentation chain was centralised to prevent.
 */
struct FUnrealCanvasNodeBodyReport
{
	/** The preview factory that filled the body, or None when nothing did. `Face` for a node the
	 *  document gives a face, which is a presentation this node draws itself. */
	FName Factory;

	/** Why the body is empty, when the reason is worth telling. Empty both when something drew and
	 *  when silence is the honest answer (a node that has never run). */
	FText Reason;

	/** The result's declared output type and file extension, published only for a body that drew
	 *  nothing -- that is the case where they say which gap was hit, and on a canvas that renders
	 *  fine they would be 37 lines of noise. */
	FString OutputType;
	FString Extension;

	/** Set when the body shows a CONTAINER's inner deliverable rather than the node's own result:
	 *  the inner producer's canvas and node. Recorded because "the subgraph drew an image" and "the
	 *  subgraph drew its own image" are different facts, and only the first proves the display walk
	 *  is working -- a sweep that could not tell them apart could not measure the thing this exists
	 *  to measure. Empty for every non-container node. */
	FString DisplayCanvasId;
	FString DisplayNodeId;

	/** True once a body has been built, so "never asked" reads differently from "asked, drew
	 *  nothing". A node scrolled far off screen is still built, so this is true for every managed
	 *  node -- but a future lazily-built body would make the distinction load-bearing. */
	bool bResolved = false;
};

/**
 * One Unreal Canvas node on the graph surface.
 *
 * Two things make it a Unreal Canvas node rather than a Blueprint one, and both are structural:
 *
 * 1. **The document decides its size.** A Unreal Canvas node carries `width`/`height`, and a canvas is
 *    composed at those sizes -- a picture node the author stretched to 600px is a deliberate part
 *    of the layout, not a rendering accident. A content-sized node would reflow the whole canvas on
 *    open, which reads as "the native UI mangled my graph".
 *
 * 2. **Its body is chosen by what the result IS, never by the node's kind.** The body comes from
 *    the preview registry, so this class contains no node-kind literal and gains nothing when a
 *    kind is added to the product. That is the project's "generalize, don't specialize" rule at the
 *    one place it is most tempting to break.
 *
 * Resizable, on the same `IsEditable` the rest of the editor is gated on, and a finished resize is a
 * document edit exactly as a finished move is -- see OnMouseButtonUp. Off on a read-only canvas
 * without a second gate to remember, because `GetHitTestingBorder` answers from the same attribute.
 */
class SUnrealCanvasNode : public SGraphNodeResizable
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UUnrealCanvasBoardGraphNode* InNode);
	virtual ~SUnrealCanvasNode() override;

	//~ Begin SGraphNode Interface
	virtual void UpdateGraphNode() override;

	/**
	 * Where a finished node move becomes a document edit.
	 *
	 * `bMarkDirty` is the engine's own once-per-node commit signal, not a hint. SNodePanel does the
	 * live drag with `bMarkDirty=false`, and on mouse-up FinalizeNodeMovements puts every dragged node
	 * back where it started (still false), opens an FScopedTransaction, and re-applies the final
	 * positions with true. So this fires exactly once per node, inside a transaction the engine already
	 * owns, and never during the drag itself -- which is why a five-node drag is one save and not
	 * several hundred. Arrow-key nudges arrive the same way.
	 */
	virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override;

	/**
	 * The engine's pin widget, with one addition: a tag naming which Unreal Canvas pin it is.
	 *
	 * `UnrealCanvas.Pin.<node id>.<pin id>` -- the same shape as the node's own `UnrealCanvas.Node.<id>` tag, and for
	 * the same reason. A pin is the smallest thing in this editor a test has to aim at, and it is the one
	 * thing that cannot be located any other way: the debug channel publishes pin *counts* rather than
	 * pins (37 nodes' worth of pin objects would bury it), pin widgets carry no text, and every pin on a
	 * canvas looks identical to a widget-tree query. Without this, "drag output `image` of node A onto
	 * input `imageInput` of node B" is not expressible and wiring has no live gate at all.
	 *
	 * Deliberately not gated on a debug flag: it is metadata on a widget that already exists, costs one
	 * FName per pin, and a harness affordance that is absent unless someone remembered to switch it on is
	 * an affordance that is absent.
	 */
	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override;

	//~ End SGraphNode Interface

	//~ Begin SWidget Interface
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FReply OnPreviewMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/**
	 * Where a resize gesture gets its transaction, one step earlier than the engine gives it one.
	 *
	 * SGraphNodeResizable opens its transaction inside OnMouseMove, *after* it has already applied the
	 * first snap step -- so the first 16 pixels of every resize are outside the undo buffer, and Ctrl+Z
	 * leaves the node one step from where it started. Opening it here, into the base class's own handle,
	 * keeps that to exactly one transaction which the base class's own mouse-up still closes.
	 *
	 * Also re-syncs the widget's cached size before Super copies it into StoredUserSize/DragSize -- see
	 * SyncSizeFromNode for why it can be stale.
	 */
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Where a finished resize becomes a document edit. The size twin of MoveTo, and it commits the
	 *  position too -- see the body for why that is not redundant. */
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Keeps the widget's cached size following the node object's. See SyncSizeFromNode. */
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SWidget Interface

	/** What the last body build resolved to. Public because the debug channel is the only caller and
	 *  it holds this widget, not the node object -- see FUnrealCanvasNodeBodyReport. */
	const FUnrealCanvasNodeBodyReport& GetBodyReport() const { return BodyReport; }

	/**
	 * The two numbers that decide which gesture a drag on this node becomes: the strip that moves it and
	 * the band around the edge that resizes it instead, both in the node's own local units.
	 *
	 * Public for the debug channel, same reason as GetBodyReport -- a driver cannot see either one, and a
	 * driver that guesses gets the other gesture silently. An eight-pixel aim below the top is inside a
	 * ten-unit resize border, so a harness "moving" a node was resizing it and then asserting on the
	 * result. The overrides stay protected; these just publish what they answer.
	 */
	float GetPublishedTitleBarHeight() const { return GetTitleBarHeight(); }
	float GetPublishedResizeBorder() const { return GetHitTestingBorder().Top; }

protected:
	//~ Begin SGraphNodeResizable Interface
	virtual float GetTitleBarHeight() const override;
	virtual FVector2f GetNodeMinimumSize2f() const override;
	virtual FVector2f GetNodeMaximumSize2f() const override;

	/**
	 * The band around the node's edge where a drag resizes rather than selects -- and nothing at all on a
	 * canvas that cannot be saved.
	 *
	 * A zero rect is how the base class says "no zones here". Gating it on `IsEditable` buys one thing the
	 * base class's own gate does not: SGraphNodeResizable checks `IsEditable` where the drag *starts*, but
	 * `FindMouseZone` runs regardless, so a read-only canvas would offer resize cursors all round a node
	 * for a gesture that then silently refuses.
	 */
	virtual FSlateRect GetHitTestingBorder() const override;
	//~ End SGraphNodeResizable Interface

private:
	/**
	 * Gate the title edit box lets through, and the message it shows when it does not.
	 *
	 * A blank name is refused HERE rather than at commit, and that is the whole reason the hook is
	 * bound: `SInlineEditableTextBlock` disables its own OK affordance and shows the error while the
	 * text fails verification, so the user finds out as they clear the field instead of pressing Enter
	 * and watching the old title come back with no explanation. The commit path refuses it as well --
	 * a verify hook is a courtesy, not a guarantee, since Escape and a focus loss both bypass it.
	 */
	bool OnVerifyTitle(const FText& NewText, FText& OutError);

	/**
	 * Write a committed title into the document.
	 *
	 * Unreal Canvas's own, because SGraphNode::OnNameTextCommited does not reach UEdGraphNode::OnRenameNode --
	 * see the note in UpdateGraphNode. `OnCleared` is ignored along with the empty text it carries: a
	 * user who clears the box and presses Escape meant to back out.
	 */
	void OnTitleCommitted(const FText& NewText, ETextCommit::Type CommitType);

	/**
	 * The widget for this node's current result, or null when there is nothing to show.
	 *
	 * Null is a real answer and is rendered as an empty body: a node that has never run has nothing
	 * to say, and a placeholder in every such node turns a working canvas into a wall of notices.
	 */
	TSharedPtr<SWidget> MakeBodyWidget();

	/**
	 * An editor for this node's OWN value, when its output is something the user types rather than
	 * something a run produces. Null for everything else.
	 *
	 * The user's report was "missing a way to edit the text in a Text Input" (2026-08-27), and the
	 * answer is not a `textInput` branch -- it is the question `UnrealCanvasRunPlan::OffersValue` already
	 * asks to decide whether a node can feed a run without executing: does it produce a value out of
	 * its own params. `UnrealCanvasPinControlSpec::ResolveValueParamKey` answers that AND names the key, so a
	 * constant, a number node, a choice node and a markdown note all get an editor here with nothing
	 * added, and a media input gets none (its content is acquired, not typed) with nothing excluded.
	 *
	 * Runnable nodes are refused ahead of that test even though they would fail it: a generator's body
	 * is its result, and a future kind that both runs and carries a typed param must not silently lose
	 * its preview to a text box.
	 *
	 * Commits through `UUnrealCanvasBoardGraphNode::SetParamInDocument`, which is the whole reason this lives
	 * on the node rather than being reached from the face tile builder: that path has no UObject to
	 * `Modify()` and therefore no undo (a documented regression), while this one is a real transaction.
	 */
	TSharedPtr<SWidget> MakeOwnValueEditor();

	/**
	 * The result a CONTAINER node should display: the inner producer feeding its child canvas's
	 * primary output, resolved through UnrealCanvasContainerDisplay.
	 *
	 * Returns the node ITSELF for anything that is not a container, and for a container whose child
	 * canvas is not in hand yet -- in which case it has already asked the document cache for it and a
	 * rebuild will follow. See RequestChildCanvas for why that cannot simply be a fetch.
	 *
	 * The resolution lives in `UnrealCanvasDisplaySource` rather than here because the maximized view has to
	 * reach the same answer, and the version of this that lived in this file is why it did not.
	 */
	UnrealCanvasDisplaySource::FTarget ResolveContainerBody(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& CanvasId,
		const FString& NodeId);

	/**
	 * Remember which picture of a multi-picture result this node shows, and redraw.
	 *
	 * Keyed on the RESOLVED node rather than on this one, so a pass picked on a container's body is the
	 * same choice as one picked on the producer inside it -- otherwise entering the subgraph would show
	 * a different pass than the tile that led you there.
	 *
	 * Session-scoped (`FUnrealCanvasViewStateStore`), not written to the document. The web persists it as
	 * `params.activeOutputPass`; nothing in this editor writes to a document yet, so a pass chosen here
	 * is forgotten at editor close.
	 *
	 * Key comes last because that is where CreateSP puts a bound payload.
	 */
	void SetActivePass(const FString& PassId, FUnrealCanvasViewKey Key);

	/** Redraw when the pass changed for the node this body is drawing -- whoever changed it. Ignores
	 *  every other node: a canvas can hold a hundred bodies and only one of them is looking here. */
	void OnActivePassChanged(const FUnrealCanvasViewKey& Key);

	/**
	 * Ask the document cache for a canvas this node needs, at most once per canvas per node.
	 *
	 * The "at most once" is the whole point. A failed fetch caches nothing (by design -- see
	 * FUnrealCanvasBoardDocCache), so a body that re-requested on every rebuild would fetch, fail, rebuild,
	 * fetch, forever, against a server that is down. Remembering what has been asked for turns that
	 * into one attempt per node per session.
	 */
	void RequestChildCanvas(const FString& CanvasId);

	/**
	 * Put the right thing in the body host: the result, else a failure notice, else the reason there is
	 * nothing, else nothing.
	 *
	 * Separate from UpdateGraphNode so a status change costs a content swap rather than a full node
	 * rebuild -- rebuilding would re-create every pin widget, and a run reports progress many times.
	 */
	void RefreshBody();

	/** "⚠ / Process Failed / <message>", the web's own composition. Only reached when there is no
	 *  result to show: a node that failed AFTER producing something keeps showing what it produced,
	 *  which is both more useful and what the web does. */
	TSharedRef<SWidget> MakeErrorBodyWidget(const FUnrealCanvasNodeRunState& State) const;

	/**
	 * The node's action strip, in the title bar: Run/Stop, Save, import-to-Content-Browser, Maximize,
	 * Delete -- whichever of those apply to this node right now.
	 *
	 * Built once and bound, not rebuilt per state: nothing in it animates, so there is nothing to stop
	 * when a run ends, and every button gates itself per paint. That is what lets a node drawn before
	 * the manifest landed grow its Run when it arrives, with nothing here to invalidate.
	 *
	 * The contents come from UnrealCanvasNodeActions, which the maximized view also draws from -- one
	 * registry, two surfaces, no list of ids in either. Everything except Run and Stop is drawn only
	 * while the node is hovered or selected, because a node title bar is competing with the node's own
	 * name for width; that is the same thing the web's floating pill does.
	 */
	TSharedRef<SWidget> MakeActionStrip();

	/** The node this widget is drawing, described the way UnrealCanvasNodeActions wants it -- including which
	 *  of the host's operations are available, which the graph publishes (UUnrealCanvasBoardGraph::HostOps)
	 *  because a node widget has no route back to the view that owns it. */
	FUnrealCanvasNodeActionContext MakeActionContext() const;

	/**
	 * The error strip across the top of the node body.
	 *
	 * Separate from the "Process Failed" body, and it has to be: the body is only reached when there
	 * is no result to show, so a node that failed AFTER succeeding once shows its old result and --
	 * without this -- says nothing at all about the failure. The web draws both, for the same reason
	 * (`UnrealCanvasNodeComponent.tsx`: the banner is unconditional, the body is gated on having no
	 * preview/mesh/video). Bound and always present, so an error arriving needs no rebuild.
	 */
	TSharedRef<SWidget> MakeErrorBanner();

	/** Whether a Run affordance belongs on this node at all -- the manifest's answer, never the id's. */
	bool IsRunnable() const;

	/**
	 * What this node's previews are worth in the live-media pool right now: the selection bonus while
	 * this node is selected, nothing otherwise.
	 *
	 * Bound rather than baked in at build time, so selecting a node re-ranks its tiles without
	 * rebuilding them -- a rebuild per selection change would close and re-open every decoder and
	 * viewport on the canvas, which is the exact cost the pool exists to avoid.
	 *
	 * Selection is the signal because it is the one the user gives deliberately, and because it is what
	 * the web UI gates live media on (`docs/arch/live-media.md`) -- matching it is what keeps a canvas
	 * past the cap showing the things being worked on rather than the things that asked first.
	 */
	int32 GetLiveMediaBonus() const;

	/** The breadcrumb this node's canvas sits under, root first, for ancestor chip propagation.
	 *  Taken from the store's visible path, and only when that path actually ends at this node's
	 *  canvas: a node widget can outlive a navigation by a frame, and inheriting someone else's
	 *  ancestry would light up containers on a canvas this run has nothing to do with. */
	TArray<FString> ResolveCanvasPath() const;

	/**
	 * Build or tear down the running affordances -- throbber, elapsed timer, percentage, phase text,
	 * progress bar.
	 *
	 * Built lazily and destroyed when the run ends, rather than constructed hidden: both SThrobber and
	 * an indeterminate SProgressBar start an animation in their constructor, so a canvas of 40
	 * pre-built-but-collapsed spinners would hold 40 active timers forever for a UI that is idle.
	 */
	void RebuildRunAffordances();

	/** The store changed. Swap the body only when the change is one the body depends on, so a
	 *  percentage tick does not rebuild anything. */
	void OnRunStateChanged();

	/** This node's state, live run preferred over the document. */
	FUnrealCanvasNodeRunState GetRunState() const;

	/** Busy, counting the subgraph -- see UUnrealCanvasBoardGraphNode::IsEffectivelyRunning. */
	bool IsEffectivelyRunning() const;

	/** The open document this node was read from. Null only if a node outlives its graph. */
	TSharedPtr<FUnrealCanvasBoardDoc> GetDocument() const;

	/** The canvas this node's results are filed under. Empty if the graph has no document, which
	 *  only happens if a node outlives its graph. */
	FString GetCanvasId() const;

	UUnrealCanvasBoardGraphNode* GetUnrealCanvasNode() const;

	/**
	 * Point this widget's cached `UserSize` at whatever the node object now says. Cheap and idempotent.
	 *
	 * Needed because `UserSize` lives on the widget and is not a UPROPERTY, while the size an undo
	 * restores lives on the node object -- and SGraphPanel::Update only builds widgets for nodes that
	 * *lack* one, so an undo never rebuilds this widget and would otherwise leave it drawing the size the
	 * user just reverted. The engine's own comment node has this same gap; a Unreal Canvas canvas is composed at
	 * its authored sizes, so it matters more here.
	 *
	 * Zero on an axis is a real answer, not "unknown": it means the document does not size that axis, and
	 * ComputeDesiredSize falls back to the content's own desired size there.
	 */
	void SyncSizeFromNode();

	/** Why the body is empty, when the reason is worth telling -- an undecodable inline preview, a
	 *  result type no viewer claims, storage not resolved yet. Empty when silence is correct.
	 *  Computed once in MakeBodyWidget so the reason costs no per-frame result resolution. */
	FText EmptyBodyReason;

	/** The same build's account of itself, for the state channel. Written wherever EmptyBodyReason is,
	 *  so the two can never disagree about whether the body drew. */
	FUnrealCanvasNodeBodyReport BodyReport;

	/** The title bar, kept so the resize hit-test knows where the draggable title ends. */
	TSharedPtr<SWidget> TitleBar;

	/** Holds the body content, so RefreshBody can swap it without touching the pins. */
	TSharedPtr<SBox> BodyHost;

	/** Holds the header run chips; empty whenever the node is not running. */
	TSharedPtr<SBox> RunChipsHost;

	/** Holds the bottom progress bar; empty whenever the node is not running, so an idle node
	 *  contributes no height at all rather than a 3px line of background. */
	TSharedPtr<SBox> ProgressBarHost;

	/** What the body was last built for. Only a change in one of these can change what the body shows
	 *  -- a progress tick cannot -- so this is what gates the swap. */
	bool bBodyBuiltForRunning = false;
	EUnrealCanvasNodeStatus BodyBuiltForStatus = EUnrealCanvasNodeStatus::Idle;

	/** Child canvases already requested for this node -- see RequestChildCanvas. Small by
	 *  construction: one per container level the display walk passes through, plus at most one
	 *  historical snapshot per rebuild. */
	TSet<FString> RequestedCanvasIds;

	/** True while RefreshBody is running, so a document arriving synchronously cannot re-enter it and
	 *  race its own caller to SetContent. The cache documents that OnReady may fire inline. */
	bool bBuildingBody = false;

	/** The node the body last resolved to -- this node, or the producer inside it when the body drew a
	 *  container. What a pass-change broadcast is matched against. Empty until the first RefreshBody. */
	FUnrealCanvasViewKey BodyViewKey;

	FDelegateHandle RunStateChangedHandle;
	FDelegateHandle ActivePassChangedHandle;
};
