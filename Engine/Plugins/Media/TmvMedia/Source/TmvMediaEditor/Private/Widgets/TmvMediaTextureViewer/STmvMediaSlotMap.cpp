// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STmvMediaSlotMap.h"

#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "STmvMediaSlotMap"

namespace UE::TmvMediaEditor::SlotMapColors
{
	static const FLinearColor Free(0.09f, 0.09f, 0.11f, 1.0f);
	static const FLinearColor OwnVisible(0.16f, 0.72f, 0.31f, 1.0f);
	static const FLinearColor OwnEvictable(0.85f, 0.58f, 0.13f, 1.0f);
	static const FLinearColor SameFrameVisible(0.16f, 0.62f, 0.62f, 1.0f);
	static const FLinearColor SameFrameEvictable(0.11f, 0.34f, 0.36f, 1.0f);
	static const FLinearColor OtherFrameVisible(0.32f, 0.36f, 0.64f, 1.0f);
	static const FLinearColor OtherFrameEvictable(0.19f, 0.20f, 0.30f, 1.0f);
	static const FLinearColor Hovered(1.0f, 1.0f, 1.0f, 1.0f);
}

void STmvMediaSlotMap::Construct(const FArguments& InArgs)
{
	SetToolTipText(TAttribute<FText>::CreateSP(this, &STmvMediaSlotMap::GetHoveredSlotText));
}

void STmvMediaSlotMap::SetSlots(TArray<FTmvMediaTileSlot>&& InSlots, int32 InSelectedOwnerId, int64 InSlotBytes, TMap<int32, FOwnerInfo>&& InOwners)
{
	Slots = MoveTemp(InSlots);
	SelectedOwnerId = InSelectedOwnerId;
	SlotBytes = InSlotBytes;
	Owners = MoveTemp(InOwners);

	const FOwnerInfo* Selected = Owners.Find(SelectedOwnerId);
	SelectedFrameId = Selected ? Selected->FrameId : INDEX_NONE;

	if (!Slots.IsValidIndex(HoveredSlotIndex))
	{
		HoveredSlotIndex = INDEX_NONE;
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

bool STmvMediaSlotMap::IsSameFrameOwner(int32 InOwnerId) const
{
	// Two owners that haven't uploaded a frame yet aren't the same frame.
	if (SelectedFrameId == INDEX_NONE)
	{
		return false;
	}

	const FOwnerInfo* Owner = Owners.Find(InOwnerId);
	return Owner && Owner->FrameId == SelectedFrameId;
}

TSharedRef<SWidget> STmvMediaSlotMap::MakeLegend()
{
	using namespace UE::TmvMediaEditor::SlotMapColors;

	TSharedRef<SHorizontalBox> Legend = SNew(SHorizontalBox);

	auto AddEntry = [&Legend](const FLinearColor& InColor, const FText& InLabel)
	{
		Legend->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SBox)
			.WidthOverride(10.0f)
			.HeightOverride(10.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(InColor)
			]
		];

		Legend->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 12.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(InLabel)
		];
	};

	AddEntry(OwnVisible, LOCTEXT("LegendOwnVisible", "This mip, visible"));
	AddEntry(OwnEvictable, LOCTEXT("LegendOwnEvictable", "This mip, evictable"));
	AddEntry(SameFrameVisible, LOCTEXT("LegendSameFrameVisible", "Same frame, visible"));
	AddEntry(SameFrameEvictable, LOCTEXT("LegendSameFrameEvictable", "Same frame, evictable"));
	AddEntry(OtherFrameVisible, LOCTEXT("LegendOtherFrameVisible", "Other frame, visible"));
	AddEntry(OtherFrameEvictable, LOCTEXT("LegendOtherFrameEvictable", "Other frame, evictable"));
	AddEntry(Free, LOCTEXT("LegendFree", "Free"));

	return Legend;
}

