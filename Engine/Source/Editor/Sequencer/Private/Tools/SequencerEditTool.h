// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AbandonedDragCleanup.h"
#include "CoreMinimal.h"
#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "Framework/DelayedDrag.h"
#include "ISequencerEditTool.h"
#include "Sequencer.h"

class FSlateWindowElementList;

namespace UE
{
namespace Sequencer
{

struct FDelayedDrag_Hotspot : FDelayedDrag
{
	FDelayedDrag_Hotspot(FVector2D InInitialPosition, FKey InApplicableKey, TSharedPtr<ITrackAreaHotspot> InHotspot)
		: FDelayedDrag(InInitialPosition, InApplicableKey)
		, Hotspot(MoveTemp(InHotspot))
	{
		SetTriggerScaleFactor(0.1f);
	}

	TSharedPtr<ITrackAreaHotspot> Hotspot;
};


} // namespace Sequencer
} // namespace UE

/**
 * Abstract base class for edit tools.
 */
class FSequencerEditTool
	: public UE::Sequencer::ISequencerEditTool
{
public:

	FSequencerEditTool(FSequencer& InSequencer)
		: Sequencer(InSequencer)
	{ }

	/** Virtual destructor. */
	~FSequencerEditTool() = default;

public:

	// ISequencerEditTool interface

	virtual FReply OnMouseButtonDown(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Unhandled();
	}

	virtual FReply OnMouseButtonUp(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Unhandled();
	}

	virtual FReply OnMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Unhandled();
	}

	virtual FReply OnMouseMove(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Unhandled();
	}

	virtual FReply OnMouseWheel(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Unhandled();
	}

	UE_DEPRECATED_OVERRIDE(5.8, "OnMouseCaptureLost has been deprecated. Please override OnMouseCaptureLost from ISequencerInputHandler instead.")
	virtual void OnMouseCaptureLost() override;

	virtual void OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent) override;

	UE_DEPRECATED_OVERRIDE(5.8, "OnMouseEnter has been deprecated. Please override OnMouseEnter from ISequencerInputHandler instead.")
	virtual void OnMouseEnter(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		// do nothing
	}

	UE_DEPRECATED_OVERRIDE(5.8, "OnMouseLeave has been deprecated. Please override OnMouseLeave from ISequencerInputHandler instead.")
	virtual void OnMouseLeave(SWidget& OwnerWidget, const FPointerEvent& MouseEvent) override
	{
		// do nothing
	}

	virtual int32 OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const override
	{
		return LayerId;
	}

	UE_DEPRECATED_OVERRIDE(5.8, "OnCursorQuery has been deprecated. Please override OnCursorQuery from ISequencerInputHandler instead.")
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override
	{
		return FCursorReply::Unhandled();
	}

	ISequencer& GetSequencer() const
	{
		return Sequencer;
	}

protected:

	/** Takes ownership of the drag state for a new interaction, tearing down any abandoned drag first */
	void BeginDragInteraction();

	/** Schedules cleanup for a drag abandoned by mouse capture loss or focus loss */
	void DeferAbandonedDragCleanup();

	/** Resets the drag state an abandoned drag left behind */
	void CleanupAbandonedDragState();

	/** Extra state a tool clears when its abandoned drag is cleaned up */
	virtual void OnAbandonedDragCleanedUp() {}

	/** This edit tool's sequencer */
	FSequencer& Sequencer;

	/** Helper class responsible for handling delayed dragging */
	TOptional<UE::Sequencer::FDelayedDrag_Hotspot> DelayedDrag;

	/** Current drag operation if any */
	TSharedPtr<UE::Sequencer::ISequencerEditToolDragOperation> DragOperation;

	/** Software cursor decorator brush */
	const FSlateBrush* CursorDecorator = nullptr;

	/** Cleans up drags abandoned by mouse capture loss or focus loss */
	UE::Sequencer::FAbandonedDragCleanup AbandonedDragCleanup;
};
