// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFaceLayout.h"
#include "Widgets/SCompoundWidget.h"

DECLARE_DELEGATE_OneParam(FOnUnrealCanvasFaceGripEvent, int32 /*DividerIndex*/);
DECLARE_DELEGATE_TwoParams(FOnUnrealCanvasFaceGripMove, int32 /*DividerIndex*/, const FVector2f& /*AbsolutePos*/);

/**
 * The resize handle that sits in the seam between two siblings of a split.
 *
 * It reports pointer positions and nothing else -- it does not know what a weight is, cannot reach the
 * layout, and never asks the solver anything. Converting a drag into weights is
 * `UnrealCanvasFaceEdits::DividerWeights`, which is ported from the web and held to the same corpus gate as
 * the solver; a grip that did the arithmetic itself would be a second answer to a question that
 * already has a tested one, and the two would only disagree on the faces nobody checks by hand.
 *
 * It identifies itself by index into the arrangement's divider array rather than by path, because the
 * index is what the designer already has in hand when it builds the grips, and the path lives on the
 * divider it names.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasFaceDividerGrip : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFaceDividerGrip)
		: _DividerIndex(INDEX_NONE)
		, _Axis(EUnrealCanvasFaceAxis::Row)
		, _Thickness(8.f)
		{}

		SLATE_ARGUMENT(int32, DividerIndex)

		/** The split's direction. Row means the siblings sit side by side, so this drags on X. */
		SLATE_ARGUMENT(EUnrealCanvasFaceAxis, Axis)

		/** The seam's own extent -- the face's tile gap. */
		SLATE_ARGUMENT(float, Thickness)

		/** Carries the press position, so the listener's zero point is the pointer's own -- taking it from
		 *  the cursor a frame later would put a jump at the start of every drag. */
		SLATE_EVENT(FOnUnrealCanvasFaceGripMove, OnDragBegin)

		SLATE_EVENT(FOnUnrealCanvasFaceGripMove, OnDragMove)
		SLATE_EVENT(FOnUnrealCanvasFaceGripEvent, OnDragEnd)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget interface
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	//~ End SWidget interface

private:
	FSlateColor GetGripColour() const;

	/** Fires OnDragEnd at most once per drag: mouse-up and capture-lost both arrive for a normal release. */
	void EndDrag();

	int32 DividerIndex = INDEX_NONE;
	EUnrealCanvasFaceAxis Axis = EUnrealCanvasFaceAxis::Row;
	bool bDragging = false;

	FOnUnrealCanvasFaceGripMove OnDragBegin;
	FOnUnrealCanvasFaceGripMove OnDragMove;
	FOnUnrealCanvasFaceGripEvent OnDragEnd;
};
