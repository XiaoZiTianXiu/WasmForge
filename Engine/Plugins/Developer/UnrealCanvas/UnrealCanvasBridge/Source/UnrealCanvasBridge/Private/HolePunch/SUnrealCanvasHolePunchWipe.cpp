// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/SUnrealCanvasHolePunchWipe.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"

namespace UnrealCanvasPunchWipeDefs
{
	/** Matches the web wiper's divider and handle. */
	constexpr float LineWidth = 2.0f;
	constexpr float HandleSize = 28.0f;
	constexpr float LabelInset = 8.0f;
	static const FLinearColor LineColor(1.0f, 1.0f, 1.0f, 0.85f);
	static const FLinearColor HandleColor(1.0f, 1.0f, 1.0f, 0.9f);
	static const FLinearColor HandleTextColor(0.2f, 0.2f, 0.2f, 1.0f);
	static const FLinearColor LabelColor(1.0f, 1.0f, 1.0f, 0.6f);
	/** As wide as the handle, so the whole drawn handle grabs. */
	constexpr float GripWidth = HandleSize;
}

void SUnrealCanvasHolePunchWipe::Construct(const FArguments& InArgs)
{
	Fraction = InArgs._Fraction;
	ChildSlot
	[
		InArgs._Content.Widget
	];
}

int32 SUnrealCanvasHolePunchWipe::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace UnrealCanvasPunchWipeDefs;

	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const float SplitX = Size.X * FMath::Clamp(Fraction.Get(), 0.0f, 1.0f);

	// The second clip, right of the divider only.
	const FPaintGeometry RightSide = AllottedGeometry.ToPaintGeometry(
		FVector2f(FMath::Max(0.0f, Size.X - SplitX), Size.Y), FSlateLayoutTransform(FVector2f(SplitX, 0.0f)));
	OutDrawElements.PushClip(FSlateClippingZone(RightSide));
	int32 MaxLayer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	OutDrawElements.PopClip();

	const int32 OverlayLayer = MaxLayer + 1;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");

	FSlateDrawElement::MakeBox(OutDrawElements, OverlayLayer,
		AllottedGeometry.ToPaintGeometry(FVector2f(LineWidth, Size.Y), FSlateLayoutTransform(FVector2f(SplitX - 0.5f * LineWidth, 0.0f))),
		White, ESlateDrawEffect::None, LineColor);

	static const FSlateRoundedBoxBrush HandleBrush(FLinearColor::White, HandleSize * 0.5f);
	const FVector2f HandleOrigin(SplitX - 0.5f * HandleSize, 0.5f * (Size.Y - HandleSize));
	FSlateDrawElement::MakeBox(OutDrawElements, OverlayLayer,
		AllottedGeometry.ToPaintGeometry(FVector2f(HandleSize, HandleSize), FSlateLayoutTransform(HandleOrigin)),
		&HandleBrush, ESlateDrawEffect::None, HandleColor);

	const FSlateFontInfo HandleFont = FCoreStyle::GetDefaultFontStyle("Bold", 8);
	FSlateDrawElement::MakeText(OutDrawElements, OverlayLayer + 1,
		AllottedGeometry.ToPaintGeometry(FVector2f(HandleSize, HandleSize), FSlateLayoutTransform(HandleOrigin + FVector2f(7.0f, 7.0f))),
		FString(TEXT("< >")), HandleFont, ESlateDrawEffect::None, HandleTextColor);

	const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Bold", 8);
	FSlateDrawElement::MakeText(OutDrawElements, OverlayLayer,
		AllottedGeometry.ToPaintGeometry(FVector2f(20.0f, 16.0f), FSlateLayoutTransform(FVector2f(LabelInset, 6.0f))),
		FString(TEXT("A")), LabelFont, ESlateDrawEffect::None, LabelColor);
	FSlateDrawElement::MakeText(OutDrawElements, OverlayLayer,
		AllottedGeometry.ToPaintGeometry(FVector2f(20.0f, 16.0f), FSlateLayoutTransform(FVector2f(Size.X - LabelInset - 8.0f, 6.0f))),
		FString(TEXT("B")), LabelFont, ESlateDrawEffect::None, LabelColor);

	return OverlayLayer + 1;
}

void SUnrealCanvasHolePunchWipeGrip::Construct(const FArguments& InArgs)
{
	Fraction = InArgs._Fraction;
	OnDrag = InArgs._OnDrag;
	KeyFocusTarget = InArgs._KeyFocusTarget;
	// Only the strip is hit-testable (the owner shows this widget as
	// SelfHitTestInvisible); the rest of the punch keeps orbiting.
	ChildSlot
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Fill)
	.Padding(TAttribute<FMargin>::CreateSP(this, &SUnrealCanvasHolePunchWipeGrip::StripPadding))
	[
		SNew(SBox)
		.WidthOverride(UnrealCanvasPunchWipeDefs::GripWidth)
		.Visibility(EVisibility::Visible)
		[
			SNullWidget::NullWidget
		]
	];
}

FMargin SUnrealCanvasHolePunchWipeGrip::StripPadding() const
{
	// Last frame's width: a one-frame lag on resize does not show.
	const float Width = GetCachedGeometry().GetLocalSize().X;
	return FMargin(FMath::Max(0.0f, Width * FMath::Clamp(Fraction.Get(), 0.0f, 1.0f) - 0.5f * UnrealCanvasPunchWipeDefs::GripWidth), 0.0f, 0.0f, 0.0f);
}

FReply SUnrealCanvasHolePunchWipeGrip::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	FReply Reply = FReply::Handled().CaptureMouse(SharedThis(this));
	// Keyboard focus goes to the page, as the punch viewport hands it back
	// when a camera drag ends. Left to Slate, it would land on an editor
	// ancestor that keeps every key (Esc would stop leaving the compare).
	// SetDirectly: only that cause makes SWebBrowser pass focus to the view
	// that feeds keys to CEF.
	if (const TSharedPtr<SWidget> Target = KeyFocusTarget.Pin())
	{
		Reply.SetUserFocus(Target.ToSharedRef(), EFocusCause::SetDirectly);
	}
	return Reply;
}

FReply SUnrealCanvasHolePunchWipeGrip::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
}

FReply SUnrealCanvasHolePunchWipeGrip::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!HasMouseCapture())
	{
		return FReply::Unhandled();
	}
	const float Width = MyGeometry.GetLocalSize().X;
	if (Width > 0.0f)
	{
		const float X = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()).X;
		OnDrag.ExecuteIfBound(FMath::Clamp(X / Width, 0.0f, 1.0f));
	}
	return FReply::Handled();
}

FCursorReply SUnrealCanvasHolePunchWipeGrip::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
}
