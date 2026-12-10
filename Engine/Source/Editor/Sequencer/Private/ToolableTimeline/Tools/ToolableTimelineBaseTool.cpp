// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineBaseTool.h"
#include "Channels/MovieSceneChannel.h"
#include "Framework/Application/SlateApplication.h"
#include "ToolableTimeline/MouseInputData.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"

#define LOCTEXT_NAMESPACE "ToolableTimelineBaseTool"

namespace UE::Sequencer::ToolableTimeline
{

FToolableTimelineBaseTool::FToolableTimelineBaseTool(const TSharedRef<FToolableTimeline>& InTimeline)
	: WeakTimeline(InTimeline)
{
}

void FToolableTimelineBaseTool::NotifyToolActivated(const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime)
{
}

void FToolableTimelineBaseTool::NotifyToolDeactivated()
{
	FToolableTimelineKeySelection& TimelineKeySelection = GetTimelineKeySelection();
	TimelineKeySelection.ResetHoveredKeysAndSelectionPreview();
	TimelineKeySelection.ClearSelectedKeys();
}

bool FToolableTimelineBaseTool::IsCloseRequested() const
{
	return bCloseRequested;
}

void FToolableTimelineBaseTool::RequestClose(const bool bInClose)
{
	bCloseRequested = bInClose;
}

void FToolableTimelineBaseTool::OnMouseCaptureLost()
{
	// A voluntary release after a completed interaction notifies here too. Only a genuine
	// abandon still has state to clean.
	if (!HasMouseDownOperation())
	{
		return;
	}

	ScheduleAbandonedDragCleanup();
}

void FToolableTimelineBaseTool::OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent)
{
	if (FAbandonedDragCleanup::IsMouseButtonHeld())
	{
		// A press moved focus. The tool's own press is inside the owner and stays live. A press on
		// another widget cannot be mid-drag, so end the interaction now and let the lazy close take the tool down.
		const FVector2D CursorPosition = FSlateApplication::Get().GetCursorPos();
		if (!OwnerWidget.GetCachedGeometry().IsUnderLocation(CursorPosition))
		{
			AbandonDrag();
		}

		return;
	}

	// Not guarded on mouse-down state so tools that close on focus loss still do so
	ScheduleAbandonedDragCleanup();
}

void FToolableTimelineBaseTool::AbandonDrag()
{
	// A cleanup scheduled by an earlier capture or focus loss would tear down this same drag again next tick
	AbandonedDragCleanup.Cancel();
	OnDragAbandoned();
}

void FToolableTimelineBaseTool::BeginDragInteraction()
{
	// A pending cleanup marks the mouse-down state abandoned. Run its teardown now, before this
	// interaction builds new state the deferred version is no longer allowed to touch.
	if (AbandonedDragCleanup.HasPendingCleanup())
	{
		AbandonDrag();

		// The abandon's close request must not close the tool out from under the new interaction
		RequestClose(false);
	}

	AbandonedDragCleanup.BeginDrag();
}

void FToolableTimelineBaseTool::ScheduleAbandonedDragCleanup()
{
	AbandonedDragCleanup.Schedule([this]()
		{
			OnDragAbandoned();

			// Close now rather than on the next press, which the lazy close would otherwise consume
			if (IsCloseRequested() && IsToolActivated())
			{
				GetTimelineChecked()->GetTimeSliderController()->DeactivateTool();
			}
		});
}

