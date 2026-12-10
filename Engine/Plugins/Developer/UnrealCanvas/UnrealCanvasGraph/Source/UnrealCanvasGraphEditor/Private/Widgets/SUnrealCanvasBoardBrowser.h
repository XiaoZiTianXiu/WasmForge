// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasServerClient.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FUnrealCanvasBoardDoc;
class SUnrealCanvasDetailsPanel;
class SUnrealCanvasGraphView;
class SSearchBox;
struct FUnrealCanvasBoardShown;
struct FUnrealCanvasNodeSelected;

/**
 * The "Unreal Canvas (Native)" tab: pick a canvas from the server and open it.
 *
 * Everything here is asynchronous and everything it shows about a canvas comes from the server --
 * the list, the document, and the node-kind manifest that says what the kinds in that document
 * mean. There is no local canvas index and no C++ kind table by design.
 *
 * Interactive widgets carry stable `Unreal Canvas.*` tags (FTagMetaData) so the agent test harness can
 * locate them by tag rather than by widget type or on-screen text, both of which move. Adding the
 * tag at construction is what keeps the automated suite from rotting as this panel grows.
 */
class SUnrealCanvasBoardBrowser : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasBoardBrowser) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	using FCanvasPtr = TSharedPtr<FUnrealCanvasBoardListItem>;

	/** `UnrealCanvas.Canvas.Open <idPrefix>` -- see the command's registration for why it exists. Public
	 *  only because the console delegate is a free function; nothing else should call it. */
	static void OpenFromConsole(const TArray<FString>& Args);

private:
	/** Every open browser, most recently opened last. Weak, and swept by the console command rather
	 *  than in the destructor -- the same shape SUnrealCanvasGraphView uses for `UnrealCanvas.Graph.Focus`. */
	static TArray<TWeakPtr<SUnrealCanvasBoardBrowser>> LiveBrowsers;

	// ── Server round trips ───────────────────────────────────────────────────
	void RefreshCanvasList();
	void FetchManifest();

	/** Asks the server where its storage lives and hands the read-ordered roots to the result cache.
	 *  Until this lands, no node body can find a result file, so it is started at construction rather
	 *  than on first need -- a thumbnail that appears a second late is fine, one that never appears
	 *  because nobody asked is not. */
	void FetchStorageRoots();

	void OpenCanvas(FCanvasPtr Canvas);

	// ── List ─────────────────────────────────────────────────────────────────
	TSharedRef<ITableRow> MakeCanvasRow(FCanvasPtr Canvas, const TSharedRef<STableViewBase>& OwnerTable);
	void OnCanvasSelected(FCanvasPtr Canvas, ESelectInfo::Type SelectInfo);

	/**
	 * Re-read the canvas that is already open, when its row is clicked again.
	 *
	 * A refresh gesture is not a nicety here: the whole point of this editor is that it is a *second*
	 * client of a document the web UI can be editing at the same time, and selection-driven opening
	 * gives a canvas exactly one load for as long as it stays selected. `RefreshShownCanvas` is not
	 * the same thing -- it redraws from the document in memory, which is the stale copy.
	 */
	void OnCanvasClicked(FCanvasPtr Canvas);
	void OnFilterChanged(const FText& NewText);
	void ApplyFilter();

	/**
	 * Summarises whichever canvas the graph view is showing: counts, faces, and which kinds the
	 * manifest does not know.
	 *
	 * Driven by the graph view's OnCanvasShown rather than called after opening, because the canvas on
	 * screen is not necessarily the canvas this panel opened -- the user can be two subgraphs deep.
	 * A summary that kept describing the root would be describing something nobody is looking at.
	 */
	void SummariseShownCanvas(const FUnrealCanvasBoardShown& Shown);

	/** Hands the graph's selection to the details panel. A pass-through, deliberately: the browser
	 *  does not read the selection itself, so there is no second interpretation of it to drift. */
	void ShowNodeDetails(const FUnrealCanvasNodeSelected& Selected);

	/**
	 * Redraw the canvas on screen because something it depends on has arrived.
	 *
	 * The node-kind manifest and the storage roots both land after a canvas is already open and both
	 * change what a node draws. This deliberately refreshes rather than re-opens: re-opening would
	 * work, and would also teleport a user who had navigated into a subgraph back to the root the
	 * moment a background fetch completed.
	 */
	void RefreshShownCanvas();

	/** Every canvas the server listed, newest first. */
	TArray<FCanvasPtr> AllCanvases;

	/** The subset currently shown, after the search box. */
	TArray<FCanvasPtr> VisibleCanvases;

	TSharedPtr<SListView<FCanvasPtr>> CanvasListView;
	TSharedPtr<SSearchBox> FilterBox;
	TSharedPtr<SUnrealCanvasGraphView> GraphView;
	TSharedPtr<SUnrealCanvasDetailsPanel> DetailsPanel;
	FText FilterText;

	/** The canvas this panel opened -- the ROOT of the graph view's stack, which is not necessarily
	 *  the canvas on screen once the user has entered a subgraph. Held as the raw document -- see
	 *  FUnrealCanvasBoardDoc on why. */
	TSharedPtr<FUnrealCanvasBoardDoc> OpenDoc;

	// ── What the panel is currently saying ───────────────────────────────────
	FText StatusText;
	FText SummaryName;
	FText SummaryCanvasId;
	FText SummaryNodeCount;
	FText SummaryEdgeCount;
	FText SummaryUnknownKinds;
	FText SummaryKindHistogram;

	/** How much of this canvas is faces: nodes whose params say what to draw instead of the graph
	 *  inside, and how many tiles that adds up to. A face renders nothing like a normal node body, so
	 *  "did the faces come through" is a separate question from "did the nodes draw" and gets its own
	 *  line -- and it is the number the replay suite asserts on. */
	FText SummaryFaces;

	/** The storage roots in the server's read order, or why there are none. On screen because a canvas
	 *  full of empty node bodies has exactly two causes -- no results, or the wrong roots -- and this
	 *  is the line that tells them apart without attaching a debugger. */
	FText SummaryStorageRoots;

	/** What the graph actually managed to draw, versus what the document contains. Separate from the
	 *  document counts on purpose: "41 nodes / 41 drawn" and "41 nodes / 38 drawn" must not look
	 *  the same, and the second is the one worth acting on. */
	FText SummaryRendered;

	/** True while a list or document request is in flight, so the UI can say so and not stack requests. */
	bool bBusy = false;

	/** True once the server has answered with a list, however long. Gates the count line so a filter
	 *  applied during startup cannot overwrite "Connecting…" with "0 canvas(es)." */
	bool bListLoaded = false;
};
