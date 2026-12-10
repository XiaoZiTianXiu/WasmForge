// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SequencerDragUpdateCoalescer.h"
#include "SimpleView/PollGateThrottle.h"
#include "ToolableTimeline/Caches/ChannelKeyRangeCache.h"
#include "ToolableTimeline/DragOperations/ToolableTimelineKeyAndMarkDragOperation.h"
#include "ToolableTimeline/Tools/ToolableTimelineBaseTool.h"

namespace UE::Sequencer::ToolableTimeline
{
	class FToolableTimeline;
	struct FMouseDrawInputData;
	struct FMouseInputData;
}

namespace UE::Sequencer::SimpleView
{

using namespace UE::Sequencer::ToolableTimeline;

/** Tool for moving groups of keys on a single frame. */
class FSimpleViewMoveFrameKeysTool : public FToolableTimelineBaseTool
{
public:
	FSimpleViewMoveFrameKeysTool(const TSharedRef<FToolableTimeline>& InTimeline);

	static bool CanMoveSelectedKeysAndMarks(const FMouseInputData& InMouseInput);

	//~ Begin IToolableTimelineEditTool

	virtual FName GetIdentifier() const override;
	virtual FText GetLabel() const override;
	virtual FText GetDescription() const override;

	virtual void BindCommands(const TSharedRef<FUICommandList>& InCommandBindings) override;
	virtual void UnbindCommands(const TSharedRef<FUICommandList>& InCommandBindings) override;

	virtual void NotifyToolActivated(const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime) override;
	virtual void NotifyToolDeactivated() override;

	virtual bool WantsInputPrepass(const FMouseInputData& InMouseInput) const override;

	virtual int32 Paint(FMouseDrawInputData& MouseDrawInput) const override;

	virtual TRange<FFrameNumber> GetToolRange() const override;

	virtual bool ShouldShowDragRangeIndicator() const override { return true; }

	virtual TRange<FFrameTime> GetDragIndicatorTickRange(const FMouseInputData& InMouseInput) const override;

	//~ End IToolableTimelineEditTool

	//~ Begin FToolableTimelineBaseTool
	virtual bool IsDragging() const override;
	virtual bool HasMouseDownOperation() const override;
	virtual bool HasHoverHit() const override;
	//~ End FToolableTimelineBaseTool

	/** Keys the current drag moves, or null when no drag is in progress. */
	const TSet<FSequencerSelectedKey>* GetDraggedKeys() const;

	//~ Begin ISequencerInputHandler

	virtual FCursorReply OnCursorQuery(const SWidget& OwnerWidget
		, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) const override;

	virtual FReply OnMouseButtonDown(SWidget& OwnerWidget
		, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseButtonUp(SWidget& OwnerWidget
		, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseMove(SWidget& OwnerWidget
		, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;

	//~ End ISequencerInputHandler

protected:
	//~ Begin FToolableTimelineBaseTool
	virtual void OnDragStart(const FMouseInputData& InMouseInput) override;
	virtual void OnDrag(const FMouseInputData& InMouseInput) override;
	virtual void OnDragEnd(const bool bInCommit = true) override;
	virtual void OnDragAbandoned() override;
	//~ End FToolableTimelineBaseTool

	/** Recompute the dragged key times without applying them, and apply the dragged marked-frame times. */
	void RecomputeDragResults(const TSharedRef<FToolableTimeline>& InTimeline, const FFrameTime& InDeltaTickTime);

	/** Recompute with the drag delta and apply the key times if the throttle is open. Skips once the drag's capture is gone. */
	void ApplyDragUpdate(const FFrameTime& InDeltaTickTime);

	void StopDragIfPossible(const bool bInCommit = true);

	/** True while the timeline widget or its time slider holds the mouse capture that drives a drag. */
	bool HasTimelineMouseCapture() const;

	int32 DrawFrameMovementIndicator(FMouseDrawInputData& MouseDrawInput
		, const FFrameTime& InStartTick
		, const FFrameTime& InEndExclusiveTick
		, const FLinearColor& InIndicatorColor) const;

	void UpdateKeyTimes(const TSharedRef<FToolableTimeline>& InTimeline, const bool bInNotifyMovieSceneDataChanged = true);

	bool CalculateKeyBoundsTickSpan(FFrameTime& OutStartTick, FFrameTime& OutEndExclusiveTick) const;

	/** Set when attempting to move a drag handle. */
	mutable TOptional<FToolableTimelineKeyAndMarkDragOperation<FChannelKeyCache>> MouseDownOp;

	/** Keys the current drag moves; valid while MouseDownOp is set. */
	TSet<FSequencerSelectedKey> DraggedKeys;

	FPollGateThrottle UpdateKeyTimeThrottle;

	/** Coalesces drag deltas, keeping the newest for the pre-paint flush. */
	TDragUpdateCoalescer<FFrameTime> DragUpdateCoalescer;
};

} // namespace UE::Sequencer::SimpleView