TSet<FSequencerSelectedKey> FToolableTimelineBaseTool::GetToolRangeKeys() const
{
	TSet<FSequencerSelectedKey> OutKeys;

	const TRange<FFrameNumber> ToolRange = GetToolRange();
	if (!IsValidToolRange(ToolRange))
	{
		return OutKeys;
	}

	const TRange<FFrameNumber> KeyQueryRange = Utils::MakeChannelKeyQueryRange(ToolRange);
	if (KeyQueryRange.IsEmpty())
	{
		return OutKeys;
	}

	// These become the key selection, so gather every drawn key the way a click does
	const TSet<TWeakViewModelPtr<FChannelModel>>& ChannelModels = GetTimelineChecked()->GetChannelModels();
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : ChannelModels)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const Section = ChannelModel->GetSection();
		if (!Section)
		{
			continue;
		}

		FMovieSceneChannel* const Channel = ChannelModel->GetChannel();
		if (!Channel)
		{
			continue;
		}

		TArray<FKeyHandle> ChannelKeyHandles;
		Channel->GetKeys(KeyQueryRange, nullptr, &ChannelKeyHandles);

		for (const FKeyHandle KeyHandle : ChannelKeyHandles)
		{
			OutKeys.Add(FSequencerSelectedKey(*Section, ChannelModel, KeyHandle));
		}
	}

	return OutKeys;
}

TSharedRef<FToolableTimeline> FToolableTimelineBaseTool::GetTimelineChecked() const
{
	const TSharedPtr<FToolableTimeline> Timeline = WeakTimeline.Pin();
	check(Timeline.IsValid());
	return Timeline.ToSharedRef();
}

FToolableTimelineKeySelection& FToolableTimelineBaseTool::GetTimelineKeySelection() const
{
	return GetTimelineChecked()->GetKeySelection();
}

bool FToolableTimelineBaseTool::HitTestLabelArea(const FMouseInputData& InMouseInput) const
{
	const TSharedPtr<FToolableTimeline> Timeline = WeakTimeline.Pin();
	if (!Timeline.IsValid())
	{
		return false;
	}

	static constexpr double DragToleranceSlateUnits = 0.0;//2.0;
	static constexpr double MouseTolerance = 0.0;//2.0;
	constexpr double TotalTolerance = DragToleranceSlateUnits + MouseTolerance;

	const FVector2D PointerPosition = InMouseInput.PointerEvent.GetScreenSpacePosition();
	const FVector2D HitTestPixel = InMouseInput.Geometry.AbsoluteToLocal(PointerPosition);

	const double HeightPx = InMouseInput.Geometry.GetLocalSize().Y;
	const double TickSize = Timeline->GetTimeSliderController()->GetMajorTickDrawSize();
	const double HalfTickSize = TickSize * 0.5;

	auto HitTestTop = [&HitTestPixel, TotalTolerance](const double InHeight) -> bool
	{
		return HitTestPixel.Y <= InHeight + TotalTolerance;
	};
	auto HitTestBottom = [&HitTestPixel, TotalTolerance, HeightPx](const double InHeight) -> bool
	{
		return HitTestPixel.Y >= (HeightPx - InHeight) - TotalTolerance;
	};

	switch (Timeline->GetTimelineSettings().Settings.LabelVerticalAlignment)
	{
	case VAlign_Top:
		if (HitTestTop(TickSize))
		{
			return true;
		}
		break;
	case VAlign_Bottom:
		if (HitTestBottom(TickSize))
		{
			return true;
		}
		break;
	case VAlign_Center:
		if (HitTestTop(HalfTickSize) || HitTestBottom(HalfTickSize))
		{
			return true;
		}
		break;
	default:
	case VAlign_Fill:
		break;
	}

	return false;
}

bool FToolableTimelineBaseTool::IsToolActivated() const
{
	const TSharedPtr<FToolableTimeline> Timeline = WeakTimeline.Pin();
	return Timeline.IsValid()
		? (Timeline->GetTimeSliderController()->GetActiveTool().Get() == this)
		: false;
}

int32 FToolableTimelineBaseTool::PaintOverlay(FMouseDrawInputData& MouseDrawInput) const
{
	return MouseDrawInput.LayerId;
}

bool FToolableTimelineBaseTool::IsValidToolRange(const TRange<FFrameNumber>& InRange)
{
	return !InRange.IsEmpty()
		&& InRange.HasLowerBound()
		&& InRange.HasUpperBound();
}

bool FToolableTimelineBaseTool::HasValidToolRange() const
{
	return IsValidToolRange(GetToolRange());
}

} // namespace UE::Sequencer::ToolableTimeline

#undef LOCTEXT_NAMESPACE
