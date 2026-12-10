// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditorSnapMetrics.h"
#include "ICurveEditorDragOperation.h"
#include "Input/Reply.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "ITimeSlider.h"

class FCurveEditor;
struct FPointerEvent;
class ITimeSliderController;

class FCurveEditorDragOperation_ScrubTime : public ICurveEditorDragOperation
{
public:
	FCurveEditorDragOperation_ScrubTime(FCurveEditor* CurveEditor);

	virtual void OnMouseButtonDown(FVector2D InitialPosition, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnBeginDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;
	virtual void OnDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;
	virtual void OnEndDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;

	virtual void OnCancelDrag() override;

private:

	FCurveEditor* CurveEditor;
	FCurveEditorAxisSnap::FSnapState SnappingState;
	FVector2D LastMousePosition;
	double InitialTime;
	ETimeSliderPlaybackStatus NextPlayerStatus;
};