void STmvMediaSlotMap::ComputeGridLayout(const FVector2D& InLocalSize, int32 InNumSlots, float& OutCellSize, int32& OutNumColumns)
{
	OutCellSize = MinCellSize;
	OutNumColumns = 1;

	if (InNumSlots <= 0 || InLocalSize.X < MinCellSize || InLocalSize.Y < MinCellSize)
	{
		return;
	}

	// Whole-unit steps keep cell edges on pixels at a 1.0 DPI scale.
	for (float CellSize = MaxCellSize; CellSize >= MinCellSize; CellSize -= 1.0f)
	{
		const int32 NumColumns = FMath::FloorToInt32(InLocalSize.X / CellSize);
		if (NumColumns <= 0)
		{
			continue;
		}

		const int32 NumRows = FMath::DivideAndRoundUp(InNumSlots, NumColumns);
		if (NumRows * CellSize <= InLocalSize.Y)
		{
			OutCellSize = CellSize;
			OutNumColumns = NumColumns;
			return;
		}
	}

	OutNumColumns = FMath::Max(1, FMath::FloorToInt32(InLocalSize.X / MinCellSize));
}

FLinearColor STmvMediaSlotMap::GetSlotColor(const FTmvMediaTileSlot& InSlot) const
{
	using namespace UE::TmvMediaEditor::SlotMapColors;

	const bool bIsVisible = InSlot.State == ETmvMediaTileSlotState::Visible;
	if (InSlot.OwnerId == SelectedOwnerId)
	{
		return bIsVisible ? OwnVisible : OwnEvictable;
	}
	if (IsSameFrameOwner(InSlot.OwnerId))
	{
		return bIsVisible ? SameFrameVisible : SameFrameEvictable;
	}
	return bIsVisible ? OtherFrameVisible : OtherFrameEvictable;
}

int32 STmvMediaSlotMap::OnPaint(
	const FPaintArgs& InArgs,
	const FGeometry& InAllottedGeometry,
	const FSlateRect& InCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 InLayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bInParentEnabled) const
{
	const FSlateBrush* CellBrush = FAppStyle::Get().GetBrush("WhiteBrush");

	ComputeGridLayout(InAllottedGeometry.GetLocalSize(), Slots.Num(), PaintedCellSize, PaintedNumColumns);

	// Quads under the grid stand for every free slot, so only occupied slots cost a draw element: the full rows, then
	// the slots of the last row.
	const int32 NumFullRows = Slots.Num() / PaintedNumColumns;
	const int32 NumLastRowSlots = Slots.Num() % PaintedNumColumns;
	auto DrawFreeArea = [&InAllottedGeometry, &OutDrawElements, InLayerId, CellBrush](const FVector2D& InOffset, const FVector2D& InSize)
	{
		if (InSize.X > 0.0 && InSize.Y > 0.0)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				InLayerId,
				InAllottedGeometry.ToPaintGeometry(InSize, FSlateLayoutTransform(InOffset)),
				CellBrush,
				ESlateDrawEffect::None,
				UE::TmvMediaEditor::SlotMapColors::Free);
		}
	};
	DrawFreeArea(FVector2D::ZeroVector, FVector2D(PaintedNumColumns * PaintedCellSize, NumFullRows * PaintedCellSize));
	DrawFreeArea(FVector2D(0.0, NumFullRows * PaintedCellSize), FVector2D(NumLastRowSlots * PaintedCellSize, PaintedCellSize));

	const int32 CellLayerId = InLayerId + 1;
	const FVector2D CellSize(FMath::Max(1.0f, PaintedCellSize - 1.0f));
	auto GetCellOffset = [this](int32 InSlotIndex)
	{
		return FVector2D((InSlotIndex % PaintedNumColumns) * PaintedCellSize, (InSlotIndex / PaintedNumColumns) * PaintedCellSize);
	};

	for (int32 SlotIndex = 0; SlotIndex < Slots.Num(); ++SlotIndex)
	{
		const FTmvMediaTileSlot& Slot = Slots[SlotIndex];
		if (Slot.State == ETmvMediaTileSlotState::Free)
		{
			continue;
		}

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			CellLayerId,
			InAllottedGeometry.ToPaintGeometry(CellSize, FSlateLayoutTransform(GetCellOffset(SlotIndex))),
			CellBrush,
			ESlateDrawEffect::None,
			GetSlotColor(Slot));
	}

	if (Slots.IsValidIndex(HoveredSlotIndex))
	{
		const FVector2D CellOffset = GetCellOffset(HoveredSlotIndex);
		const TArray<FVector2D> Outline =
		{
			CellOffset,
			CellOffset + FVector2D(CellSize.X, 0.0),
			CellOffset + CellSize,
			CellOffset + FVector2D(0.0, CellSize.Y),
			CellOffset
		};

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			CellLayerId + 1,
			InAllottedGeometry.ToPaintGeometry(),
			Outline,
			ESlateDrawEffect::None,
			UE::TmvMediaEditor::SlotMapColors::Hovered,
			/*bAntialias*/ false);
	}

	return CellLayerId + 2;
}

