// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleViewMoveFrameKeysTool.h"
#include "Framework/Commands/UICommandList.h"
#include "Misc/InputState.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "Sequencer.h"
#include "SequencerCommands.h"
#include "SimpleView/Tools/Factories/SimpleViewMoveFrameKeysToolFactory.h"
#include "ToolableTimeline/Caches/MultiChannelKeyCache.h"
#include "ToolableTimeline/Drawing/ToolableTimelineDrawer.h"
#include "ToolableTimeline/MouseInputData.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"

#define LOCTEXT_NAMESPACE "TimelineMoveFrameKeysTool"

namespace UE::Sequencer::SimpleView
{

using namespace UE::Sequencer::ToolableTimeline;

FSimpleViewMoveFrameKeysTool::FSimpleViewMoveFrameKeysTool(const TSharedRef<FToolableTimeline>& InTimeline)
	: FToolableTimelineBaseTool(InTimeline)
{
}

FName FSimpleViewMoveFrameKeysTool::GetIdentifier() const
{
	return FSimpleViewMoveFrameKeysToolFactory::StaticToolId;
}

FText FSimpleViewMoveFrameKeysTool::GetLabel() const
{
	return LOCTEXT("MoveKeysLabel", "Move Keys");
}

FText FSimpleViewMoveFrameKeysTool::GetDescription() const
{
	return LOCTEXT("MoveKeysDescription", "Move all keys being hovered");
}

bool FSimpleViewMoveFrameKeysTool::CanMoveSelectedKeysAndMarks(const FMouseInputData& InMouseInput)
{
	const bool bUseControlModifierToMoveKeys = ToolableTimeline::Utils::ShouldUseControlModifierToMoveKeys();

	// When direct LMB key dragging is enabled, Shift + LMB is reserved for range selection (a scrub-drag
	// that selects keys across the swept time range) and must not move keys. In control-modifier mode this
	// carve-out does not apply, so the existing Ctrl-based move gestures are preserved.
	if (!bUseControlModifierToMoveKeys && InMouseInput.PointerEvent.IsShiftDown())
	{
		return false;
	}

	bool bCanMoveSelectedKeys = !bUseControlModifierToMoveKeys || InMouseInput.PointerEvent.IsControlDown();

	if (!bCanMoveSelectedKeys)
	{
		if (const TSharedPtr<FSequencer> Sequencer = InMouseInput.Timeline->GetSequencer())
		{
			TSet<FSequencerSelectedKey> SelectedKeys = InMouseInput.Timeline->GetKeySelection().GetSelectedKeys();
			FSequencerSelectedKey::AppendKeySelection(SelectedKeys, Sequencer->GetSelection().KeySelection);

			bCanMoveSelectedKeys = !SelectedKeys.IsEmpty()
				&& !Sequencer->GetSelection().MarkedFrames.GetSelected().IsEmpty();
		}
	}

	return bCanMoveSelectedKeys;
}

void FSimpleViewMoveFrameKeysTool::BindCommands(const TSharedRef<FUICommandList>& InCommandBindings)
{
}

void FSimpleViewMoveFrameKeysTool::UnbindCommands(const TSharedRef<FUICommandList>& InCommandBindings)
{
}

void FSimpleViewMoveFrameKeysTool::NotifyToolActivated(const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime)
{
}

void FSimpleViewMoveFrameKeysTool::NotifyToolDeactivated()
{
	StopDragIfPossible(/*bInCommit*/false);
}

bool FSimpleViewMoveFrameKeysTool::WantsInputPrepass(const FMouseInputData& InMouseInput) const
{
	return CanMoveSelectedKeysAndMarks(InMouseInput)
		&& !CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport)
		&& (InMouseInput.PointerEvent.GetEffectingButton() == EKeys::LeftMouseButton
			|| InMouseInput.PointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton));
}

int32 FSimpleViewMoveFrameKeysTool::Paint(FMouseDrawInputData& MouseDrawInput) const
{
	// Use IsDragging() (drag trigger distance crossed) rather than HasDragOp() (drag op merely created on mouse down).
	// Otherwise, a plain click briefly flashes the move indicators before any drag has actually started.
	if (!MouseDownOp.IsSet()
		|| !MouseDownOp->IsDragging()
		|| !MouseDownOp->HasCachedKeys())
	{
		return MouseDrawInput.LayerId;
	}

	const TRange<FFrameNumber> ToolRange = GetToolRange();

	// Draw left and right movement indicators
	MouseDrawInput.LayerId = DrawFrameMovementIndicator(MouseDrawInput
		, ToolRange.GetLowerBoundValue()
		, ToolRange.GetUpperBoundValue()
		, MouseDrawInput.Timeline->GetTimelineSettings().Settings.ToolHandleColor);

	return MouseDrawInput.IncrementDrawLayer().LayerId;
}

