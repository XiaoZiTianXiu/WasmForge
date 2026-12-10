// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Widgets/SPanel.h"

/**
 * N previews in a grid, sharing one view. The other half of compare: a seam shows whether two results
 * differ, a grid shows a set. Two wipe, three or more grid -- the threshold the web UI uses.
 *
 * A custom panel rather than SUniformGridPanel because the column count depends on the AREA, which is
 * not known until layout. Cells are chosen to be as square as possible; a fixed count laid three
 * portraits into a 2x2 and letterboxed each into a third of its cell.
 *
 * Cell zero owns the mouse and is marked on screen; the rest are hit-test-invisible and follow whatever
 * it reports through `IUnrealCanvasNavigablePreview`. Letting every cell drive would mean N view states to keep
 * equal, and a follower that only approximates a restore (a mesh orbit is a ratio) would push its own
 * rounding back at the others.
 *
 * Nothing here knows what a result is -- it takes built previews and their faces, so any mix of images,
 * videos and meshes works with no code per combination.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasCompareGrid : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasCompareGrid)
		{
			_Clipping = EWidgetClipping::ClipToBounds;
		}

		/** The cells, in selection order. The first is the leader. */
		SLATE_ARGUMENT(TArray<FUnrealCanvasBuiltPreview>, Cells)

	SLATE_END_ARGS()

	SUnrealCanvasCompareGrid();

	void Construct(const FArguments& InArgs);

	//~ SWidget
	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FChildren* GetChildren() override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** How many cells are mounted. The column count beside it is the part that describes the layout. */
	int32 GetCellCount() const { return Cells.Num(); }

	/** The layout rule: columns for a given area and cell count. Static and pure so it can be asserted
	 *  without mounting a widget. */
	static int32 ColumnsFor(int32 CellCount, const FVector2D& Area);

	/** Columns the last layout pass actually used. Zero before the first. */
	int32 GetColumnCount() const { return LastColumns; }

	/** Whether the cells share a view rather than merely sitting next to each other: the leader and at
	 *  least one follower both have a navigation face. Whether a follower accepts a push is its own call. */
	bool IsLinked() const;

	/** What a cell is showing, asked of the viewer -- reporting our own pushes would agree with itself
	 *  and never reveal a follower that stopped following. */
	FUnrealCanvasNavigationState GetCellNavigation(int32 Index) const;

private:
	/** Push the leader's view onto every follower, when it changed. Compared on the serialised payload,
	 *  because the payload is the contract and this class must not learn to read its fields. */
	void SyncFollowers();

	/** Push the leader's playhead every tick, unconditionally -- time has no edge to trigger on, so the
	 *  change detection belongs in the follower, which knows what a frame is worth. */
	void SyncFollowerPlayback();

	/** The cells' faces, parallel to `Children`. Held separately because the child widgets are the
	 *  bordered wrappers rather than the previews themselves. */
	TArray<FUnrealCanvasBuiltPreview> Cells;

	/** Slotless: a cell's position is a rule computed from the area, not per-child data. */
	TSlotlessChildren<SWidget> Children;

	/** What was last pushed, serialised. Empty means nothing yet. */
	FString LastPushed;

	/** Written by the const arrange pass, which is the only place the area is known. */
	mutable int32 LastColumns = 0;
};