FVector2D STmvMediaSlotMap::ComputeDesiredSize(float InLayoutScaleMultiplier) const
{
	// The grid fits whatever it is given; this only keeps the splitter from collapsing it.
	return FVector2D(64.0, 64.0);
}

FReply STmvMediaSlotMap::OnMouseMove(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	const FVector2D LocalCursor = FVector2D(InMyGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));

	int32 NewHoveredSlotIndex = INDEX_NONE;
	if (PaintedCellSize > 0.0f && LocalCursor.X >= 0.0 && LocalCursor.Y >= 0.0)
	{
		const int32 Column = FMath::FloorToInt32(LocalCursor.X / PaintedCellSize);
		const int32 Row = FMath::FloorToInt32(LocalCursor.Y / PaintedCellSize);
		const int32 SlotIndex = Row * PaintedNumColumns + Column;
		if (Column < PaintedNumColumns && Slots.IsValidIndex(SlotIndex))
		{
			NewHoveredSlotIndex = SlotIndex;
		}
	}

	if (NewHoveredSlotIndex != HoveredSlotIndex)
	{
		HoveredSlotIndex = NewHoveredSlotIndex;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	return FReply::Unhandled();
}

void STmvMediaSlotMap::OnMouseLeave(const FPointerEvent& InMouseEvent)
{
	SLeafWidget::OnMouseLeave(InMouseEvent);

	if (HoveredSlotIndex != INDEX_NONE)
	{
		HoveredSlotIndex = INDEX_NONE;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FText STmvMediaSlotMap::GetHoveredSlotText() const
{
	if (!Slots.IsValidIndex(HoveredSlotIndex))
	{
		return FText::GetEmpty();
	}

	const FTmvMediaTileSlot& Slot = Slots[HoveredSlotIndex];
	const double OffsetMB = static_cast<double>(HoveredSlotIndex) * SlotBytes / (1024.0 * 1024.0);
	FString Text = FString::Printf(TEXT("Slot %d  -  offset %.2f MB"), HoveredSlotIndex, OffsetMB);

	if (Slot.State == ETmvMediaTileSlotState::Free)
	{
		Text += TEXT("\nFree");
		return FText::FromString(Text);
	}

	Text += FString::Printf(TEXT("\nTile (%d, %d)\n%ls"), Slot.Tile.X, Slot.Tile.Y,
		Slot.State == ETmvMediaTileSlotState::Visible ? TEXT("Visible (pinned)") : TEXT("Evictable"));

	const FOwnerInfo* Owner = Owners.Find(Slot.OwnerId);
	const FString FrameText = Owner && Owner->FrameId != INDEX_NONE
		? FString::Printf(TEXT("frame %d, mip %d"), Owner->FrameId, Owner->MipLevel)
		: Owner ? FString::Printf(TEXT("mip %d, no frame uploaded yet"), Owner->MipLevel) : FString(TEXT("not a live buffer"));
	const TCHAR* Relation = Slot.OwnerId == SelectedOwnerId ? TEXT("  [selected]") : IsSameFrameOwner(Slot.OwnerId) ? TEXT("  [same frame]") : TEXT("");
	Text += FString::Printf(TEXT("\nOwner %d - %ls%ls"), Slot.OwnerId, *FrameText, Relation);

	if (Slot.LruRank != INDEX_NONE)
	{
		Text += FString::Printf(TEXT("\nLRU rank %d (0 = most recently used)"), Slot.LruRank);
	}

	return FText::FromString(Text);
}

#undef LOCTEXT_NAMESPACE