TRange<FFrameNumber> FSimpleViewMoveFrameKeysTool::GetToolRange() const
{
	FFrameTime StartTick;
	FFrameTime EndExclusiveTick;
	if (!CalculateKeyBoundsTickSpan(StartTick, EndExclusiveTick))
	{
		return TRange<FFrameNumber>::Empty();
	}

	return TRange<FFrameNumber>(StartTick.FloorToFrame(), EndExclusiveTick.CeilToFrame());
}

TRange<FFrameTime> FSimpleViewMoveFrameKeysTool::GetDragIndicatorTickRange(const FMouseInputData& InMouseInput) const
{
	if (!IsDragging())
	{
		return TRange<FFrameTime>();
	}

	int32 DraggedKeyCount = 0;
	FFrameTime SingleDraggedKeyTickTime;

	MouseDownOp->GetChannelCache().ForEachChannelKey([&DraggedKeyCount, &SingleDraggedKeyTickTime]
		(const FChannelKeyRangeCache<FChannelKeyCache>& InChannelCache
			, const TViewModelPtr<FChannelModel>& InChannelModel
			, const int32 InKeyIndex
			, const FChannelKeyCache& InKeyCache)
		{
			++DraggedKeyCount;
			SingleDraggedKeyTickTime = InKeyCache.LastDraggedFrameTime;

			return DraggedKeyCount < 2;
		});

	if (DraggedKeyCount == 1)
	{
		return TRange<FFrameTime>(
			TRangeBound<FFrameTime>::Inclusive(SingleDraggedKeyTickTime),
			TRangeBound<FFrameTime>::Inclusive(SingleDraggedKeyTickTime)
		);
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = GetTimelineChecked()->GetTimeSliderController();
	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();

	const FFrameTime StartTickTime = MouseDownOp->GetInitialDisplayFrameTickRange().GetLowerBoundValue();
	const FFrameTime EndTickTime = MouseDownOp->ComputeDraggedTickTime(TickResolution, DisplayRate, /*bInSnapToDisplayFrame=*/false);

	return TRange<FFrameTime>(
		TRangeBound<FFrameTime>::Inclusive(StartTickTime),
		TRangeBound<FFrameTime>::Inclusive(EndTickTime)
	);
}

bool FSimpleViewMoveFrameKeysTool::IsDragging() const
{
	return MouseDownOp.IsSet()
		&& MouseDownOp->HasDragOp()
		&& !MouseDownOp->GetAccumulatedLocalDelta().IsNearlyZero();
}

bool FSimpleViewMoveFrameKeysTool::HasMouseDownOperation() const
{
	return MouseDownOp.IsSet();
}

bool FSimpleViewMoveFrameKeysTool::HasHoverHit() const
{
	return GetTimelineKeySelection().HasAnyHoveredKeys();
}

const TSet<FSequencerSelectedKey>* FSimpleViewMoveFrameKeysTool::GetDraggedKeys() const
{
	return MouseDownOp.IsSet() ? &DraggedKeys : nullptr;
}

FCursorReply FSimpleViewMoveFrameKeysTool::OnCursorQuery(const SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) const
{
	if (!MouseDownOp.IsSet()
		|| !MouseDownOp->IsDragging()
		|| !MouseDownOp->HasCachedKeys())
	{
		return FCursorReply::Unhandled();
	}

	return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
}

FReply FSimpleViewMoveFrameKeysTool::OnMouseButtonDown(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	if (InPointerEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	// Nothing holds the capture a live drag needs, so any drag state still set here is abandoned
	if (!OwnerWidget.HasMouseCapture() && !HasTimelineMouseCapture())
	{
		const bool bSettledAbandonedTransaction = ActiveTransaction.IsValid();
		StopDragIfPossible(/*bInCommit=*/false);

		// Settling runs OnDragEnd, which requests the tool close, so this press only settles
		if (bSettledAbandonedTransaction)
		{
			return FReply::Handled();
		}
	}

	if (CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
	{
		return FReply::Unhandled();
	}

	// A new interaction owns the mouse-down state now. Tear down any abandoned drag before the key
	// hit test below, so it runs against restored key times.
	BeginDragInteraction();

	const FMouseInputData MouseInput(GetTimelineChecked(), InGeometry, InPointerEvent);
	const TSharedRef<FToolableTimeSliderController> TimeSliderController = MouseInput.Timeline->GetTimeSliderController();

	TSet<FSequencerSelectedKey> HoveredKeysAtMouse;
	TimeSliderController->GetKeysUnderMouse(MouseInput, MouseInput.PointerEvent.GetScreenSpacePosition(), HoveredKeysAtMouse);

	if (HoveredKeysAtMouse.IsEmpty())
	{
		return FReply::Unhandled();
	}

	FToolableTimelineKeySelection& KeySelection = MouseInput.Timeline->GetKeySelection();
	TSet<int32> SelectedMarkedFrames;
	TSet<FSequencerSelectedKey> SelectedKeys = KeySelection.GetSelectedKeys();
	if (const TSharedPtr<FSequencer> Sequencer = MouseInput.Timeline->GetSequencer())
	{
		SelectedMarkedFrames = Sequencer->GetSelection().MarkedFrames.GetSelected();
		FSequencerSelectedKey::AppendKeySelection(SelectedKeys, Sequencer->GetSelection().KeySelection);
	}

	const bool bClickedAlreadySelectedKey = !SelectedKeys.IsEmpty()
		&& HoveredKeysAtMouse.Intersect(SelectedKeys).Num() > 0;
	const bool bHasSelectedKeysAndMarks = !SelectedKeys.IsEmpty() && !SelectedMarkedFrames.IsEmpty();
	const bool bShouldDragCurrentSelection = bClickedAlreadySelectedKey
		&& (bHasSelectedKeysAndMarks
			|| !ToolableTimeline::Utils::ShouldUseControlModifierToMoveKeys()
			|| InPointerEvent.IsControlDown());

	TSet<FSequencerSelectedKey> KeysToDrag = HoveredKeysAtMouse;

	// If direct dragging is enabled, clicking an already selected key should drag the current selection.
	// Otherwise preserve the existing Ctrl + drag gesture for moving the full selection.
	if (bShouldDragCurrentSelection)
	{
		KeysToDrag = SelectedKeys;
	}
	else
	{
		// Preserve the normal selection behavior when clicking an unselected key
		KeySelection.SelectKeys(HoveredKeysAtMouse, InPointerEvent.IsShiftDown());
		SelectedMarkedFrames.Reset();
	}

	MouseDownOp.Emplace(MouseInput, KeysToDrag, SelectedMarkedFrames, TimeSliderController->GetViewRange());
	DraggedKeys = MoveTemp(KeysToDrag);

	// Capture on the time slider widget, one of the two surfaces HasTimelineMouseCapture tests
	return ToolableTimeline::Utils::MakeDragCaptureReply(MouseInput.OwnerWidget);
}

FReply FSimpleViewMoveFrameKeysTool::OnMouseMove(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	const FMouseInputData MouseInput(GetTimelineChecked(), InGeometry, InPointerEvent);

	if (MouseDownOp.IsSet())
	{
		// A hover move must not drive an abandoned drag, settle it and let go of any capture
		if (!InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
		{
			const bool bHadCapture = OwnerWidget.HasMouseCapture() || HasTimelineMouseCapture();
			StopDragIfPossible(/*bInCommit=*/false);
			return bHadCapture ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
		}

		MouseDownOp->UpdateDrag(MouseInput);

		// Windows can deliver move messages without movement, the transaction may only open on real movement
		const bool bPointerMoved = !InPointerEvent.GetCursorDelta().IsNearlyZero()
			|| InPointerEvent.GetScreenSpacePosition() != InPointerEvent.GetLastScreenSpacePosition();

		if (!ActiveTransaction.IsValid() && bPointerMoved)
		{
			OnDragStart(MouseInput);
		}

		if (ActiveTransaction.IsValid())
		{
			OnDrag(MouseInput);
		}

		return ToolableTimeline::Utils::MakeDragCaptureReply(MouseInput.OwnerWidget);
	}

	return FReply::Unhandled();
}

FReply FSimpleViewMoveFrameKeysTool::OnMouseButtonUp(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	if (!MouseDownOp.IsSet())
	{
		return FReply::Unhandled();
	}

	// Only the left button that drives the drag may conclude it
	if (InPointerEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	const FMouseInputData MouseInput(GetTimelineChecked(), InGeometry, InPointerEvent);
	MouseDownOp->UpdateDrag(MouseInput);

	// No transaction means no drag ever started, no capture means it was already abandoned
	const bool bDidActuallyDrag = ActiveTransaction.IsValid()
		&& (OwnerWidget.HasMouseCapture() || HasTimelineMouseCapture());

	if (bDidActuallyDrag)
	{
		// Recompute the exact release position, OnDragEnd applies it once
		DragUpdateCoalescer.Reset();
		RecomputeDragResults(GetTimelineChecked(), MouseDownOp->DragPixelsToTickFrameTime(MouseInput));
		OnDragEnd();
	}
	else
	{
		StopDragIfPossible(/*bInCommit=*/false);
		RequestClose();
	}

	return FReply::Handled().ReleaseMouseCapture();
}

void FSimpleViewMoveFrameKeysTool::OnDragAbandoned()
{
	// End the abandoned drag without committing
	StopDragIfPossible(/*bInCommit*/false);

	RequestClose();
}

void FSimpleViewMoveFrameKeysTool::OnDragStart(const FMouseInputData& InMouseInput)
{
	DragUpdateCoalescer.Reset();
	DragUpdateCoalescer.SetApplyFunction([this](const FFrameTime& InDeltaTickTime)
		{
			ApplyDragUpdate(InDeltaTickTime);
		});

	ActiveTransaction = MakeUnique<FScopedTransaction>(TEXT("MoveKeys")
		, LOCTEXT("MoveKeysTransaction", "Move Key(s)"), nullptr);
}

void FSimpleViewMoveFrameKeysTool::OnDrag(const FMouseInputData& InMouseInput)
{
	if (!ensure(MouseDownOp.IsSet()))
	{
		return;
	}

	// The frame's first update applies inline, the rest coalesce into the newest delta for the pre-paint flush
	DragUpdateCoalescer.Submit(MouseDownOp->DragPixelsToTickFrameTime(InMouseInput));
}

void FSimpleViewMoveFrameKeysTool::OnDragEnd(const bool bInCommit)
{
	DragUpdateCoalescer.Reset();

	const TSharedRef<FToolableTimeline> Timeline = GetTimelineChecked();

	bool bMarksSorted = false;

	const TSharedPtr<FSequencer> Sequencer = Timeline->GetSequencer();

	// Because we are throttling and may have missed an update, make sure the key times get updated
	if (MouseDownOp.IsSet())
	{
		if (bInCommit)
		{
			// Apply the final key times without broadcasting, then remove any keys that were dragged on
			// top of existing keys. Suppressing the notification until the duplicate-key cleanup is done
			// keeps the whole commit to a single TrackValueChanged broadcast.
			UpdateKeyTimes(Timeline, /*bInNotifyMovieSceneDataChanged=*/false);

			RemoveDuplicateKeysForMovedKeys(MouseDownOp->GetChannelCache());

			if (Sequencer.IsValid())
			{
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			}

			bMarksSorted = MouseDownOp->SortMarkedFrames(Timeline);
		}
		else
		{
			MouseDownOp->RestoreInitialKeyAndMarkTimes(Timeline);

			// The restore only rewinds the cached key and mark times and any section growth. Anything else
			// the transaction recorded (switch companion re-solves, commands run mid-drag) survives it, so
			// the transaction must be accepted as the only path that can still undo those writes.
		}
	}

	UpdateKeyTimeThrottle.Reset();

	ActiveTransaction.Reset();

	if (MouseDownOp.IsSet())
	{
		MouseDownOp->ResetDrag();
	}
	MouseDownOp.Reset();
	DraggedKeys.Reset();

	// The sort can reorder mark indices, so index-keyed mirrors of the mark list need a structural
	// rebuild. Notify after the transaction closes, matching FSequencer::OnMarkEndDrag.
	if (bMarksSorted)
	{
		if (Sequencer.IsValid())
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		}
	}

	RequestClose();
}

void FSimpleViewMoveFrameKeysTool::RecomputeDragResults(const TSharedRef<FToolableTimeline>& InTimeline, const FFrameTime& InDeltaTickTime)
{
	if (!MouseDownOp.IsSet())
	{
		return;
	}

	MouseDownOp->GetChannelCache().RecomputeForDrag(InTimeline, InDeltaTickTime);
	MouseDownOp->UpdateMarkedFramesFromKeyDrag(InTimeline, InDeltaTickTime);
}

void FSimpleViewMoveFrameKeysTool::ApplyDragUpdate(const FFrameTime& InDeltaTickTime)
{
	if (!MouseDownOp.IsSet())
	{
		return;
	}

	// Without the capture this drag is abandoned and the queued delta must not write keys
	if (!HasTimelineMouseCapture())
	{
		return;
	}

	const TSharedRef<FToolableTimeline> Timeline = GetTimelineChecked();

	// Recompute every frame so the drag visuals stay smooth
	RecomputeDragResults(Timeline, InDeltaTickTime);

	// Throttle the expensive apply stage: Modify + SetKeyTime + Recache
	if (Timeline->GetTimelineSettings().Settings.bUseThrottledUpdates
		&& !UpdateKeyTimeThrottle.ShouldApply())
	{
		return;
	}

	// Defer the single TrackValueChanged broadcast until duplicate-key cleanup in OnDragEnd
	UpdateKeyTimes(Timeline, /*bInNotifyMovieSceneDataChanged=*/false);
	UpdateKeyTimeThrottle.NotifyApplyComplete();
}

bool FSimpleViewMoveFrameKeysTool::HasTimelineMouseCapture() const
{
	return ToolableTimeline::Utils::HasTimelineMouseCapture(*GetTimelineChecked());
}

void FSimpleViewMoveFrameKeysTool::StopDragIfPossible(const bool bInCommit)
{
	if (!MouseDownOp.IsSet())
	{
		DragUpdateCoalescer.Reset();
		UpdateKeyTimeThrottle.Reset();
		ActiveTransaction.Reset();
		return;
	}

	// A click never opened a transaction and must not reach the restore path, its Modify would be untransacted
	if (ActiveTransaction.IsValid())
	{
		OnDragEnd(bInCommit);
	}
	else
	{
		MouseDownOp->ResetDrag();
		MouseDownOp.Reset();
		DraggedKeys.Reset();
		DragUpdateCoalescer.Reset();
		UpdateKeyTimeThrottle.Reset();
		ActiveTransaction.Reset();
	}
}

int32 FSimpleViewMoveFrameKeysTool::DrawFrameMovementIndicator(FMouseDrawInputData& MouseDrawInput
	, const FFrameTime& InStartTick
	, const FFrameTime& InEndExclusiveTick
	, const FLinearColor& InIndicatorColor) const
{
	static const FVector2f IndicatorSize = FVector2f(10.f, 18.f);
	static constexpr double IndicatorPad = 1.f;
	static constexpr float FrameOutlineThickness = 2.f;

	if (InEndExclusiveTick <= InStartTick)
	{
		return MouseDrawInput.LayerId;
	}

	const TSharedRef<FToolableTimeline> Timeline = GetTimelineChecked();
	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();
	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();

	FVector2f FrameAreaSize;
	FVector2f FrameAreaPosition;
	Drawing::GetFrameAreaGeometry(MouseDrawInput, 0.f, FrameAreaSize, FrameAreaPosition);

	float IndicatorOffsetY = FrameAreaPosition.Y + (FrameAreaSize.Y * .5f) - (IndicatorSize.Y * .5f);

	const double FrameStartSeconds = TickResolution.AsSeconds(InStartTick);
	const double FrameEndSeconds = TickResolution.AsSeconds(InEndExclusiveTick);

	const float FrameStartPx = MouseDrawInput.RangeToScreen.InputToLocalX(FrameStartSeconds);
	const float FrameEndPx = MouseDrawInput.RangeToScreen.InputToLocalX(FrameEndSeconds);

	const FVector2f LeftOffset(FrameStartPx - (IndicatorSize.X + IndicatorPad), IndicatorOffsetY);
	const FVector2f RightOffset(FrameEndPx + IndicatorPad, IndicatorOffsetY);

	const FPaintGeometry LeftIndicatorGeometry = MouseDrawInput.Geometry.ToPaintGeometry(
		IndicatorSize,
		FSlateLayoutTransform(LeftOffset),
		FSlateRenderTransform(FScale2f(-1.f, 1.f))
	);
	const FPaintGeometry RightIndicatorGeometry = MouseDrawInput.Geometry.ToPaintGeometry(
		IndicatorSize,
		FSlateLayoutTransform(RightOffset)
	);

	FSlateDrawElement::MakeBox(
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		LeftIndicatorGeometry,
		FAppStyle::GetBrush(TEXT("TreeArrow_Collapsed")),
		MouseDrawInput.DrawEffects,
		InIndicatorColor
	);

	FSlateDrawElement::MakeBox(
		MouseDrawInput.DrawElements,
		MouseDrawInput.LayerId,
		RightIndicatorGeometry,
		FAppStyle::GetBrush(TEXT("TreeArrow_Collapsed")),
		MouseDrawInput.DrawEffects,
		InIndicatorColor
	);

	// Draw a border rectangle around the current frame
	const FVector2f RectangleStart(FrameStartPx, FrameAreaPosition.Y);
	const FVector2f RectangleSize(FrameEndPx - FrameStartPx, FrameAreaSize.Y);

	TArray<FVector2f> RectanglePoints;
	RectanglePoints.Add(RectangleStart);
	RectanglePoints.Add(RectangleStart + FVector2f(RectangleSize.X, 0.f));
	RectanglePoints.Add(RectangleStart + RectangleSize);
	RectanglePoints.Add(RectangleStart + FVector2f(0.f, RectangleSize.Y));
	RectanglePoints.Add(RectangleStart);

	FSlateDrawElement::MakeLines(
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MouseDrawInput.Geometry.ToPaintGeometry(),
		RectanglePoints,
		MouseDrawInput.DrawEffects,
		InIndicatorColor,
		true,
		FrameOutlineThickness
	);

	return MouseDrawInput.IncrementDrawLayer().LayerId;
}

void FSimpleViewMoveFrameKeysTool::UpdateKeyTimes(const TSharedRef<FToolableTimeline>& InTimeline, const bool bInNotifyMovieSceneDataChanged)
{
	if (!MouseDownOp.IsSet()
		|| !MouseDownOp->HasDragOp()
		|| !MouseDownOp->HasCachedKeys())
	{
		return;
	}

	MouseDownOp->GetChannelCache().ApplyKeyTimes(InTimeline, bInNotifyMovieSceneDataChanged);
}

bool FSimpleViewMoveFrameKeysTool::CalculateKeyBoundsTickSpan(FFrameTime& OutStartTick, FFrameTime& OutEndExclusiveTick) const
{
	if (!MouseDownOp.IsSet() || !MouseDownOp->HasCachedKeys())
	{
		return false;
	}

	const TSharedRef<FToolableTimeline> Timeline = GetTimelineChecked();
	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();

	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();

	bool bFoundKey = false;

	FFrameTime MinTickTime;
	FFrameTime MaxTickTime;

	MouseDownOp->GetChannelCache().ForEachChannelKey([this, &bFoundKey, &MinTickTime, &MaxTickTime]
		(FChannelKeyRangeCache<FChannelKeyCache>& InChannelCache,
		 const TViewModelPtr<FChannelModel>& InChannelModel,
		 const int32 InKeyIndex,
		 FChannelKeyCache& InKeyCache)
		{
			const FFrameTime KeyTickTime = MouseDownOp->HasDragOp()
				? InKeyCache.LastDraggedFrameTime : InKeyCache.InitialFrameTime;

			if (!bFoundKey)
			{
				MinTickTime = KeyTickTime;
				MaxTickTime = KeyTickTime;

				bFoundKey = true;
			}
			else
			{
				if (KeyTickTime < MinTickTime)
				{
					MinTickTime = KeyTickTime;
				}

				if (KeyTickTime > MaxTickTime)
				{
					MaxTickTime = KeyTickTime;
				}
			}

			return true;
		});

	if (!bFoundKey)
	{
		return false;
	}

	const FFrameTime OneDisplayFrameInTickResolution =
		FFrameRate::TransformTime(FFrameTime(1), DisplayRate, TickResolution);

	OutStartTick = MinTickTime;
	OutEndExclusiveTick = MaxTickTime + OneDisplayFrameInTickResolution;

	return true;
}

} // namespace UE::Sequencer::SimpleView

#undef LOCTEXT_NAMESPACE
