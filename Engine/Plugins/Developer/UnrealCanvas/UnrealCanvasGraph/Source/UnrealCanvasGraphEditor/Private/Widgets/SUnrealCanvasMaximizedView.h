// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasDisplaySource.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Widgets/SCompoundWidget.h"

class FJsonObject;
class FJsonValue;
class FUnrealCanvasBoardDoc;
class IUnrealCanvasPreviewWidgetFactory;
class SBox;
class SHorizontalBox;
class SUnrealCanvasCompareWiper;
class SScrollBox;

/**
 * The node a maximized view is showing, captured at open time.
 *
 * Deliberately the node's JSON and its ids rather than the `UUnrealCanvasBoardGraphNode*` it came from.
 * The graph is a disposable view rebuilt on every navigation, so a pointer into it would dangle the
 * moment anything refreshed; the JSON object is owned by the document and outlives the graph. It is
 * also the honest dependency -- everything below reads the document, not the EdGraph.
 */
struct FUnrealCanvasMaximizedTarget
{
	TSharedPtr<FJsonObject> NodeJson;
	FString CanvasId;
	FString NodeId;

	/**
	 * The document `NodeJson` belongs to, for actions that have to write rather than read.
	 *
	 * Handed over rather than looked up by id: `FUnrealCanvasBoardDocCache` holds only what was *fetched
	 * through it* -- the canvases a face or a container pulled in -- and the canvas the graph itself has
	 * open arrived through its own container, so a `Find(CanvasId)` on it answers null and every action
	 * needing a document silently becomes ineligible. The view that opens this overlay is holding the
	 * document already; passing it is both shorter and the only version that cannot be wrong.
	 */
	TSharedPtr<FUnrealCanvasBoardDoc> Doc;

	/** What the graph calls this node. Taken from the node widget rather than re-derived, so the
	 *  header and the node agree. */
	FText Title;
};

/**
 * A node's result, filling the graph surface, with its version history along the bottom.
 *
 * The web UI's maximize, in the shape Slate wants it: an overlay over the canvas rather than a
 * separate tab or window, because maximizing is a way of *looking closer at the canvas you are in* --
 * a window would lose the selection, the breadcrumb and the zoom you had, and Esc would have to mean
 * two different things.
 *
 * What it shows comes entirely from the preview registry, so a node kind added next month maximizes
 * with no change here, and a result type nobody has written a viewer for says so in the same words
 * the node tile uses. The one thing the view adds over a tile is *permission*: the preview is built
 * with navigation and live media allowed, because here the surface is large, focused, and the mouse
 * belongs to the picture rather than to the graph.
 */
