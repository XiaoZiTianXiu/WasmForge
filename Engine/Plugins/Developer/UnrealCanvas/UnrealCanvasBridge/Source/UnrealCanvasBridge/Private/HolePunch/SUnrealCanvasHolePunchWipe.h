// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/**
 * The right-hand side of a video wipe: paints its content only to the right of
 * the divider, then the divider, its handle and the A/B labels over the top.
 *
 * The content is laid out at the full size of the punch, so the second clip
 * lines up with the first beneath it; only its painting is clipped. The web
 * wiper keeps the gestures (drag the divider, click to play) and sends the
 * divider position with the rect. Its own divider and labels are under this
 * overlay, so they are drawn here.
 */
class SUnrealCanvasHolePunchWipe : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasHolePunchWipe)
		: _Fraction(0.5f)
	{}
		/** Divider position, 0..1 across the width. */
		SLATE_ATTRIBUTE(float, Fraction)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TAttribute<float> Fraction;
};

/**
 * The divider's grab strip for a wipe whose punch takes the pointer (a mesh
 * wipe orbits on drag, so the web's divider beneath it cannot be reached). It
 * is a strip as tall as the punch centred on the divider; everything else
 * passes through to the viewport. SUnrealCanvasHolePunchWipe still draws the line
 * and handle.
 */
class SUnrealCanvasHolePunchWipeGrip : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasHolePunchWipeGrip)
		: _Fraction(0.5f)
	{}
		SLATE_ATTRIBUTE(float, Fraction)
		/** Called with the new 0..1 position while the strip is dragged. */
		SLATE_EVENT(TDelegate<void(float)>, OnDrag)
		/** Takes keyboard focus when the strip is pressed (the web browser),
		 *  so keys such as Esc keep reaching the page after a drag. */
		SLATE_ARGUMENT(TSharedPtr<SWidget>, KeyFocusTarget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	FMargin StripPadding() const;

	TAttribute<float> Fraction;
	TDelegate<void(float)> OnDrag;
	TWeakPtr<SWidget> KeyFocusTarget;
};
