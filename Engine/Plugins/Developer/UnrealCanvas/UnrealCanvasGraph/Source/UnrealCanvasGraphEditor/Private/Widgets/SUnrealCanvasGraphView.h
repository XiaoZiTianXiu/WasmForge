// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
// For FGraphPanelSelectionSet, which is a typedef and so cannot be forward-declared.
#include "GraphEditor.h"
#include "UnrealCanvasBoardGraph.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"
// For FUnrealCanvasMaximizedTarget, returned by value below.
#include "Widgets/SUnrealCanvasMaximizedView.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUICommandList;
class SBox;
class SGraphEditor;
class SGraphPanel;
class SHorizontalBox;
class SUnrealCanvasGraphBackdrop;
class SUnrealCanvasMaximizedView;
class SOverlay;
class UEdGraphNode;
class UUnrealCanvasBoardGraphNode;

namespace UnrealCanvasNodeClipboard { struct FPayload; struct FPasteResult; }

/**
 * Everything a surface needs to describe the canvas now on screen.
 *
 * Carried as one struct rather than as loose parameters so a listener never reaches back into the
 * graph view for the other half of the answer. That is not hypothetical tidiness: the status line
 * used to take the document from the event and the depth from GetDepth(), and it named the level by
 * the canvas's own `name` while the breadcrumb named it by the container node -- so on a canvas whose
 * six subgraphs are all called "Graph", the trail read "TF0010" and the status read "In 'Graph'".
 */
struct FUnrealCanvasBoardShown
{
	TSharedRef<FUnrealCanvasBoardDoc> Doc;

	/** What this level is called: the canvas's name at the root, the container node's name below it.
	 *  The same FText the breadcrumb draws -- anything describing the level must use this, not the
	 *  document's `name`. */
	FText Label;

	/** 1 at the root, deeper inside a child canvas. */
	int32 Depth = 0;

	FUnrealCanvasGraphRebuildStats Stats;
};

/**
 * Fired whenever the surface starts showing a different canvas -- opened, entered, or navigated back
 * to -- with what the rebuild managed to draw.
 *
 * A canvas stack means the document on screen is no longer the document the browser opened, so
 * anything describing "the canvas" has to follow the stack rather than the open call. Pushing that
 * through an event rather than letting callers read the stack keeps one answer to "which canvas are
 * we looking at", which is exactly the thing two surfaces drift on.
 */
DECLARE_DELEGATE_OneParam(FOnUnrealCanvasBoardShown, const FUnrealCanvasBoardShown&);

/**
 * One pin of the selected node, as the graph actually drew it.
 *
 * Both names are carried because they answer different questions and the document uses each one for
 * a different job: `Id` is what edges reference, `Name` is what visibility gates and input maps match
 * on. Collapsing them is the mistake that makes every `anyPinConnected` param evaluate as
 * disconnected -- see FUnrealCanvasServicePin.
 */
struct FUnrealCanvasSelectedPin
{
	FString Id;
	FString Name;
	FName DataType;
	bool bOutput = false;
	bool bHidden = false;
	bool bBundle = false;

	/** Incoming (or, for an output, outgoing) links. 0 means unwired. */
	int32 LinkCount = 0;
};

/**
 * Write one param on the selected node. True when the document changed.
 *
 * A narrow delegate rather than the node itself, for the reason FUnrealCanvasNodeSelected gives below: the
 * node is not safe to hold, and a panel does not need one -- it needs permission to write one key.
 * Unbound means "this selection cannot be edited", which is the panel's only editability test, so
 * there is no second source of truth about whether the canvas is writable.
 */
DECLARE_DELEGATE_RetVal_ThreeParams(bool, FUnrealCanvasCommitParam,
	const FString& /*Key*/, const TSharedPtr<FJsonValue>& /*Value*/, const FText& /*TransactionLabel*/);

/**
 * The node selection, resolved into plain data.
 *
 * Deliberately NOT a UUnrealCanvasBoardGraphNode pointer, even though that is what the event has in hand.
 * The graph is rebuilt from scratch on every navigation and every late-arriving fact (manifest,
 * storage roots), so any listener holding the node would be holding a node from a graph that no
 * longer exists. Everything a listener needs is copied out here, and the JSON it points at is the
 * document's own -- which is the thing that actually survives a rebuild.
 */