class SUnrealCanvasMaximizedView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasMaximizedView) {}
		/** Fired by Esc, by Space, and by the close button. The host owns teardown. */
		SLATE_EVENT(FSimpleDelegate, OnClose)

		/**
		 * The second node of a comparison. An empty `NodeId` -- the default -- means "not comparing", and
		 * that is the only signal: compare is the same widget with one more target rather than a mode.
		 *
		 * A second target rather than a second view because the two sides must share a header, a version
		 * strip and a control bar. Two `SUnrealCanvasMaximizedView`s side by side would each grow their own, and
		 * the user would be looking at two toolbars asking which one Reset belongs to.
		 */
		SLATE_ARGUMENT(FUnrealCanvasMaximizedTarget, CompareTarget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FUnrealCanvasMaximizedTarget& InTarget);

	/**
	 * Exists only to lower the live-media floor this view raised (see `Construct`).
	 *
	 * Paired with the push rather than done from the host's close handler because the host is not the
	 * only way this widget dies: a canvas navigation, a tab close or an editor shutdown all destroy the
	 * overlay without anyone calling `OnClose`, and a floor that outlives its raiser is strictly worse
	 * than the double-decode it was raised to fix -- every node tile in the editor would report `noslot`
	 * for the rest of the session. Destruction is the one path all of those share.
	 */
	virtual ~SUnrealCanvasMaximizedView() override;

	/** Takes focus so Esc and Space reach it rather than the graph panel underneath. */
	virtual bool SupportsKeyboardFocus() const override { return true; }

	/**
	 * Claims the four keys this overlay owns before any descendant can, and the *preview* phase is
	 * load-bearing rather than defensive.
	 *
	 * `SWidget::OnKeyDown` turns an arrow key into a **handled** focus-navigation reply for any widget
	 * that supports keyboard focus, so a single click on a version tile -- the most natural thing to do
	 * in a version strip -- ends the bubble at that tile and Left/Right silently stop stepping versions,
	 * moving focus between tiles instead with no focus ring to show it. The same is true of any other
	 * focusable control the overlay grows (the zoom and reset buttons already qualify), which is why
	 * this is a claim on the keys rather than a per-widget opt-out.
	 *
	 * The claim is safe only because the overlay contains no text entry: exactly four keys are taken
	 * and everything else tunnels through. A future editable field in here must narrow this.
	 */
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	/**
	 * The control bar as data, for the debug channel.
	 *
	 * The bar is the one part of this overlay a driven test cannot read off the screen: a toggle's
	 * checked state lives in the viewer, not in the widget, and a control that is *offered but
	 * unavailable* is drawn exactly like one that was never offered at all. Publishing the descriptors
	 * makes both observable, which is what lets a gate tell "the skeleton controls collapsed because
	 * this mesh has no bones" from "the viewer forgot to offer them".
	 */
	TArray<TSharedPtr<FJsonValue>> DescribeControls() const;

	/**
	 * The view the current body reports, verbatim, for the debug channel. Null when it reports none.
	 *
	 * Published because "the camera survived a version step" is otherwise unassertable. A screenshot
	 * gate can only say the picture changed, which a reframe onto a differently-scaled mesh also does,
	 * so it would pass on exactly the bug this mechanism exists to prevent. The payload is opaque here
	 * and stays opaque -- a gate reads `schema` to know which fields to expect, the same way the
	 * receiving viewer does.
	 */
	TSharedPtr<FJsonObject> DescribeNavigation() const;

	/**
	 * The comparison as data, for the debug channel. Null when this view is showing one node.
	 *
	 * Published for the same reason as the control bar: what makes a compare correct is invisible in a
	 * screenshot. Two results at the same zoom and two results that merely *look* similar produce the
	 * same picture, and the failure this reports -- `linked` false, because one side's viewer has no
	 * navigation face -- is a compare that silently stops being a comparison and becomes two unrelated
	 * pictures with a line down the middle.
	 */
	TSharedPtr<FJsonObject> DescribeCompare() const;

