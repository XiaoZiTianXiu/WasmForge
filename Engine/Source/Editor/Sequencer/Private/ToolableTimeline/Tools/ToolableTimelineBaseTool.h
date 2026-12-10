// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AbandonedDragCleanup.h"
#include "ScopedTransaction.h"
#include "SequencerCommonHelpers.h"
#include "ToolableTimeline/Caches/MultiChannelKeyCache.h"
#include "ToolableTimeline/Tools/IToolableTimelineEditTool.h"

struct FFrameTime;

namespace UE::Sequencer::ToolableTimeline
{
	class FToolableTimeline;
	class FToolableTimelineKeySelection;
	struct FMouseDrawInputData;
	struct FMouseInputData;
}

namespace UE::Sequencer::ToolableTimeline
{

/** Base tool to subclass for a toolable timeline tool. */
class FToolableTimelineBaseTool : public IToolableTimelineEditTool
{
public:
	explicit FToolableTimelineBaseTool(const TSharedRef<FToolableTimeline>& InTimeline);
	virtual ~FToolableTimelineBaseTool() override = default;

	//~ Begin IToolableTimelineEditTool

	virtual void NotifyToolActivated(const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime) override;
	virtual void NotifyToolDeactivated() override;

	virtual bool IsCloseRequested() const override;
	virtual void RequestClose(const bool bInClose = true) override;

	virtual TSet<FSequencerSelectedKey> GetToolRangeKeys() const override;

	virtual int32 PaintOverlay(FMouseDrawInputData& MouseDrawInput) const override;

	//~ End IToolableTimelineEditTool

	//~ Begin ISequencerInputHandler
	virtual void OnMouseCaptureLost() override;
	virtual void OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent) override;
	//~ End ISequencerInputHandler

	/** Ends any in-progress drag uncommitted, the same path capture loss and focus loss use */
	void AbandonDrag();

	TSharedRef<FToolableTimeline> GetTimelineChecked() const;

	/**
	 * @return True while this tool is the controller's active tool.
	 *         False for a pending tool that has only received its pre-activation mouse-down.
	 */
	bool IsToolActivated() const;

	virtual bool IsDragging() const { return false; }

	/** @return True while mouse-down state exists, even before the drag threshold is crossed */
	virtual bool HasMouseDownOperation() const { return false; }

	virtual bool HasHoverHit() const { return false; }

	/** @return True if this tool should remain active while channel models are rebuilt */
	virtual bool CanPersistThroughChannelRecache() const { return false; }

	/** Called after channel models are rebuilt while this tool remains active */
	virtual void OnChannelModelsRecached() {}

	static bool IsValidToolRange(const TRange<FFrameNumber>& InRange);
	bool HasValidToolRange() const;

protected:
	virtual void OnDragStart(const FMouseInputData& InMouseInput) = 0;
	virtual void OnDrag(const FMouseInputData& InMouseInput) = 0;
	virtual void OnDragEnd(const bool bInCommit = true) = 0;

	/** Tool-specific handling for an interaction abandoned by mouse capture loss or focus loss */
	virtual void OnDragAbandoned() {}

	/** Cleans up drags abandoned by mouse capture loss or focus loss */
	FAbandonedDragCleanup AbandonedDragCleanup;

	/** Takes ownership of the mouse-down state for a new interaction, tearing down any abandoned drag first */
	void BeginDragInteraction();

	/** Schedules OnDragAbandoned for the next tick, closing the tool then if the abandon asked for it */
	void ScheduleAbandonedDragCleanup();

	FToolableTimelineKeySelection& GetTimelineKeySelection() const;

	bool HitTestLabelArea(const FMouseInputData& InMouseInput) const;

	/**
	 * Removes duplicate keys created when a tool drags keys on top of existing ones, routing through the
	 * shared SequencerHelpers::RemoveDuplicateKeys path. Simple view keeps its own key selection, so the
	 * drag cache supplies the owning channel model for each moved key. Shared here so every drag tool uses
	 * one implementation regardless of its cache key type.
	 */
	template<typename TKeyCacheType>
	static void RemoveDuplicateKeysForMovedKeys(FMultiChannelKeyCache<TKeyCacheType>& InChannelCache)
	{
		TArray<FKeyHandle> DraggedKeyHandles;
		TMap<FKeyHandle, TViewModelPtr<FChannelModel>> KeyHandleToChannelModel;

		InChannelCache.ForEachChannelKey([&DraggedKeyHandles, &KeyHandleToChannelModel]
			(FChannelKeyRangeCache<TKeyCacheType>&
				, const TViewModelPtr<FChannelModel>& InChannelModel
				, const int32
				, TKeyCacheType& InKeyCache)
			{
				if (InChannelModel.IsValid())
				{
					DraggedKeyHandles.AddUnique(InKeyCache.Handle);
					KeyHandleToChannelModel.Add(InKeyCache.Handle, InChannelModel);
				}
				return true;
			});

		SequencerHelpers::RemoveDuplicateKeys(MakeArrayView(DraggedKeyHandles)
			, [&KeyHandleToChannelModel](const FKeyHandle InKeyHandle)
			{
				return KeyHandleToChannelModel.FindRef(InKeyHandle);
			});
	}

	TWeakPtr<FToolableTimeline> WeakTimeline;

	TUniquePtr<FScopedTransaction> ActiveTransaction;

private:
	bool bCloseRequested = false;
};

} // namespace UE::Sequencer::ToolableTimeline
