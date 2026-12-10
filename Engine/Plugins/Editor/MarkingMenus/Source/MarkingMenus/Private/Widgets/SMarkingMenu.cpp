// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SMarkingMenu.h"

#include "Containers/Array.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Geometry.h"
#include "Layout/MarkingMenuGeometry.h"
#include "Layout/PaintGeometry.h"
#include "Layout/SlateRect.h"
#include "MarkingMenuTypes.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Rendering/DrawElements.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "Styling/WidgetStyle.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Textures/SlateIcon.h"
#include "Types/PaintArgs.h"
#include "Widgets/MarkingMenuItemBox.h"
#include "Widgets/MarkingMenuViewState.h"

namespace UE::MarkingMenus::Private::MarkingMenuWidget
{
	static constexpr int32 RingSegmentCount = 32;
	static constexpr float RingThickness = 1.0f;
	static constexpr float CursorLineThickness = 2.0f;

	static constexpr float DisabledAlpha = 0.4f;

	/** Everything the box helper needs that is the same for every box of one paint pass. */
	struct FMarkingMenuBoxStyle
	{
		const FGeometry& Geometry;
		const FWidgetStyle& WidgetStyle;
		const TSharedRef<FSlateFontMeasure>& FontMeasure;
		const FSlateFontInfo& Font;
		const FSlateBrush* ItemBrush;
		const FSlateBrush* HighlightBrush;
		FLinearColor WidgetTint;
		FLinearColor ForegroundColor;
		FLinearColor SelectionColor;
		int32 BoxLayer;
		int32 ContentLayer;
	};

