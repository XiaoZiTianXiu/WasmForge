// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"
#include "UnrealCanvasFaceEdits.h"
#include "UnrealCanvasFaceLayout.h"
#include "Widgets/SCompoundWidget.h"

/**
 * A tile in flight: which leaf is being dragged, and whether it is already on the face.
 *
 * The distinction is the whole reason this carries a flag rather than just a ref: a leaf already in
 * the layout has to be MOVED (removed and re-dropped as one operation, so one drag is one undo
 * step), while one coming from the palette is PLACED. Deciding that at the drop site from the tree
 * would work too, and would be a second answer to a question the drag source already knows.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasFaceTileDragDropOp : public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FUnrealCanvasFaceTileDragDropOp, FDragDropOperation)

	static TSharedRef<FUnrealCanvasFaceTileDragDropOp> New(
		const FUnrealCanvasFaceTileRef& InRef, bool bInOnFace, const FText& InLabel);

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override;

	FUnrealCanvasFaceTileRef Ref;

	/** True when Ref is already a leaf of the layout. */
	bool bOnFace = false;

	FText Label;
};

/** One drop, resolved: what was dragged, what it was aimed at, and which edge of it. */
struct FUnrealCanvasFaceDrop
{
	FUnrealCanvasFaceTileRef Dropped;

	/** True when Dropped was already a leaf of the layout -- a move rather than a placement. */
	bool bDroppedWasOnFace = false;

	/** The tile aimed at. Meaningless when bOntoFace: there is no target, the face itself is. */
	FUnrealCanvasFaceTileRef Target;

	/** True when the drop landed on the face rather than on one of its tiles: a new top-level band. */
	bool bOntoFace = false;

	EUnrealCanvasFaceDropEdge Edge = EUnrealCanvasFaceDropEdge::Left;
};

DECLARE_DELEGATE_OneParam(FOnUnrealCanvasFaceDrop, const FUnrealCanvasFaceDrop&);
DECLARE_DELEGATE_OneParam(FOnUnrealCanvasFaceTileRemoved, const FUnrealCanvasFaceTileRef&);

/**
 * Designer chrome around one thing that can be dragged, dropped onto, or taken off the face.
 *
 * Deliberately one widget for three surfaces -- a tile on the face, a chip in the palette, and the
 * face's own backdrop -- because they differ only in which of those three verbs they answer to, and
 * the interesting part (which edge is the pointer over, and what does that mean) is identical for
 * all three. Splitting them would put `DropZoneAt` at three call sites, which is how three call
 * sites end up disagreeing about what a corner means.
 *
 * It draws no tile of its own: the content is whatever FUnrealCanvasFaceTileBuilder makes, which is the
 * same widget the node body draws. That is the point of the designer -- what you arrange here is
 * what the node shows, not a diagram of it.
 *
 * The one thing it decides for itself is the drop highlight, and it draws the band at the size the
 * dropped tile will actually take (the new leaf's default share of the split it creates) rather
 * than a token stripe on the edge. The pointer's question is "how will this look", so the answer
 * should be the shape, not the direction.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasFaceDesignSlot : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFaceDesignSlot)
		: _IsFace(false)
		, _IsOnFace(false)
		, _CanDrag(true)
		, _DropBand(UnrealCanvasFaceEdits::DefaultDropBand)
		{}

		/** The leaf this slot stands for. Unused when IsFace. */
		SLATE_ARGUMENT(FUnrealCanvasFaceTileRef, Ref)

		/** This slot IS the face: drops on it are new top-level bands, and it is neither draggable
		 *  nor removable. */
		SLATE_ARGUMENT(bool, IsFace)

		/** Ref is currently a leaf of the layout, so it can be moved and taken off. */
		SLATE_ARGUMENT(bool, IsOnFace)

		SLATE_ARGUMENT(bool, CanDrag)

		/** Fraction of the slot each edge zone occupies. The face passes 0.5, which makes every point
		 *  on it resolve to its nearest edge -- there is no "middle of the face" that should refuse a
		 *  drop, whereas the middle of a TILE is exactly that. */
		SLATE_ARGUMENT(float, DropBand)

		/** What the drag decorator says, and what the designer names in its status line. */
		SLATE_ARGUMENT(FText, Label)

		SLATE_EVENT(FOnUnrealCanvasFaceDrop, OnTileDropped)
		SLATE_EVENT(FOnUnrealCanvasFaceTileRemoved, OnTileRemoved)

		SLATE_DEFAULT_SLOT(FArguments, Content)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget interface
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual int32 OnPaint(
		const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	//~ End SWidget interface

private:
	/** The edge zone under a pointer at this position, or unset in a tile's central dead zone. */
	TOptional<EUnrealCanvasFaceDropEdge> ZoneAt(const FGeometry& Geometry, const FVector2f& ScreenSpacePosition) const;

	EVisibility GetRemoveVisibility() const;
	FReply OnRemoveClicked();

	FUnrealCanvasFaceTileRef Ref;
	FText Label;

	bool bIsFace = false;
	bool bIsOnFace = false;
	bool bCanDrag = true;
	float DropBand = UnrealCanvasFaceEdits::DefaultDropBand;

	/** Live only while a drag is over this slot. Kept here rather than in the designer so that a
	 *  mouse move repaints one slot instead of rebuilding the face. */
	TOptional<EUnrealCanvasFaceDropEdge> HoverEdge;

	FOnUnrealCanvasFaceDrop OnTileDropped;
	FOnUnrealCanvasFaceTileRemoved OnTileRemoved;
};
