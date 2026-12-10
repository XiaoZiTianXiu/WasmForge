// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasFaceDividerGrip.h"

#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasFaceDividerGrip"

namespace
{
	const FLinearColor GripIdle(1.f, 1.f, 1.f, 0.10f);
	const FLinearColor GripHovered(0.35f, 0.72f, 1.f, 0.55f);
	const FLinearColor GripActive(0.45f, 0.80f, 1.f, 0.95f);

	/** The visible bar, inset inside the seam so it reads as a line rather than as a filled gap. */
	constexpr float BarThickness = 3.f;
}

void SUnrealCanvasFaceDividerGrip::Construct(const FArguments& InArgs)
{
	DividerIndex = InArgs._DividerIndex;
	Axis = InArgs._Axis;
	OnDragBegin = InArgs._OnDragBegin;
	OnDragMove = InArgs._OnDragMove;
	OnDragEnd = InArgs._OnDragEnd;

	SetCursor(Axis == EUnrealCanvasFaceAxis::Row ? EMouseCursor::ResizeLeftRight : EMouseCursor::ResizeUpDown);

	const bool bRow = Axis == EUnrealCanvasFaceAxis::Row;

	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		// The hit area is the whole seam (this widget is arranged at the gap's rect); the BAR is thinner.
		// Sizing the visual to the hit target would make an 8px gap look like a solid divider, which is
		// not what the node body draws there.
		SNew(SBox)
		.WidthOverride(bRow ? BarThickness : FOptionalSize())
		.HeightOverride(bRow ? FOptionalSize() : BarThickness)
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("WhiteBrush"))
			.ColorAndOpacity(this, &SUnrealCanvasFaceDividerGrip::GetGripColour)
		]
	];
}

FSlateColor SUnrealCanvasFaceDividerGrip::GetGripColour() const
{
	if (bDragging)
	{
		return GripActive;
	}
	return IsHovered() ? GripHovered : GripIdle;
}

FReply SUnrealCanvasFaceDividerGrip::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	bDragging = true;
	OnDragBegin.ExecuteIfBound(DividerIndex, FVector2f(MouseEvent.GetScreenSpacePosition()));

	// Capture rather than DetectDrag: a divider has no click meaning, and the first pixel of movement is
	// already a resize. Capture is also what keeps the drag alive once the pointer leaves the 8px seam,
	// which it does immediately.
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SUnrealCanvasFaceDividerGrip::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || !HasMouseCapture())
	{
		return FReply::Unhandled();
	}

	// Absolute, not local: this widget is about to be re-arranged by the very reflow the move causes, so
	// its own space moves under the pointer. The designer converts against the geometry of the panel,
	// which does not.
	OnDragMove.ExecuteIfBound(DividerIndex, FVector2f(MouseEvent.GetScreenSpacePosition()));
	return FReply::Handled();
}

FReply SUnrealCanvasFaceDividerGrip::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	EndDrag();
	return FReply::Handled().ReleaseMouseCapture();
}

void SUnrealCanvasFaceDividerGrip::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	// Reached when the drag is interrupted -- focus stolen, window deactivated. The weights already
	// applied stand; ending here is what stops the next unrelated mouse-move from being read as a resize.
	EndDrag();
	SCompoundWidget::OnMouseCaptureLost(CaptureLostEvent);
}

void SUnrealCanvasFaceDividerGrip::EndDrag()
{
	if (bDragging)
	{
		bDragging = false;
		OnDragEnd.ExecuteIfBound(DividerIndex);
	}
}

#undef LOCTEXT_NAMESPACE
