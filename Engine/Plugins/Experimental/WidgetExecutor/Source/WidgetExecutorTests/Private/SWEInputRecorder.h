// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/DragAndDrop.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/** Everything the recorder has observed since construction or the last Reset. */
struct FWERecordedInput
{
	// Pointer
	FKey LastMouseButtonDown;
	FKey LastMouseButtonUp;
	int32 MouseButtonDownCount = 0;
	int32 MouseButtonUpCount = 0;
	int32 MouseDoubleClickCount = 0;
	FModifierKeysState LastMouseButtonDownModifiers;

	/** Slate's global modifier state during the last button down, which widgets not reading their event rely on. */
	FModifierKeysState LastMouseButtonDownGlobalModifiers;
	int32 MouseMoveCount = 0;
	FVector2D LastMouseMovePosition = FVector2D::ZeroVector;
	/** From OnMouseEnter/OnMouseLeave, independent of SWidget's own hover state. */
	bool bMouseInside = false;
	int32 MouseEnterCount = 0;
	/** Times the recorder was told it lost mouse capture, which also happens when capture is taken away and given back. */
	int32 MouseCaptureLostCount = 0;
	int32 MouseLeaveCount = 0;
	int32 MouseWheelCount = 0;
	float LastWheelDelta = 0.0f;
	FModifierKeysState LastWheelModifiers;
	int32 TouchGestureCount = 0;
	EGestureEvent LastGestureType = EGestureEvent::None;
	FVector2D LastGestureDelta = FVector2D::ZeroVector;

	// Drag
	int32 DragDetectedCount = 0;
	FKey LastDragButton;
	int32 DragOverCount = 0;
	int32 DropCount = 0;
	/** Screen position of every OnMouseMove that arrived with a button held. */
	TArray<FVector2D> PressedMovePositions;

	// Keys
	FKey LastKeyDown;
	FKey LastKeyUp;
	int32 KeyDownCount = 0;
	int32 KeyUpCount = 0;
	int32 RepeatKeyDownCount = 0;
	FModifierKeysState LastKeyDownModifiers;
	FModifierKeysState LastKeyUpModifiers;
	int32 LastKeyUserIndex = INDEX_NONE;
	int32 CharCount = 0;
	int32 LastCharUserIndex = INDEX_NONE;

	// Analog
	FKey LastAnalogKey;
	float LastAnalogValue = 0.0f;
	int32 AnalogEventCount = 0;
	int32 LastAnalogUserIndex = INDEX_NONE;

	// Touch
	int32 TouchStartCount = 0;
	int32 TouchMoveCount = 0;
	int32 TouchEndCount = 0;
	int32 LastTouchPointerIndex = INDEX_NONE;
	FVector2D LastTouchPosition = FVector2D::ZeroVector;
};

/** What a recorder with bStartsDragDrop set carries, and the only thing recorders accept as a drop. */
class FWETestDragDropOperation : public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FWETestDragDropOperation, FDragDropOperation)
};

/** Focusable widget that handles every pointer, key, analog and touch event and records them for the tests. */
class SWEInputRecorder : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWEInputRecorder) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	const FWERecordedInput& GetRecorded() const
	{
		return Recorded;
	}

	/** When set, a detected drag starts a drag-and-drop operation, which another recorder accepts as a drop. */
	bool bStartsDragDrop = false;

	/** Called from OnAnalogValueChanged, for tests that act while an analog event is being handled. */
	TFunction<void()> OnAnalog;

	//~ SWidget
	virtual bool SupportsKeyboardFocus() const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& InAnalogInputEvent) override;
	virtual FReply OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent) override;
	virtual FReply OnTouchStarted(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchMoved(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchEnded(const FGeometry& MyGeometry, const FPointerEvent& InTouchEvent) override;

private:
	FWERecordedInput Recorded;

	/** The button the last press asked Slate to detect a drag for. */
	FKey DetectDragButton;
};
