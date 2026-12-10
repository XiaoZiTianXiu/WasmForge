// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SWEInputRecorder.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/Text.h"
#include "Widgets/Text/STextBlock.h"

void SWEInputRecorder::Construct(const FArguments& InArgs)
{
	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("Input Recorder")))
	];
}

bool SWEInputRecorder::SupportsKeyboardFocus() const
{
	return true;
}

FReply SWEInputRecorder::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Recorded.LastMouseButtonDown = MouseEvent.GetEffectingButton();
	Recorded.LastMouseButtonDownModifiers = MouseEvent.GetModifierKeys();
	Recorded.LastMouseButtonDownGlobalModifiers = FSlateApplication::Get().GetModifierKeys();
	++Recorded.MouseButtonDownCount;
	DetectDragButton = MouseEvent.GetEffectingButton();
	return FReply::Handled()
		.DetectDrag(SharedThis(this), MouseEvent.GetEffectingButton())
		.CaptureMouse(SharedThis(this));
}

FReply SWEInputRecorder::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Recorded.LastMouseButtonUp = MouseEvent.GetEffectingButton();
	++Recorded.MouseButtonUpCount;
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SWEInputRecorder::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Recorded.LastMouseButtonDown = MouseEvent.GetEffectingButton();
	++Recorded.MouseDoubleClickCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Recorded.LastMouseMovePosition = MouseEvent.GetScreenSpacePosition();
	++Recorded.MouseMoveCount;
	if (!MouseEvent.GetPressedButtons().IsEmpty())
	{
		Recorded.PressedMovePositions.Add(MouseEvent.GetScreenSpacePosition());
	}
	return FReply::Handled();
}

void SWEInputRecorder::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
	Recorded.bMouseInside = true;
	++Recorded.MouseEnterCount;
}

void SWEInputRecorder::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
	Recorded.bMouseInside = false;
	++Recorded.MouseLeaveCount;
}

void SWEInputRecorder::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	SCompoundWidget::OnMouseCaptureLost(CaptureLostEvent);
	++Recorded.MouseCaptureLostCount;
}

FReply SWEInputRecorder::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	++Recorded.MouseWheelCount;
	Recorded.LastWheelDelta = MouseEvent.GetWheelDelta();
	Recorded.LastWheelModifiers = MouseEvent.GetModifierKeys();
	return FReply::Handled();
}

FReply SWEInputRecorder::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// The event is the move that crossed the drag threshold, whose effecting button is Invalid, as on hardware.
	Recorded.LastDragButton = DetectDragButton;
	++Recorded.DragDetectedCount;
	return bStartsDragDrop ? FReply::Handled().BeginDragDrop(MakeShared<FWETestDragDropOperation>()) : FReply::Handled();
}

FReply SWEInputRecorder::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (!DragDropEvent.GetOperationAs<FWETestDragDropOperation>().IsValid())
	{
		return FReply::Unhandled();
	}
	++Recorded.DragOverCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (!DragDropEvent.GetOperationAs<FWETestDragDropOperation>().IsValid())
	{
		return FReply::Unhandled();
	}
	++Recorded.DropCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	Recorded.LastKeyDown = InKeyEvent.GetKey();
	Recorded.LastKeyDownModifiers = InKeyEvent.GetModifierKeys();
	Recorded.LastKeyUserIndex = InKeyEvent.GetUserIndex();
	++Recorded.KeyDownCount;
	if (InKeyEvent.IsRepeat())
	{
		++Recorded.RepeatKeyDownCount;
	}
	return FReply::Handled();
}

FReply SWEInputRecorder::OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	Recorded.LastKeyUp = InKeyEvent.GetKey();
	Recorded.LastKeyUpModifiers = InKeyEvent.GetModifierKeys();
	Recorded.LastKeyUserIndex = InKeyEvent.GetUserIndex();
	++Recorded.KeyUpCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent)
{
	Recorded.LastCharUserIndex = InCharacterEvent.GetUserIndex();
	++Recorded.CharCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& InAnalogInputEvent)
{
	Recorded.LastAnalogKey = InAnalogInputEvent.GetKey();
	Recorded.LastAnalogValue = InAnalogInputEvent.GetAnalogValue();
	Recorded.LastAnalogUserIndex = InAnalogInputEvent.GetUserIndex();
	++Recorded.AnalogEventCount;
	if (OnAnalog)
	{
		OnAnalog();
	}
	return FReply::Handled();
}

FReply SWEInputRecorder::OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent)
{
	Recorded.LastGestureType = GestureEvent.GetGestureType();
	Recorded.LastGestureDelta = GestureEvent.GetGestureDelta();
	++Recorded.TouchGestureCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnTouchStarted(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent)
{
	Recorded.LastTouchPointerIndex = InTouchEvent.GetPointerIndex();
	Recorded.LastTouchPosition = InTouchEvent.GetScreenSpacePosition();
	++Recorded.TouchStartCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnTouchMoved(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent)
{
	Recorded.LastTouchPointerIndex = InTouchEvent.GetPointerIndex();
	Recorded.LastTouchPosition = InTouchEvent.GetScreenSpacePosition();
	++Recorded.TouchMoveCount;
	return FReply::Handled();
}

FReply SWEInputRecorder::OnTouchEnded(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent)
{
	Recorded.LastTouchPointerIndex = InTouchEvent.GetPointerIndex();
	Recorded.LastTouchPosition = InTouchEvent.GetScreenSpacePosition();
	++Recorded.TouchEndCount;
	return FReply::Handled();
}
