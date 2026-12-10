// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSequencerTimeSlider.h"

#include "Framework/Application/SlateApplication.h"
#include "Math/UnrealMathSSE.h"
#include "Widgets/SCompoundWidget.h"

class FSlateRect;
class FWidgetStyle;
struct FGeometry;
struct FPointerEvent;

#define LOCTEXT_NAMESPACE "STimeSlider"


void SSequencerTimeSlider::Construct( const SSequencerTimeSlider::FArguments& InArgs, TSharedRef<ITimeSliderController> InTimeSliderController )
{
	TimeSliderController = InTimeSliderController;
	bMirrorLabels = InArgs._MirrorLabels;
}

int32 SSequencerTimeSlider::OnPaint( const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled ) const
{
	int32 NewLayer = TimeSliderController->OnPaintTimeSlider( bMirrorLabels, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled );

	return FMath::Max( NewLayer, SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, NewLayer, InWidgetStyle, ShouldBeEnabled( bParentEnabled ) ) );
}

void SSequencerTimeSlider::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	TimeSliderController->OnMouseEnter( *this, MyGeometry, MouseEvent );
}

void SSequencerTimeSlider::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	TimeSliderController->OnMouseLeave( *this, MouseEvent );
}

FReply SSequencerTimeSlider::OnMouseButtonDown( const FGeometry& MyGeometry, const FPointerEvent& MouseEvent )
{
	const FReply ControllerReply = TimeSliderController->OnTimeSliderMouseButtonDown(*this, MyGeometry, MouseEvent);

	FReply Reply = FReply::Handled().PreventThrottling();

	// Re-capturing releases first, which Slate reports to this widget as a capture loss
	if (!HasMouseCapture())
	{
		Reply.CaptureMouse(AsShared());

		// High precision only comes with a capture request, so the drag replies that follow cannot add it
		if (ControllerReply.ShouldUseHighPrecisionMouse())
		{
			Reply.UseHighPrecisionMouseMovement(AsShared());
		}
	}

	return Reply;
}

FReply SSequencerTimeSlider::OnMouseButtonUp( const FGeometry& MyGeometry, const FPointerEvent& MouseEvent )
{
	const FReply ControllerReply = TimeSliderController->OnTimeSliderMouseButtonUp(*this,  MyGeometry, MouseEvent);

	// A drag abandoned mid-hold leaves the final release unowned, so return the capture this widget took on
	// the press. Guarded on no remaining pressed buttons so a secondary-button release cannot drop a live drag.
	if (!ControllerReply.IsEventHandled()
		&& HasMouseCapture()
		&& FSlateApplication::Get().GetPressedMouseButtons().IsEmpty())
	{
		return FReply::Handled().ReleaseMouseCapture();
	}

	return ControllerReply;
}

FReply SSequencerTimeSlider::OnMouseMove( const FGeometry& MyGeometry, const FPointerEvent& MouseEvent )
{
	return TimeSliderController->OnTimeSliderMouseMove( *this, MyGeometry, MouseEvent );
}

FReply SSequencerTimeSlider::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return TimeSliderController->OnTimeSliderMouseButtonDoubleClick( *this, MyGeometry, MouseEvent );
}

FVector2D SSequencerTimeSlider::ComputeDesiredSize( float ) const
{
	return FVector2D(100, TimeSliderController->ComputeHeight());
}

FReply SSequencerTimeSlider::OnMouseWheel( const FGeometry& MyGeometry, const FPointerEvent& MouseEvent )
{
	return TimeSliderController->OnTimeSliderMouseWheel( *this, MyGeometry, MouseEvent );
}

FCursorReply SSequencerTimeSlider::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	return TimeSliderController->OnCursorQuery( *this, MyGeometry, CursorEvent );
}

void SSequencerTimeSlider::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	SWidget::OnMouseCaptureLost(CaptureLostEvent);

	TimeSliderController->OnMouseCaptureLost();
}

void SSequencerTimeSlider::OnFocusLost(const FFocusEvent& InFocusEvent)
{
	TimeSliderController->OnFocusLost( *this, InFocusEvent );
}

#undef LOCTEXT_NAMESPACE
