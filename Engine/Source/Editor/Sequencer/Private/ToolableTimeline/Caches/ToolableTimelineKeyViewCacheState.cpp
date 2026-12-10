// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineKeyViewCacheState.h"
#include "IKeyArea.h"
#include "MovieSceneTimeHelpers.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/Views/KeyRenderer.h"
#include "Sequencer.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"

namespace UE::Sequencer::ToolableTimeline
{

TRange<FFrameNumber> FToolableTimelineKeyViewCacheState::GetUnboundedKeyRange()
{
	return TRange<FFrameNumber>(TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Max());
}

FToolableTimelineKeyViewCacheState::FToolableTimelineKeyViewCacheState()
	: VisibleRange(0, 1)
	, KeySizePx(12., 12.)
{
	const TRange<FFrameNumber> UnboundedKeyRange = GetUnboundedKeyRange();

	ValidPlayRangeMin = MovieScene::DiscreteInclusiveLower(UnboundedKeyRange);
	ValidPlayRangeMax = MovieScene::DiscreteExclusiveUpper(UnboundedKeyRange);
}

FToolableTimelineKeyViewCacheState::FToolableTimelineKeyViewCacheState(const TRange<FFrameTime>& InVisibleRange
	, FSequencer& InSequencer
	, const FToolableTimeSliderController& InTimeSliderController)
{
	const TRange<FFrameNumber> ValidKeyRange = InTimeSliderController.GetValidKeyRange();

	ValidPlayRangeMin = MovieScene::DiscreteInclusiveLower(ValidKeyRange);
	ValidPlayRangeMax = MovieScene::DiscreteExclusiveUpper(ValidKeyRange);
	VisibleRange = InVisibleRange;
	KeySizePx = FVector2D(12, 12);
	SelectionSerial = InSequencer.GetViewModel()->GetSelection()->GetSerialNumber();
	SelectionPreviewHash = InSequencer.GetSelectionPreview().GetSelectionHash();
	bShowKeyBars = InSequencer.GetSequencerSettings()->GetShowKeyBars();
	bIsChannelHovered = false;
}

EViewDependentCacheFlags FToolableTimelineKeyViewCacheState::CompareTo(const FToolableTimelineKeyViewCacheState& InOther) const
{
	EViewDependentCacheFlags Flags = EViewDependentCacheFlags::None;

	if (InOther.NonLinearTransform.Pin() != NonLinearTransform.Pin())
	{
		Flags |= EViewDependentCacheFlags::ViewChanged;
	}

	if (ValidPlayRangeMin != InOther.ValidPlayRangeMin || ValidPlayRangeMax != InOther.ValidPlayRangeMax)
	{
		// The valid key ranges for the data has changed
		Flags |= EViewDependentCacheFlags::KeyStateChanged;
	}

	if (SelectionSerial != InOther.SelectionSerial || SelectionPreviewHash != InOther.SelectionPreviewHash)
	{
		// Selection states have changed
		Flags |= EViewDependentCacheFlags::KeyStateChanged;
	}

	if (VisibleRange != InOther.VisibleRange)
	{
		Flags |= EViewDependentCacheFlags::ViewChanged;

		const double RangeSize = VisibleRange.Size<FFrameTime>().AsDecimal();
		const double OtherRangeSize = InOther.VisibleRange.Size<FFrameTime>().AsDecimal();

		if (!FMath::IsNearlyEqual(RangeSize, OtherRangeSize, RangeSize * 0.001))
		{
			Flags |= EViewDependentCacheFlags::ViewZoomed;
		}
	}

	if (bShowKeyBars != InOther.bShowKeyBars)
	{
		Flags |= EViewDependentCacheFlags::DataChanged;
	}

	if (KeySizePx != InOther.KeySizePx)
	{
		Flags |= EViewDependentCacheFlags::ViewChanged | EViewDependentCacheFlags::ViewZoomed;
	}

	return Flags;
}

} // namespace UE::Sequencer::ToolableTimeline