struct FUnrealCanvasNodeSelected
{
	/** The canvas the selection belongs to. Null when nothing is open. */
	TSharedPtr<FUnrealCanvasBoardDoc> Doc;

	/** The selected node's live document entry. Null unless exactly one node is selected. */
	TSharedPtr<FJsonObject> NodeJson;

	FString NodeId;
	FName Kind;

	/** True when this build's node-kind manifest does not name the kind. */
	bool bUnknownKind = false;

	FText Title;

	/** In render order, including hidden pins -- `hidden` in Unreal Canvas means "not drawn", not "not wired". */
	TArray<FUnrealCanvasSelectedPin> Pins;

	/** How many nodes are selected. 0 and >1 are distinct empty states: one means "pick something",
	 *  the other means "this panel describes one node at a time". */
	int32 SelectionCount = 0;

	/** Bound only when exactly one node is selected on a live, writable graph. See FUnrealCanvasCommitParam. */
	FUnrealCanvasCommitParam CommitParam;
};

/** Fired whenever the graph's node selection changes, and once per canvas shown (with an empty
 *  selection), so a listener never has to guess whether a rebuild cleared what it was describing. */
DECLARE_DELEGATE_OneParam(FOnUnrealCanvasNodeSelected, const FUnrealCanvasNodeSelected&);

/**
 * The graph half of the Unreal Canvas editor: an SGraphEditor over a UUnrealCanvasBoardGraph built from a canvas
 * document, plus the canvas stack that makes nesting navigable.
 *
 * Unreal Canvas canvases are hierarchical -- a subgraph, subcanvas or workflow node's contents are another
 * canvas document -- so "the open canvas" is a stack, not a document. Double-clicking a node that
 * points at a child pushes; the breadcrumb and the mouse's Back button pop. That mirrors the web
 * UI's canvas-stack navigation, and it is why this widget owns the stack rather than the browser:
 * the surface that knows a node was double-clicked is the surface that has to answer for where that
 * lands.
 *
 * Owns the graph UObject via a strong pointer. That is not a detail -- a UEdGraph referenced only
 * by a Slate widget has no UPROPERTY keeping it alive, so without this the first GC after opening
 * a canvas would collect the graph out from under the panel.
 *
 * Editing arrives one write-back at a time, and the gate is per-document rather than per-build:
 * IsGraphEditable is CanSave, so a canvas this editor cannot write is a canvas it will not let you
 * rearrange. Live today: node moves, param edits, wiring (connect and break, through
 * UUnrealCanvasBoardGraphSchema) and delete. The doors still shut are shut where the engine offers them --
 * resize at SUnrealCanvasNode::GetHitTestingBorder, duplicate at UUnrealCanvasBoardGraphNode -- each with the
 * write-back it is waiting on named, rather than by leaving a mutation path unimplemented and finding
 * out which half of SGraphEditor was never wired up.
 *
 * An FEditorUndoClient because the node positions are transactional: the transaction buffer restores
 * NodePosX/Y on its own, but nothing tells the panel to re-arrange, so an undo would move the data
 * and not the picture.
 */