private:
	/** True when a second target was supplied. The one test for "comparing" anywhere in this file. */
	bool IsComparing() const { return !CompareTarget.NodeId.IsEmpty(); }

	/**
	 * One side of the view, resolved: the widget to draw and the facts the header needs about it.
	 *
	 * Exists because a compare needs the whole of `ShowVersion`'s resolve -- snapshot pivot, container
	 * walk, pass selection, presentation -- run a second time against a different node, and running it
	 * twice is only safe if it is one piece of code. The alternative, resolving side B inline with a
	 * shortened version of the same rules, is how a compare ends up unable to show the inside of a
	 * subgraph while the maximize next to it can.
	 */
	struct FSideBuild
	{
		TSharedPtr<SWidget> Widget;
		TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory;

		/** Why there is no widget, when there is none. Empty otherwise. */
		FText Reason;

		/** A canvas the walk still needs. Distinguishes "nothing here" from "not loaded yet". */
		FString PendingCanvasId;

		/** What `Resolve` actually settled on, which is not always what was asked for. */
		int32 VersionIndex = INDEX_NONE;

		/** The RESOLVED node -- the target, or the producer inside it. */
		FUnrealCanvasViewKey ViewKey;

		TArray<FString> PassIds;
		FString ActivePass;
	};

	/** Resolve one target at one version and build its preview. Does not touch any member except the
	 *  request bookkeeping -- the caller decides what to do with the answer. */
	FSideBuild BuildSide(const FUnrealCanvasMaximizedTarget& InTarget, int32 VersionIndex);

	/**
	 * What actually goes in the body host: side A, or A and B under a seam.
	 *
	 * Side A's widget is the same object either way, which is what keeps the header honest -- `Reset
	 * view`, the zoom readout and the control bar all reach through `BodyWidget`, and they would each
	 * need a compare branch if comparing swapped the thing they were pointing at.
	 */
	TSharedRef<SWidget> MakeBodyContent(const FSideBuild& A);

	/** The overlay's own key handling, shared by the preview and bubble phases so the two can never
	 *  answer differently. Unhandled for anything the overlay does not own. */
	FReply HandleOverlayKey(const FKeyEvent& InKeyEvent);

	/** Resolve a version and put it in the body. INDEX_NONE means the node's active version, which is
	 *  what opening shows -- the same version the node tile was drawing, so maximizing never silently
	 *  changes the subject. */
	void ShowVersion(int32 VersionIndex);

	/**
	 * What this view should actually DRAW for a given resolution of the node's own result.
	 *
	 * For anything that is not a container this is the node itself and the walk costs nothing. For a
	 * container it is the inner producer feeding the child canvas's primary output -- because a
	 * container's own version is a `snapshot` and a snapshot names a canvas rather than a file, so
	 * asking it for something to show yields nothing on every container that has ever run. That is the
	 * `displayNode` rule the node body already follows, and this view not following it is why
	 * maximizing a subgraph showed an empty panel while its tile on the canvas showed the image.
	 *
	 * Shared with the node body through `UnrealCanvasDisplaySource` rather than re-walked here: two copies of
	 * this rule would agree until one of them was touched, and a tile and its maximized view
	 * disagreeing about what a node shows is the exact failure this is fixing.
	 *
	 * Requests any canvas the walk needed and did not have, so the caller only has to call it again.
	 */
	UnrealCanvasDisplaySource::FTarget ResolveDisplay(
		const FUnrealCanvasMaximizedTarget& InTarget, const FUnrealCanvasNodeResult& OwnResult);

	/**
	 * Ask the document cache for a canvas this view needs, at most once per canvas per view.
	 *
	 * Same contract and the same reason as `SUnrealCanvasNode::RequestChildCanvas`: a failed fetch caches
	 * nothing, so a view that re-requested on every rebuild would spin against a server that is down.
	 */
	void RequestCanvas(const FString& CanvasId);

	/** Remember which pass is on screen. Keyed on the RESOLVED node, so this view and the node tile
	 *  behind it are choosing the same thing. Key last: CreateSP payload. */
	void SetActivePass(const FString& PassId, FUnrealCanvasViewKey Key);

	/** Redraw when the pass changed for the node this view is drawing, whoever changed it. */
	void OnActivePassChanged(const FUnrealCanvasViewKey& Key);

	TSharedRef<SWidget> MakeHeader();

	/** What can be done to the NODE — Run/Stop, Save, import to the Content Browser — from the same
	 *  registry the graph node's own strip draws from. Distinct from the control row next to it, which
	 *  is what can be done to the VIEWER. */
	TSharedRef<SWidget> MakeActionStrip();

	/** Whatever the body viewer says it can be told to do right now, or empty. The one place the body's
	 *  controls are looked up, so the bar and the debug channel cannot answer differently. */
	TArray<FUnrealCanvasPreviewControl> CurrentControls() const;

	/** Fills ControlHost from whatever the body viewer says it can do. Called whenever the body changes,
	 *  and nowhere else -- per-frame availability is bound, not rebuilt. */
	void RebuildControlRow();

	TSharedRef<SWidget> MakeVersionStrip();

	/** Re-resolve every strip tile. Called when a canvas document arrives, because a container's tiles
	 *  are resolved through that document and were drawn blank without it. */
	void RebuildVersionTiles();

	/** One strip tile. Built through the registry at a thumbnail size, so a video version shows a
	 *  poster and a text version shows its text with no kind checks anywhere in this file. */
	TSharedRef<SWidget> MakeVersionTile(const FUnrealCanvasVersionRef& Version);

	/** "Version 2 of 5 · generation · <when>", or "No versions yet". */
	FText GetVersionLabel() const;

	/** Bring the selected tile into the strip's viewport. Called on open and on every version change,
	 *  because a node's active version is usually its newest and the strip starts at the oldest -- so
	 *  the one tile the user needs to see is the one furthest off screen. */
	void ScrollSelectedIntoView();

	/**
	 * A version's `createdAt` as something a person can read.
	 *
	 * Two spellings occur in real documents and both are *decidable*, not guessable: an all-digit
	 * value is the JS millisecond timestamp `Date.now()` writes, and anything else is tried as
	 * ISO-8601. A value that is neither, or that lands outside the range this product could have
	 * produced, is returned verbatim -- showing the raw field beats confidently showing 1970.
	 */
	static FText FormatCreatedAt(const FString& Raw);

	FUnrealCanvasMaximizedTarget Target;

	/** The second side, or an empty target. Never stepped through versions -- see `ShowVersion`. */
	FUnrealCanvasMaximizedTarget CompareTarget;

	/**
	 * Where the seam is, kept HERE rather than in the wiper because the wiper does not survive a version
	 * step: stepping A rebuilds the body, and a seam that snapped back to the middle every time the user
	 * pressed Right would make the arrow keys unusable during the one task compare exists for.
	 */
	float CompareWipe = 0.5f;

	/** The live wiper, when comparing. Read back for `CompareWipe` before each rebuild. */
	TSharedPtr<SUnrealCanvasCompareWiper> CompareWiper;

	/** Oldest first, as the document records them. Indices here ARE `versions[]` indices. */
	TArray<FUnrealCanvasVersionRef> Versions;

	/** Which one the body is showing. INDEX_NONE only before the first ShowVersion. */
	int32 SelectedIndex = INDEX_NONE;

	TSharedPtr<SBox> BodyHost;

	/** Holds the render-pass tabs in the header; empty for a result with fewer than two passes, which
	 *  is almost every result. In the header rather than over the picture (where the node body puts
	 *  them) because here there is a row for it and the picture is the point. */
	TSharedPtr<SBox> PassHost;

	/** Holds the viewer's own controls in the header -- bones and surface for a skeletal mesh, nothing
	 *  for most results. Filled generically from the body's control descriptors, never by kind. */
	TSharedPtr<SBox> ControlHost;

	/** Canvases already asked for -- see RequestCanvas. At most one per container level plus one per
	 *  snapshot version the user visits. */
	TSet<FString> RequestedCanvasIds;

	/** True while ShowVersion is running, so a document arriving inline cannot re-enter it and race its
	 *  own caller to SetContent. Same guard, same reason, as SUnrealCanvasNode::RefreshBody. */
	bool bShowingVersion = false;

	/** The node this view last RESOLVED to -- the target, or the producer inside it. What a pass-change
	 *  broadcast is matched against. */
	FUnrealCanvasViewKey DisplayViewKey;

	FDelegateHandle ActivePassChangedHandle;

	/** The strip itself and its tiles by `versions[]` index, kept only so the selection can be
	 *  scrolled into view. Null when there is no strip (fewer than two versions). */
	TSharedPtr<SScrollBox> VersionStrip;
	TMap<int32, TSharedPtr<SWidget>> VersionTiles;

	/** The factory that built what is in BodyHost, kept so the header can ask the preview where the
	 *  user has navigated to. Null when nothing could be shown. */
	TSharedPtr<IUnrealCanvasPreviewWidgetFactory> BodyFactory;
	TSharedPtr<SWidget> BodyWidget;

	/**
	 * The view being carried from one body to the next, opaque to this class.
	 *
	 * Lives here rather than in a viewer because the viewers are what get destroyed -- a version step
	 * rebuilds the body from scratch, so the only thing that can remember across it is the thing doing
	 * the rebuilding. Never inspected, only offered: whether it is meaningful is the receiving viewer's
	 * decision, made by comparing its schema.
	 */
	FUnrealCanvasNavigationState CarriedNavigation;

	/**
	 * Whether the body currently on screen speaks the language of what is being carried.
	 *
	 * Needed because "the outgoing viewer reports no view" is two different statements and the host
	 * cannot tell them apart from the boolean alone. A viewer that never understood the carried state
	 * (an image asked to take a mesh orbit) is silent about it, and its silence must not be read as
	 * "the user is at the default" -- that is the mesh → image → mesh case, where clearing would lose a
	 * camera the user never touched. But a viewer that *did* take it and now reports nothing has been
	 * reset, and continuing to carry the state it just discarded means pressing Reset view and then
	 * Right brings the discarded view straight back.
	 *
	 * So the third fact is recorded rather than inferred: set when a restore is accepted or when this
	 * body produced the state itself, and it is what makes an empty save authoritative.
	 */
	bool bCarriedAccepted = false;

	FSimpleDelegate OnClose;
};
