// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFaceLayout.h"
#include "Widgets/UnrealCanvasFaceTileBuilder.h"
#include "Widgets/SCompoundWidget.h"

class FUnrealCanvasBoardDoc;

/**
 * A workflow node's face: the tiles the author chose to surface, instead of the graph inside.
 *
 * The arrangement is solved by FUnrealCanvasFace (UnrealCanvasClient), the tiles are built by
 * FUnrealCanvasFaceTileBuilder, and SUnrealCanvasFacePanel places each one at its solved rect. So there is no
 * layout logic here at all, and no tile-building either -- this widget owns exactly one thing, the
 * asynchronous arrival of the child canvas. That split is the point: the rules live once, headless,
 * where the corpus gate can compare them against the web UI's own layout code; the tiles live once,
 * so the face designer authors against the same picture the node body draws.
 *
 * The tiles point at nodes in ANOTHER canvas (the workflow's child), so this widget is inherently
 * asynchronous: it draws its shape immediately and fills the tiles in when that document lands. The
 * shape-first order is deliberate -- a face that pops into existence at full size once the network
 * answers reads as a glitch, and the shape is knowable without the child.
 *
 * Nothing here asks what KIND a node is. A tile shows whatever its inner node resolved to, through
 * the same preview registry the node body uses.
 */
class SUnrealCanvasFace : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFace) {}

		/**
		 * The node's own size, used only to ESTIMATE how big each tile will be drawn -- which is what
		 * lets an image preview ask for a mip instead of decoding a 4K original into a 200px hole.
		 *
		 * An estimate because a preview is built before the face is ever arranged, and because this is
		 * the node, not the body it gets after the title bar. Both errors are upward, so a tile asks for
		 * a slightly larger mip than it needs; the arrangement itself uses the real geometry and does
		 * not consult this at all.
		 */
		SLATE_ARGUMENT(FVector2f, BodySize)

		/** The canvas the workflow node itself lives in. Only used to resolve input previews, which
		 *  show what is wired INTO the workflow node and so live one level up. */
		SLATE_ARGUMENT(TSharedPtr<FUnrealCanvasBoardDoc>, ParentDoc)

		/** The workflow node's id in ParentDoc. Same reason. */
		SLATE_ARGUMENT(FString, ParentNodeId)

		/** What the host says this face's live tiles are worth in the live-media pool right now --
		 *  selection, typically. Forwarded to every tile; see FUnrealCanvasPreviewContext::LiveMediaBonus. */
		SLATE_ATTRIBUTE(int32, LiveMediaBonus)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FUnrealCanvasFace& InFace);

private:
	/** Rebuilds ChildSlot from Face + whatever child document is in hand (possibly none). */
	void RebuildContent();

	/**
	 * Rebuild NEXT tick, coalescing everything asked for between now and then.
	 *
	 * Deferred because the ask arrives from inside a control the rebuild destroys: an input tile writes
	 * a param, the face has to re-resolve every OTHER tile against it (a model choice changes what an
	 * aspect-ratio tile even is), and doing that synchronously would delete the combo box whose
	 * OnSelectionChanged is still on the stack. Same pattern, same reason, as SUnrealCanvasDetailsPanel.
	 */
	void RequestRebuild();
	EActiveTimerReturnType RebuildOnTick(double InCurrentTime, float InDeltaTime);

	FUnrealCanvasFace Face;

	/** Holds the child doc, and turns each leaf into its widget. */
	TSharedPtr<FUnrealCanvasFaceTileBuilder> Tiles;

	bool bRebuildQueued = false;
};