	/**
	 * Draws one item box at InBoxTopLeft with InBoxSize. The content is placed relative to it, with the label centered vertically.
	 * With bInCenterContent the icon and label are centered horizontally as one group, clear of the check and arrow; otherwise they are left-aligned.
	 */
	static void DrawMarkingMenuBox(FSlateWindowElementList& OutDrawElements, const FMarkingMenuBoxStyle& InStyle, const FMarkingMenuViewItem& InItem, bool bInHighlighted, bool bInCenterContent, const FVector2f& InBoxTopLeft, const FVector2f& InBoxSize)
	{
		const float ItemAlpha = InItem.bEnabled ? 1.0f : DisabledAlpha;

		const FSlateBrush* IconBrush = InItem.Icon.IsSet() ? InItem.Icon.GetOptionalIcon() : nullptr;
		const float IconWidth = IconBrush != nullptr ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
		const float ArrowWidth = InItem.bIsSubMenu ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
		const FVector2f LabelSize = InStyle.FontMeasure->Measure(InItem.Label, InStyle.Font);
		const float CenterY = InBoxTopLeft.Y + InBoxSize.Y * 0.5f;

		// Brushes keep their color in their tint, which MakeBox does not apply by itself.
		const FSlateBrush* BoxBrush = bInHighlighted ? InStyle.HighlightBrush : InStyle.ItemBrush;
		FLinearColor BoxColor = BoxBrush->GetTint(InStyle.WidgetStyle) * (bInHighlighted ? InStyle.SelectionColor : InStyle.WidgetTint);
		BoxColor.A *= ItemAlpha;
		FSlateDrawElement::MakeBox(OutDrawElements, InStyle.BoxLayer, InStyle.Geometry.ToPaintGeometry(InBoxSize, FSlateLayoutTransform(InBoxTopLeft)), BoxBrush, ESlateDrawEffect::None, BoxColor);

		float ContentLeft = InBoxTopLeft.X + MarkingMenuItemPaddingX;
		if (bInCenterContent)
		{
			const float CheckWidth = InItem.bChecked ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
			ContentLeft = InBoxTopLeft.X + GetMarkingMenuItemContentLeft(InBoxSize.X, IconWidth + LabelSize.X, CheckWidth + ArrowWidth);
		}
		if (IconBrush != nullptr)
		{
			FLinearColor IconColor = IconBrush->GetTint(InStyle.WidgetStyle) * InStyle.WidgetTint;
			IconColor.A *= ItemAlpha;
			const FVector2f IconTopLeft(ContentLeft, CenterY - MarkingMenuItemIconSize * 0.5f);
			FSlateDrawElement::MakeBox(OutDrawElements, InStyle.ContentLayer, InStyle.Geometry.ToPaintGeometry(FVector2f(MarkingMenuItemIconSize, MarkingMenuItemIconSize), FSlateLayoutTransform(IconTopLeft)), IconBrush, ESlateDrawEffect::None, IconColor);
			ContentLeft += IconWidth;
		}

		FLinearColor LabelColor = InStyle.ForegroundColor;
		LabelColor.A *= ItemAlpha;
		const FVector2f LabelTopLeft(ContentLeft, CenterY - LabelSize.Y * 0.5f);
		FSlateDrawElement::MakeText(OutDrawElements, InStyle.ContentLayer, InStyle.Geometry.ToPaintGeometry(LabelSize, FSlateLayoutTransform(LabelTopLeft)), InItem.Label, InStyle.Font, ESlateDrawEffect::None, LabelColor);

		// The arrow owns the right end, so a checked submenu item (not expected in practice) keeps the check just left of it.
		float TrailingRight = InBoxTopLeft.X + InBoxSize.X - MarkingMenuItemPaddingX;
		if (InItem.bIsSubMenu)
		{
			const FSlateBrush* ArrowBrush = FAppStyle::GetBrush("Menu.SubMenuIndicator");
			FLinearColor ArrowColor = ArrowBrush->GetTint(InStyle.WidgetStyle) * InStyle.WidgetTint;
			ArrowColor.A *= ItemAlpha;
			const FVector2f ArrowTopLeft(TrailingRight - MarkingMenuItemIconSize, CenterY - MarkingMenuItemIconSize * 0.5f);
			FSlateDrawElement::MakeBox(OutDrawElements, InStyle.ContentLayer, InStyle.Geometry.ToPaintGeometry(FVector2f(MarkingMenuItemIconSize, MarkingMenuItemIconSize), FSlateLayoutTransform(ArrowTopLeft)), ArrowBrush, ESlateDrawEffect::None, ArrowColor);
			TrailingRight -= ArrowWidth;
		}

		if (InItem.bChecked)
		{
			const FSlateBrush* CheckBrush = FAppStyle::GetBrush("Icons.Check");
			const FVector2f CheckTopLeft(TrailingRight - MarkingMenuItemIconSize, CenterY - MarkingMenuItemIconSize * 0.5f);
			FSlateDrawElement::MakeBox(OutDrawElements, InStyle.ContentLayer, InStyle.Geometry.ToPaintGeometry(FVector2f(MarkingMenuItemIconSize, MarkingMenuItemIconSize), FSlateLayoutTransform(CheckTopLeft)), CheckBrush, ESlateDrawEffect::None, LabelColor);
		}
	}
}

void SMarkingMenu::Construct(const FArguments& InArgs)
{
	ViewState = InArgs._ViewState;

	// The view state changes every frame without invalidating this widget, so a cached paint would go stale.
	ForceVolatile(true);
	SetCanTick(false);
}