class SUnrealCanvasGraphView : public SCompoundWidget, public FEditorUndoClient
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasGraphView) {}
		SLATE_EVENT(FOnUnrealCanvasBoardShown, OnCanvasShown)
		SLATE_EVENT(FOnUnrealCanvasNodeSelected, OnNodeSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SUnrealCanvasGraphView() override;

	/**
	 * Select the named nodes and frame them -- `UnrealCanvas.Graph.Focus <id> [<id> ...]`, ids matched by prefix.
	 *
	 * A harness affordance, and the one that makes structural edits testable at all. Aiming a gesture at
	 * a node needs the node arranged and painted, which needs it in the viewport; but "in the viewport"
	 * is a property of the view, and the only ways to move the view are frame-all (which on a real
	 * 37-node canvas leaves every node ~40px wide -- too small to hit a pin on, and pins are what wiring
	 * aims at) and the wheel (which zooms about the cursor and cannot be told *what* to arrive at). So a
	 * gate could either assert about whichever nodes framing happened to leave hittable, or not run.
	 * Neither is a test: the interesting nodes on this canvas -- the three with unconnected input pins --
	 * sit 2600 document units apart at one edge of the graph, so "whatever framing left in view" reliably
	 * excludes exactly the case worth covering.
	 *
	 * Selection as well as framing, because ZoomToFit's only "frame these" mode is bOnlySelection, and
	 * because a gate that has just named its subjects wants them selected anyway.
	 *
	 * Prefix matching so a harness can pass the 8-character head it already prints in its own logs
	 * rather than a full UUID, and unambiguous-or-refuse so a prefix that names two nodes is an error
	 * instead of a coin toss.
	 *
	 * `DesiredZoom` is what makes this an aiming device rather than a framing one, and it was added
	 * after the framing alone proved not to be enough. Unset means ZoomToFit -- whatever zoom the
	 * selection happens to need. Set means "frame them at this zoom, or at the largest zoom they do fit
	 * at", which is the request a gate actually has: its gestures need a zoom range (a pin is ~12px
	 * wide, so below about 0.6x aiming at one aims at its neighbour), and the only other way to get
	 * into that range was the mouse wheel -- which zooms about the CURSOR and therefore slides the
	 * nodes that were just framed. That is not theoretical: it put a source pin 10px outside the
	 * panel's left edge, where the drag was refused for belonging to the canvas browser next door.
	 */
	void FocusNodes(const TArray<FString>& NodeIdPrefixes, TOptional<float> DesiredZoom = TOptional<float>());

	/** `UnrealCanvas.Graph.Focus`'s handler: resolves which open graph view to talk to, then calls the above.
	 *  A member so the live-view registry below can stay private. */
	static void FocusFromConsole(const TArray<FString>& Args);

	/**
	 * `UnrealCanvas.Graph.Palette`'s handler: asks the schema what the right-click palette would offer for
	 * the open graph and publishes the answer on the state channel.
	 *
	 * Driving the menu WIDGET cannot make this assertion. The engine's action menu is a search box over
	 * a collapsed category tree whose rows carry no Unreal Canvas tags, so a mirror query can find a row by its
	 * visible label and nothing else -- it cannot see a kind id, cannot see which category a row sits
	 * under without expanding every one of them, and cannot see the 60-odd rows that are scrolled out of
	 * a virtualised list at all. Asking the schema directly is not a weaker test than driving the menu,
	 * it is a *different* one, and it is the one that covers the part this plugin wrote: the manifest
	 * walk, the withheld kinds, the category order and the drag-from-pin filter. The widget gate that
	 * complements it asserts what a click DOES, which is the half this cannot see.
	 *
	 * A member for the same reason as above, and because the graph itself is private.
	 */
	static void PaletteFromConsole(const TArray<FString>& Args);

	/**
	 * `UnrealCanvas.Graph.Clipboard`'s handler: run copy / cut / paste / duplicate on named nodes and publish
	 * exactly what happened.
	 *
	 * A command rather than a widget gate for a reason specific to this feature, not for convenience.
	 * Every one of these gestures acts on a MULTI-node selection, and building one from outside means
	 * Ctrl+clicking -- which is the one input the harness cannot fake: the toolset synthesises a mouse
	 * event with no preceding key-down, so the modifier is never held and each click replaces the
	 * selection instead of adding to it (the same class of silent false-pass as the Playwright modifier
	 * trap). A gate driven that way would test single-node copy forever and report it as passing.
	 *
	 * So this names nodes by id prefix and selects them through the same Graph->SelectNodeSet the palette
	 * uses, then invokes the real handler through the real CanExecute -- the only faked part is how the
	 * selection was made, and paste's anchor when it is given one.
	 */
	static void ClipboardFromConsole(const TArray<FString>& Args);

	/**
	 * `UnrealCanvas.Graph.Links`'s handler: every edge in the document, checked against the link the graph
	 * actually holds, and every link the graph holds that no edge supports.
	 *
	 * This is the assertion no other channel can make, and the gap was expensive. The state channel
	 * publishes `pinsWired` per node -- how many of a node's pins carry at least one link -- which can
	 * only say that a node disagrees with its document, never which wire is missing or why. An edge the
	 * graph never linked is invisible until something writes: `CommitPinLinks` reconciles the document
	 * to `Pin->LinkedTo`, so the first structure edit anywhere on that pin deletes the edge from the
	 * file, and the user's canvas is one wire short with nothing in the log. A document differ catches
	 * it afterwards; this catches it before, and names the endpoint that failed to resolve.
	 *
	 * Both directions are published on purpose. A missing link is data the graph dropped on load; an
	 * extra link is data the graph invented and has not written yet, which is the same bug seen from the
	 * other side and would otherwise read as "the document is stale".
	 */
	static void LinksFromConsole(const TArray<FString>& Args);

	//~ Begin FEditorUndoClient Interface
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	//~ End FEditorUndoClient Interface

	/** Open a canvas as the ROOT of a new stack, discarding wherever the user had navigated to. Safe
	 *  to call repeatedly. */
	void SetDocument(const TSharedRef<FUnrealCanvasBoardDoc>& Doc);

	/** Drop the stack and show the empty state. */
	void ClearDocument();

	/**
	 * Rebuild the canvas currently on screen, leaving the stack alone.
	 *
	 * This is what late-arriving facts call: the node-kind manifest and the storage roots both land
	 * after a canvas is already open, and both change what a node draws. Re-calling SetDocument would
	 * do the rebuild and silently teleport the user back to the root canvas.
	 */
	void RefreshCurrent();

	// Deliberately no GetCurrentDocument()/GetDepth(): OnCanvasShown already carries both, and a
	// second way to ask is a second answer waiting to disagree with the first.

private:
	/**
	 * One level of the canvas stack.
	 *
	 * The label is the CONTAINER NODE's name for a child level and the canvas's own name for the
	 * root, matching the web's breadcrumb. Resolved once at push time, because the node that names a
	 * level lives in the level above it -- deriving it later would mean walking back up the stack to
	 * re-answer a question already answered.
	 */
	struct FCanvasStackEntry
	{
		TSharedRef<FUnrealCanvasBoardDoc> Doc;
		FText Label;

		/** The kind of the node this level was entered through -- None at the root, which has no node
		 *  above it. Resolved at push time for the same reason Label is: the owning node lives in the
		 *  level above, and it is what decides which surface this level is. */
		FName ContainerKind;
	};

	/** Build the graph for the top of the stack and hand it to the host box. Fires OnCanvasShown. */
	void ShowTopOfStack();

	/** Push a child canvas, fetching it if it is not already in hand. Going to a canvas already on the
	 *  stack pops back to it instead: a canvas that contains itself is a hand-edited document rather
	 *  than an impossibility, and an unbounded push would be the worst possible answer to it. */
	void EnterChildCanvas(const FString& ChildCanvasId, const FText& ContextLabel, FName ContainerKind);

	/**
	 * Which surface the canvas on screen is -- the thing the backdrop is painted from. NAME_None when
	 * nothing is open, or when this build's manifest carries no surfaces.
	 *
	 * A level's surface is a fact about the node that OWNS it, which is why the answer comes from the
	 * stack rather than from the document: the same canvas JSON is a graph under a subgraph node and a
	 * canvas under a subcanvas node. Known divergence from the web, worth stating rather than
	 * discovering: the web holds every canvas in memory and can tell that a canvas opened at the root
	 * is owned by a subgraph node somewhere else, where this editor has no whole-workspace index and
	 * calls anything opened directly a canvas surface.
	 */
	FName CurrentSurfaceType() const;

	/** Point the backdrop at a freshly built panel, and take the panel's own backdrop off so there is
	 *  one. Leaves the Engine's backdrop alone when the manifest carries no surfaces -- a build talking
	 *  to a server that predates them should look like the Engine, not like a black rectangle. */
	void ApplySurface(SGraphPanel* Panel);

	/** Truncate the stack so Index becomes the top. */
	void PopTo(int32 Index);

	/** One level up. Bound to the breadcrumb button and to the mouse's Back button. */
	void NavigateUp();

	void OnNodeDoubleClicked(UEdGraphNode* InNode);

	/** Resolve the graph's selection into plain data and fire OnNodeSelected. Called by the graph
	 *  editor's own selection event and once per rebuild -- a fresh graph has an empty selection and
	 *  fires nothing, so a listener that was describing the previous canvas's node would keep doing so. */
	void ReportSelection(const FGraphPanelSelectionSet& Selection);

	void RebuildBreadcrumb();

	/** What a canvas calls itself: its own `name`, then the container's display name, then the head of
	 *  its id. Used for the root level and as the fallback when a container node is unnamed. A child
	 *  canvas is fetched by id with no name attached, so the document is the only one that knows. */
	static FText MakeCanvasLabel(const TSharedRef<FUnrealCanvasBoardDoc>& Doc);

	/** Frames the whole graph once the panel has a geometry to frame it into. Runs one tick after a
	 *  rebuild: ZoomToFit against a zero-sized panel silently does nothing. */
	EActiveTimerReturnType FrameGraph(double InCurrentTime, float InDeltaTime);

	/** The canvas stack as ids, root first, ending at the canvas on screen.
	 *
	 *  Two callers need exactly this and neither can re-derive it: the run state store, so a container
	 *  above a running subgraph node lights up, and a run started here, so its live state carries the
	 *  same ancestry. Empty when nothing is open. */
	TArray<FString> CurrentCanvasPath() const;

	/** Builds the keyboard command list (framing, maximize, run, undo). Read-only-safe apart from Run,
	 *  which the coordinator itself refuses on a document that cannot be saved -- a generation whose
	 *  result has nowhere to land is worse than no generation. */
	void BindCommands();

	/** Whether the canvas on screen can be edited: exactly whether a save of it would be accepted. See
	 *  the class comment and FUnrealCanvasBoardDoc::CanSave. */
	bool IsGraphEditable() const;

	/** Ctrl+Enter: run the one selected node.
	 *
	 *  One node, deliberately, and for a sharper reason than maximize's. There is no scheduler yet:
	 *  dispatching two selected nodes at once would start the downstream one against
	 *  its upstream's PREVIOUS result and call it a run. Refusing is the honest answer until there is
	 *  a topological order to run them in. */
	void RunSelection();

	/** Ctrl+Shift+Enter: stop the selected node's run. Silent when it is not running -- a Stop that was
	 *  a moment too late is not worth a message. */
	void CancelSelection();

	/**
	 * Delete: remove the selected nodes from the graph and from the document, in one transaction.
	 *
	 * Deliberately does NOT touch the deleted nodes' results. Their blobs are content-addressed and
	 * their cache entries live under the canvas, and an editor that garbage-collects them on delete
	 * would make undo lossy -- the node would come back pointing at files that are gone. Reclaiming
	 * that space is Settings > Storage's job, where it is a deliberate act.
	 */
	void DeleteSelection();

	/** True when the selection holds at least one deletable node and the canvas can be written. Bound as
	 *  the Delete command's CanExecute so the menu entry greys out instead of misfiring. */
	bool CanDeleteSelection() const;

	/**
	 * F2: put the one selected node's title into edit mode.
	 *
	 * Does not itself rename anything -- the write belongs to the title widget's commit, which is also
	 * where a double-click lands, so both entry points share one path. Routed through
	 * `SGraphEditor::IsNodeTitleVisible` with its bRequestRename flag rather than reaching for the
	 * node's widget: that is the engine's own answer to "the widget may be culled or offscreen", and it
	 * scrolls the node into view before asking rather than opening an editor nobody can see.
	 */
	void RenameSelection();

	/** True for exactly ONE selected renameable node on a writable canvas. One, not "at least one":
	 *  there is a single text box and no sensible meaning for renaming five nodes to the same string. */
	bool CanRenameSelection() const;

	/** The delete, over a caller's own list and under a caller's own label, so Cut is one transaction
	 *  called "Cut" rather than a copy followed by a transaction called "Delete". */
	void DeleteNodes(const TArray<UUnrealCanvasBoardGraphNode*>& Doomed, const FText& TransactionLabel);

	/**
	 * The selected Unreal Canvas nodes, as a snapshot.
	 *
	 * A snapshot and not a view, which is the entire point of the helper: SGraphEditor::GetSelectedNodes
	 * returns a REFERENCE to the panel's live set, ClearSelectionSet mutates that set, and DestroyNode
	 * invalidates the objects in it -- so every caller that mutates has to copy first, and five callers
	 * hand-rolling the same loop is five chances to forget.
	 *
	 * Unfiltered: what "eligible" means differs per command (delete asks CanUserDeleteNode, duplicate
	 * asks CanDuplicateNode, copy asks nothing at all), so the filter belongs to the caller.
	 */
	TArray<UUnrealCanvasBoardGraphNode*> SelectedUnrealCanvasNodes() const;

	/**
	 * The same nodes, in the order the user picked them.
	 *
	 * `FGraphPanelSelectionSet` is a `TSet`, so it has no order and iterating it twice on two machines
	 * can give two answers. That does not matter for delete or run, where the set is the whole meaning,
	 * and it matters completely for compare: which node is on the left is the user's statement, and
	 * reading it out of a hash bucket would put it on whichever side the pointer values fell.
	 *
	 * Ordered by `SelectionOrder`, with anything unrecorded appended -- see that member.
	 */
	TArray<UUnrealCanvasBoardGraphNode*> SelectedUnrealCanvasNodesInOrder() const;

	/** Ctrl+C: put the selection on the in-process node clipboard. Allowed on a read-only canvas -- a
	 *  copy is a read, and copy-here/paste-there is the main reason to open one. */
	void CopySelection();
	bool CanCopySelection() const;

	/** Ctrl+X: copy, then delete, in one transaction labelled Cut. */
	void CutSelection();
	bool CanCutSelection() const;

	/** Ctrl+V: paste the clipboard at the graph's paste location (cursor, or the view centre when the
	 *  paste came from a menu rather than a keystroke -- SGraphEditor decides, not this). */
	void PasteFromClipboard();
	bool CanPasteFromClipboard() const;

	/** Ctrl+D: paste the selection without going through the clipboard, placed beside itself.
	 *
	 *  Note for anyone looking for the web behaviour to match: there isn't one. The web UI has no
	 *  duplicate gesture (its `d` key is the annotate tool), so this follows the engine convention that
	 *  every other graph editor in UE already trained the user on. */
	void DuplicateSelection();
	bool CanDuplicateSelection() const;

	/**
	 * The one paste, shared by paste and duplicate.
	 *
	 * Written once because the two gestures differ ONLY in where the payload comes from and where the
	 * anchor sits -- see UnrealCanvasNodeClipboard::Paste, which is where every rule actually lives. An unset
	 * Cursor means "beside the source".
	 *
	 * Returns what LANDED rather than what was planned -- a node whose graph half failed, or a wire whose
	 * pin the minted node turned out not to have, is absent from the result. Both handlers ignore it; the
	 * console gate is what needs a number it can assert against the document.
	 */
	UnrealCanvasNodeClipboard::FPasteResult PastePayload(
		const UnrealCanvasNodeClipboard::FPayload& Payload,
		TOptional<FIntPoint> Cursor,
		const FText& TransactionLabel,
		const FString& DebugEvent);

	/** Frames the selection, or everything when the selection is empty -- an F press with nothing
	 *  selected that appears to do nothing reads as a broken key. */
	void FrameSelection();

	/** Space: maximize the one selected node, or restore if something is already maximized.
	 *
	 *  Exactly one node, deliberately. The web answers a multi-node maximize with a comparison grid,
	 *  which is not ported yet -- and picking one of several selected nodes arbitrarily would look
	 *  like the grid failing rather than like a feature that is absent. */
	void ToggleMaximize();

	/**
	 * W: open the maximized view with the two selected nodes under one seam.
	 *
	 * The same overlay as maximize, given a second target -- not a second surface. Two nodes selected
	 * and W pressed is a complete statement of intent, so there is no compare *mode* to enter first and
	 * nothing to leave: Esc closes it exactly like a maximize, because it is one.
	 */
	void StartCompare();

	/** The operation this view publishes to its nodes' toolbars — see UUnrealCanvasBoardGraph::SetHostOps.
	 *  Node-addressed rather than selection-addressed: a button on a node is a statement about that
	 *  node, whatever else happens to be selected. */
	void MaximizeNode(UUnrealCanvasBoardGraphNode& Node);

	/** A node as the maximized view wants it -- the JSON and its ids, never the graph node, which is
	 *  rebuilt on every navigation. One builder so the two sides of a compare are described the same
	 *  way. */
	FUnrealCanvasMaximizedTarget MakeMaximizedTarget(const UUnrealCanvasBoardGraphNode& Node) const;

	/** Put the overlay up. Shared by maximize and compare so focus handling cannot drift between the
	 *  two -- an overlay that did not take focus would leave Esc closing the whole tab. */
	void OpenMaximized(const FUnrealCanvasMaximizedTarget& InTarget, const FUnrealCanvasMaximizedTarget& InCompareTarget);

	/** Tear down the overlay and hand focus back to the graph, so the keys that worked before
	 *  maximizing work immediately after. Safe when nothing is maximized. */
	void RestoreFromMaximized();

	/** Puts keyboard focus back on the graph panel, one tick after the overlay went away. */
	EActiveTimerReturnType RefocusGraph(double InCurrentTime, float InDeltaTime);

	/**
	 * Everything a test harness cannot ask Slate: which canvas is open, at what depth and zoom, and
	 * which nodes are actually inside the viewport. See UnrealCanvasDebugState.
	 *
	 * Built here rather than read out of the widget by the sink, because the facts it needs -- the
	 * stack, the labels, the rebuild stats -- are private for the reason the header states above, and
	 * a debug channel is not a good enough reason to make them public.
	 */
	TSharedRef<FJsonObject> BuildDebugState() const;

	/** Write the snapshot if it differs from the last one written. Called on every state change AND on
	 *  a timer, because a resize, a pan and a zoom change what is on screen without firing anything. */
	void PublishDebugState(const FString& Event);
	EActiveTimerReturnType PollDebugState(double InCurrentTime, float InDeltaTime);

	/**
	 * Every live graph view, so a console command can reach one.
	 *
	 * Weak, and swept on use rather than only on destruction: a view is owned by a tab, and a tab that
	 * closes takes it with it without telling anyone here. Not a singleton, because there is no rule
	 * that says only one Unreal Canvas tab may be open, and a "the graph view" accessor would start returning
	 * the wrong one the day a second appears. The console command names the last one registered, which
	 * is the one most recently opened -- and says so, rather than pretending the choice does not exist.
	 */
	static TArray<TWeakPtr<SUnrealCanvasGraphView>> LiveViews;

	TSharedPtr<FUICommandList> CommandList;
	TSharedPtr<SGraphEditor> GraphEditor;
	TStrongObjectPtr<UUnrealCanvasBoardGraph> Graph;

	/** Root first, current last. Empty means nothing is open. */
	TArray<FCanvasStackEntry> CanvasStack;

	/** What the last rebuild managed to draw. Kept only so the debug snapshot can report it: it is the
	 *  same struct OnCanvasShown already carries, and nothing but the sink reads it from here. */
	FUnrealCanvasGraphRebuildStats LastStats;

	/** Where the graph editor (or the empty state) is mounted, so the chrome above it survives a
	 *  document change instead of being rebuilt with it. */
	TSharedPtr<SBox> GraphHost;
	TSharedPtr<SHorizontalBox> BreadcrumbTrail;

	/** Holds the graph and, when a node is maximized, the overlay over it. Over the graph host only,
	 *  not over the whole widget: the breadcrumb stays readable, which is what tells the user the
	 *  maximized result belongs to the canvas they are still in. */
	TSharedPtr<SOverlay> GraphOverlay;
	TSharedPtr<SUnrealCanvasMaximizedView> MaximizedView;

	/**
	 * Unreal Canvas node ids in the order they entered the selection. Maintained by `ReportSelection`.
	 *
	 * The set SGraphEditor hands over says *what* is selected and cannot say *when* each thing joined,
	 * so this is derived by differencing: ids that left are dropped, ids that arrived are appended. That
	 * is exact for the gesture compare is built on -- click, then Ctrl+click -- and approximate for a
	 * box select, where several arrive in one report and their relative order comes out of the set. That
	 * is the honest limit and it is the right trade: a marquee over two nodes is not a statement about
	 * which one is on the left.
	 */
	TArray<FString> SelectionOrder;

	/** Painted behind the graph panel, whose own backdrop is switched off when this one has a surface.
	 *  Outlives every rebuild -- it follows the panel rather than containing it -- so the fill does not
	 *  flash between a navigation and the graph that replaces it. */
	TSharedPtr<SUnrealCanvasGraphBackdrop> Backdrop;

	FOnUnrealCanvasBoardShown OnCanvasShown;
	FOnUnrealCanvasNodeSelected OnNodeSelected;

	/** What navigation is currently doing, or why it could not. On screen because entering a child
	 *  canvas is a network round trip, and a double-click that appears to do nothing for a second is
	 *  indistinguishable from one that did nothing at all. */
	FText NavStatus;

	/** Bumped on every navigation. An in-flight fetch whose serial no longer matches has been
	 *  superseded -- the user double-clicked something else, or went back -- and must not push. */
	uint32 NavSerial = 0;

	/** True while a framing timer is pending, so a burst of rebuilds schedules one. */
	bool bFramePending = false;

	/** True while a focus-handback timer is pending, so closing twice in a frame schedules one. */
	bool bRefocusPending = false;
};
