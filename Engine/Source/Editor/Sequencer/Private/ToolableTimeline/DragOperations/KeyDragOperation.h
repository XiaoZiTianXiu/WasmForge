// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolableTimeline/Caches/ChannelKeyRangeCache.h"
#include "ToolableTimeline/Caches/MultiChannelKeyCache.h"
#include "ToolableTimeline/DragOperations/ToolableTimelineDragOperation.h"
#include "ToolableTimeline/MouseInputData.h"

namespace UE::Sequencer::ToolableTimeline
{

/** Drag operation that caches keys */
template <typename TKeyCacheType>
class FKeyDragOperation : public FToolableTimelineDragOperation
{
public:
	FKeyDragOperation(const FMouseInputData& InMouseInput
		, const TRange<FFrameNumber>& InFrameRange, const TRange<double>& InViewRange)
		: FToolableTimelineDragOperation(InMouseInput, InViewRange)
		, ChannelCache(InMouseInput.Timeline, InFrameRange)
	{}
	FKeyDragOperation(const FMouseInputData& InMouseInput
		, const TSet<FSequencerSelectedKey>& InKeys, const TRange<double>& InViewRange)
		: FToolableTimelineDragOperation(InMouseInput, InViewRange)
		, ChannelCache(InKeys)
	{}

	FMultiChannelKeyCache<TKeyCacheType>& GetChannelCache()
	{
		return ChannelCache;
	}
	const FMultiChannelKeyCache<TKeyCacheType>& GetChannelCacheConst() const
	{
		return ChannelCache;
	}

	bool HasCachedKeys() const
	{
		for (const FChannelKeyRangeCache<TKeyCacheType>& Cache : ChannelCache.ChannelCache)
		{
			if (!Cache.KeyCache.IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	void RestoreInitialKeyTimes(const TSharedRef<FToolableTimeline>& InTimeline)
	{
		ChannelCache.RestoreInitialFrameTimes();
		// Apply without broadcasting so the section rewind lands before the single notify below. The
		// rewind stays last because writing an initial time outside the initial bounds re-expands.
		const bool bAnyApplied = ChannelCache.ApplyKeyTimes(InTimeline, /*bInNotifyMovieSceneDataChanged=*/false);
		const bool bAnyRewound = ChannelCache.RestoreInitialSectionRanges();

		// A no-write abort must stay silent, notably when PostUndo abandons a drag mid undo processing
		const TSharedPtr<FSequencer> Sequencer = InTimeline->GetSequencer();
		if (Sequencer.IsValid() && (bAnyApplied || bAnyRewound))
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
	}

protected:
	/** Allocated when the drag starts and freed when the drag is finished.
	 * Used to do calculations based off of the original timing of the data. */
	FMultiChannelKeyCache<TKeyCacheType> ChannelCache;
};

} // namespace UE::Sequencer::ToolableTimeline