int32 SMarkingMenu::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace UE::MarkingMenus::Private::MarkingMenuWidget;

	if (!ViewState.IsValid() || !ViewState->bMenuVisible)
	{
		return LayerId;
	}

	const FMarkingMenuViewState& State = *ViewState;

	// The view state holds desktop pixels, but paint geometry is rooted at the window, so the window's desktop offset
	// comes off first. Local space is then in Slate units, the unit of SelectionRadius and the slot box geometry.
	const FVector2f WindowToDesktop = Args.GetWindowToDesktopTransform();
	const FVector2f Origin = AllottedGeometry.AbsoluteToLocal(State.OriginScreen - WindowToDesktop);
	const FVector2f Cursor = AllottedGeometry.AbsoluteToLocal(State.CursorScreen - WindowToDesktop);

	const FLinearColor WidgetTint = InWidgetStyle.GetColorAndOpacityTint();
	const FLinearColor ForegroundColor = FAppStyle::GetSlateColor("DefaultForeground").GetColor(InWidgetStyle) * WidgetTint;
	const FLinearColor SelectionColor = FAppStyle::GetSlateColor("SelectionColor").GetColor(InWidgetStyle) * WidgetTint;
	const FPaintGeometry LocalPaintGeometry = AllottedGeometry.ToPaintGeometry();

	const int32 GuideLayer = LayerId;
	const int32 BoxLayer = GuideLayer + 1;
	const int32 ContentLayer = BoxLayer + 1;
	int32 MaxLayerId = GuideLayer;

	TArray<FVector2f> RingPoints;
	RingPoints.Reserve(RingSegmentCount + 1);
	for (int32 PointIndex = 0; PointIndex <= RingSegmentCount; ++PointIndex)
	{
		const float Angle = UE_TWO_PI * static_cast<float>(PointIndex) / static_cast<float>(RingSegmentCount);
		RingPoints.Add(Origin + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * State.SelectionRadius);
	}
	FSlateDrawElement::MakeLines(OutDrawElements, GuideLayer, LocalPaintGeometry, MoveTemp(RingPoints), ESlateDrawEffect::None, ForegroundColor, true, RingThickness);

	TArray<FVector2f> CursorLinePoints;
	CursorLinePoints.Add(Origin);
	CursorLinePoints.Add(Cursor);
	const FLinearColor CursorLineColor = (State.HighlightedSlot.IsSet() || State.HighlightedOverflowRow.IsSet()) ? SelectionColor : ForegroundColor;
	FSlateDrawElement::MakeLines(OutDrawElements, GuideLayer, LocalPaintGeometry, MoveTemp(CursorLinePoints), ESlateDrawEffect::None, CursorLineColor, true, CursorLineThickness);

	const FSlateFontInfo Font = UE::MarkingMenus::Private::GetMarkingMenuItemFont();
	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateBrush* ItemBrush = FAppStyle::GetBrush("Menu.Background");
	const FSlateBrush* HighlightBrush = FAppStyle::GetBrush("WhiteBrush");

	const FMarkingMenuBoxStyle BoxStyle
	{
		AllottedGeometry,
		InWidgetStyle,
		FontMeasure,
		Font,
		ItemBrush,
		HighlightBrush,
		WidgetTint,
		ForegroundColor,
		SelectionColor,
		BoxLayer,
		ContentLayer
	};

	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		const TOptional<FMarkingMenuViewItem>& Item = State.Slots[SlotIndex];
		if (!Item.IsSet())
		{
			continue;
		}

		const EMarkingMenuSlot Slot = static_cast<EMarkingMenuSlot>(SlotIndex);
		const bool bIsHighlighted = State.HighlightedSlot.IsSet() && State.HighlightedSlot.GetValue() == Slot;
		const FVector2f BoxSize = State.SlotBoxSizes[SlotIndex];
		const FVector2f BoxTopLeft = Origin + UE::MarkingMenus::GetSlotBoxTopLeft(Slot, BoxSize);

		DrawMarkingMenuBox(OutDrawElements, BoxStyle, Item.GetValue(), bIsHighlighted, true, BoxTopLeft, BoxSize);
		MaxLayerId = ContentLayer;
	}

	// Overflow rows have no direction, so they form a fixed-width list below the radial menu.
	const FVector2f OverflowRowSize(2.0f * UE::MarkingMenus::MarkingMenuOverflowHalfWidth, UE::MarkingMenus::MarkingMenuOverflowRowHeight);
	for (int32 RowIndex = 0; RowIndex < State.Overflow.Num(); ++RowIndex)
	{
		const bool bIsRowHighlighted = State.HighlightedOverflowRow.IsSet() && State.HighlightedOverflowRow.GetValue() == RowIndex;
		const FVector2f RowCenter = Origin + UE::MarkingMenus::GetOverflowRowCenter(RowIndex);

		DrawMarkingMenuBox(OutDrawElements, BoxStyle, State.Overflow[RowIndex], bIsRowHighlighted, false, RowCenter - OverflowRowSize * 0.5f, OverflowRowSize);
		MaxLayerId = ContentLayer;
	}

	return MaxLayerId;
}

FVector2D SMarkingMenu::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D::ZeroVector;
}
