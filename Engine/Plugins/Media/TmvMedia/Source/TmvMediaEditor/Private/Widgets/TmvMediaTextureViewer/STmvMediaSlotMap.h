// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Math/Vector2D.h"
#include "TmvMediaResidency.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

/**
 * The slots of a shared tile pool, one cell per slot in slot order, which is byte order. Cells are colored by what the
 * slot holds, and by whether it belongs to the selected owner, to another mip of the same frame or to another frame.
 * Hovering a cell describes the slot.
 */
class STmvMediaSlotMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STmvMediaSlotMap) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** A pool owner: the tiles of one mip level of one frame. */
	struct FOwnerInfo
	{
		int32 FrameId = INDEX_NONE;
		int32 MipLevel = 0;
	};

	/** InOwners are the pool's live owners, by owner id. */
	void SetSlots(TArray<FTmvMediaTileSlot>&& InSlots, int32 InSelectedOwnerId, int64 InSlotBytes, TMap<int32, FOwnerInfo>&& InOwners);

	/** Swatches and labels for the cell colors. */
	static TSharedRef<SWidget> MakeLegend();

	//~ Begin SWidget
	virtual int32 OnPaint(
		const FPaintArgs& InArgs,
		const FGeometry& InAllottedGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 InLayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bInParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float InLayoutScaleMultiplier) const override;
	virtual FReply OnMouseMove(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& InMouseEvent) override;
	//~ End SWidget

private:
	/** The largest cell size, and its column count, that fit InNumSlots into InLocalSize. */
	static void ComputeGridLayout(const FVector2D& InLocalSize, int32 InNumSlots, float& OutCellSize, int32& OutNumColumns);

	FLinearColor GetSlotColor(const FTmvMediaTileSlot& InSlot) const;
	FText GetHoveredSlotText() const;
	bool IsSameFrameOwner(int32 InOwnerId) const;

	TArray<FTmvMediaTileSlot> Slots;
	int32 SelectedOwnerId = INDEX_NONE;
	int32 SelectedFrameId = INDEX_NONE;
	TMap<int32, FOwnerInfo> Owners;
	int64 SlotBytes = 0;

	/** The grid of the last paint, so hit testing matches the screen. */
	mutable float PaintedCellSize = 0.0f;
	mutable int32 PaintedNumColumns = 0;

	int32 HoveredSlotIndex = INDEX_NONE;

	/** Below the minimum the grid is clipped rather than shrunk. */
	static constexpr float MinCellSize = 2.0f;
	static constexpr float MaxCellSize = 24.0f;
};
