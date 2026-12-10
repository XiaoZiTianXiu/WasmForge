// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Attribute.h"
#include "Widgets/SCompoundWidget.h"

class FJsonObject;

/**
 * What a container shows when its child canvas names no deliverable: a recency-ranked grid of the most
 * recent work inside it.
 *
 * This is the third and last of a container's display modes (a face, a resolved single output, this),
 * and the one every subcanvas and every mid-construction subgraph lands in. Without it those nodes are
 * grey boxes -- 37 of the 115 blank bodies on the real corpus, concentrated on three canvases that a
 * demo would open.
 *
 * The ranking is not here. `UnrealCanvasContainerDisplay::ResolveGrid` owns it, headless, so it can be
 * compared against the web UI's own `subcanvasGridCandidates` over the whole canvas corpus -- the same
 * split, and the same reason, as FUnrealCanvasFace and SUnrealCanvasFacePanel. What this widget owns is the two
 * things a ranking cannot answer: whether a cell has an image ON DISK (which decides between a picture,
 * a nested mini-grid and a letter), and the asynchronous arrival of the documents it needs.
 *
 * Nothing here asks what kind a node is. A cell shows whatever its node resolved to, through the same
 * preview chain the node body and the face tiles use; the only thing read per-kind is the manifest's
 * colour, for the placeholder.
 */

class FUnrealCanvasNodeKindManifest;

DECLARE_DELEGATE_OneParam(FUnrealCanvasOnCanvasNeeded, const FString& /*CanvasId*/);

class SUnrealCanvasSubcanvasGrid : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasSubcanvasGrid)
		: _Depth(0)
	{}

		/**
		 * The box the grid will fill. Used for two things and nothing else: its aspect picks columns x
		 * rows, and a cell's share of it is the size a preview is asked to decode for.
		 *
		 * An estimate -- previews are built before the grid is arranged -- and the error is upward, so a
		 * cell asks for a slightly larger mip than it needs. The arrangement itself is Slate's, against
		 * the real geometry.
		 */
		SLATE_ARGUMENT(FVector2f, BodySize)

		/** 0 for the grid in a node body; incremented for each nested mini-grid. Gates the recursion and
		 *  shrinks the gaps and the placeholder text, matching the web. */
		SLATE_ARGUMENT(int32, Depth)

		/** What the host says these cells are worth in the live-media pool. Forwarded to every preview. */
		SLATE_ATTRIBUTE(int32, LiveMediaBonus)

		/** Shown at depth 0 when the child canvas holds nothing worth a cell. A nested grid draws nothing
		 *  in the same situation -- its cell falls back to a letter instead. */
		SLATE_ARGUMENT(FText, EmptyLabel)

		/**
		 * Called for every canvas document the ranking needed and did not have.
		 *
		 * Raised rather than fetched here because the fetch belongs to whoever can rebuild: this widget
		 * has no way to re-run its own construction, and a grid that requested documents it could not
		 * react to would fetch the whole nesting tree and draw none of it.
		 */
		SLATE_EVENT(FUnrealCanvasOnCanvasNeeded, OnCanvasNeeded)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FString& InChildCanvasId);

	/** How many cells were drawn. Zero means the empty state -- what the display sweep measures. */
	int32 GetCellCount() const { return CellCount; }

private:
	/** The letter tile: a node's initial in its kind's colour, which is what the web falls back to when
	 *  a cell has no image and no nested grid to show. */
	TSharedRef<SWidget> MakePlaceholder(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FUnrealCanvasNodeKindManifest* Manifest,
		int32 Depth) const;

	int32 CellCount = 0;
};
