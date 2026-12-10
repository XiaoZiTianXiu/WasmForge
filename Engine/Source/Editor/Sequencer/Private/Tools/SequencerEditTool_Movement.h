// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "Tools/SequencerEditTool.h"

class SSequencer;

namespace UE
{
namespace Sequencer
{
	class STrackAreaView;
}
}

class FSequencerEditTool_Movement
	: public FSequencerEditTool
{
public:

	/** Static identifier for this edit tool */
	static const FName Identifier;

	/** Create and initialize a new instance. */
	FSequencerEditTool_Movement(FSequencer& InSequencer, UE::Sequencer::STrackAreaView& InTrackArea);

public:

	using FSequencerEditTool::OnCursorQuery;

	// ISequencerEditTool interface

	virtual FReply OnMouseButtonDown(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual int32 OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const override;
	virtual FCursorReply OnCursorQuery(const SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;
	virtual FName GetIdentifier() const override;
	virtual bool CanDeactivate() const override;
	virtual TSharedPtr<UE::Sequencer::ITrackAreaHotspot> GetDragHotspot() const override;
	virtual UE::Sequencer::ISequencerEditToolDragOperation* GetCurrentDragOperation() const override;

protected:

	FString TimeToString(FFrameTime Time, bool IsDelta) const;

private:

	TSharedPtr<UE::Sequencer::ISequencerEditToolDragOperation> CreateDrag(const FPointerEvent& MouseEvent);

	/**
	 * Returns the track area that received a pointer event. This tool is shared between the main and
	 * pinned track areas, so drags must operate in the coordinate space of the area that actually
	 * received the event - otherwise pinned drags are mapped through the main tree view, breaking
	 * vertical row placement. Mirrors FSequencerEditTool_Selection.
	 */
	static UE::Sequencer::STrackAreaView& GetEventTrackArea(SWidget& OwnerWidget);

	bool GetHotspotTime(FFrameTime& HotspotTime) const;
	FFrameTime GetHotspotOffsetTime(FFrameTime CurrentTime) const;
	void UpdateCursorDecorator(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);

	/** Current local position the mouse is dragged to. */
	FVector2f DragPosition;

	/** The hotspot's time before dragging started. */
	FFrameTime OriginalHotspotTime;

	/** TrackArea this object belongs to */
	UE::Sequencer::STrackAreaView& TrackArea;

	/**
	 * The track area the active drag is happening in (pinned or main). This tool is shared between
	 * both areas, so OnPaint uses this to draw the move indicator only in the area being dragged in
	 * rather than duplicating it across both.
	 */
	TWeakPtr<UE::Sequencer::STrackAreaView> WeakDragTrackArea;
};
