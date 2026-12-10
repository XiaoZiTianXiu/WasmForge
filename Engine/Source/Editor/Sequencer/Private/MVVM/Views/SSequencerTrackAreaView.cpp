// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Views/SSequencerTrackAreaView.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/Extensions/ITrackRowExtension.h"
#include "MVVM/ViewModels/OutlinerSpacer.h"
#include "MVVM/ViewModels/SequencerTrackAreaViewModel.h"
#include "MVVM/Views/SOutlinerView.h"

#include "ITimeSlider.h"
#include "Misc/InputState.h"
#include "SequencerCommands.h"
#include "SequencerTimeSliderController.h"
#include "Tools/SequencerEditTool_Selection.h"

#include "Sequencer.h"
#include "ISequencerTrackEditor.h"
#include "Framework/Application/SlateApplication.h"

namespace UE
{
namespace Sequencer
{

void SSequencerTrackAreaView::Construct(const FArguments& InArgs, TWeakPtr<FTrackAreaViewModel> InWeakViewModel, TSharedRef<ITimeSliderController> InTimeSliderController)
{
	TimeSliderController = InTimeSliderController;

	STrackAreaView::Construct(InArgs, InWeakViewModel);

	// Add the time slider controller to the input stack
	InputStack.AddHandler(TimeSliderController.Get());
}

int32 SSequencerTrackAreaView::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled ) const
{
	return STrackAreaView::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
}

FReply SSequencerTrackAreaView::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const TSharedPtr<FTrackAreaViewModel> ViewModel = WeakViewModel.Pin();
	if (ViewModel.IsValid() && CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
	{
		ViewModel->SetHotspot(nullptr);
		ViewModel->AttemptToActivateTool(FSequencerEditTool_Selection::Identifier);
	}

	return STrackAreaView::OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SSequencerTrackAreaView::OnMouseButtonUp( const FGeometry& MyGeometry, const FPointerEvent& MouseEvent )
{
	//FContextMenuSuppressor SuppressContextMenus(TimeSliderController.ToSharedRef());
	return STrackAreaView::OnMouseButtonUp(MyGeometry, MouseEvent);
}

void SSequencerTrackAreaView::UpdateHoverStates(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const TSharedPtr<FTrackAreaViewModel> ViewModel = WeakViewModel.Pin();

	if (ViewModel.IsValid() && CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
	{
		ViewModel->SetHotspot(nullptr);
		ViewModel->AttemptToActivateTool(FSequencerEditTool_Selection::Identifier);
		return;
	}

	STrackAreaView::UpdateHoverStates(MyGeometry, MouseEvent);

	TSharedPtr<ITrackAreaHotspot>   Hotspot   = ViewModel ? ViewModel->GetHotspot() : nullptr;
	if (!Hotspot && ViewModel)
	{
		// Any other region implies selection mode
		ViewModel->AttemptToActivateTool(FSequencerEditTool_Selection::Identifier);
	}
}

void SSequencerTrackAreaView::OnResized(const FVector2D& OldSize, const FVector2D& NewSize)
{
	if (TimeSliderController.IsValid())
	{
		TimeSliderController->RescaleViewRange(OldSize.X, NewSize.X);
	}
}

FReply SSequencerTrackAreaView::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	using namespace UE::Sequencer;

	bAllowDrop = false;
	DropFrameRange.Reset();
	WeakDroppedItem = nullptr;

	const TSharedPtr<SOutlinerView> Outliner = WeakOutliner.Pin();
	if (!Outliner.IsValid())
	{
		return STrackAreaView::OnDragOver(MyGeometry, DragDropEvent);
	}

	const TSharedPtr<FTrackAreaViewModel> ViewModel = WeakViewModel.Pin();
	if (!ViewModel.IsValid())
	{
		return STrackAreaView::OnDragOver(MyGeometry, DragDropEvent);
	}

	TViewModelPtr<IOutlinerExtension> DroppedItem = Outliner->HitTestNode(MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition()).Y);
	if (DroppedItem && DroppedItem.AsModel()->IsA<FOutlinerSpacer>())
	{
		DroppedItem = nullptr;
	}

	WeakDroppedItem = DroppedItem;

	FSequencerEditorViewModel* EditorViewModel = ViewModel->GetEditor()->CastThisChecked<FSequencerEditorViewModel>();
	TSharedPtr<FSequencer> Sequencer = EditorViewModel->GetSequencerImpl();

	if (Sequencer && DroppedItem)
	{
		TSharedPtr<ITrackExtension> TrackDestination = DroppedItem.ImplicitCast();
		TSharedPtr<ITrackRowExtension> TrackRowDestination = DroppedItem.ImplicitCast();
		if (TrackDestination || TrackRowDestination)
		{
			UMovieSceneTrack* Track    = TrackDestination ? TrackDestination->GetTrack() : TrackRowDestination->GetParentTrack();
			const int32       TrackRow = TrackRowDestination ? TrackRowDestination->GetRowIndex() : 0;

			TSharedPtr<IObjectBindingExtension> BindingExtension = DroppedItem.AsModel()->FindAncestorOfType<IObjectBindingExtension>();
			FGuid ObjectBinding = BindingExtension ? BindingExtension->GetObjectGuid() : FGuid();

			// give track editors a chance to accept the drag event
			const TArray<TSharedPtr<ISequencerTrackEditor>>& TrackEditors = Sequencer->GetTrackEditors();

			FVector2D LocalPos = MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition());
			FFrameNumber DropFrameNumber = TimeToPixel->PixelToFrame(LocalPos.X).FrameNumber;
			if (Sequencer->GetSequencerSettings()->GetForceWholeFrames())
			{
				DropFrameNumber = FFrameRate::Snap(DropFrameNumber, Sequencer->GetFocusedTickResolution(), Sequencer->GetFocusedDisplayRate()).FrameNumber;
			}

			// If shift is pressed, drop onto the current time
			if (FSlateApplication::Get().GetModifierKeys().IsShiftDown())
			{
				DropFrameNumber = Sequencer->GetLocalTime().Time.FrameNumber;
			}

			FSequencerDragDropParams DragDropParams(Track, TrackRow, ObjectBinding, DropFrameNumber, TRange<FFrameNumber>());

			for (const TSharedPtr<ISequencerTrackEditor>& TrackEditor : TrackEditors)
			{
				if (TrackEditor->OnAllowDrop(DragDropEvent, DragDropParams))
				{
					bAllowDrop = true;
					DropFrameRange = DragDropParams.FrameRange;
					return FReply::Handled();
				}
			}
		}
	}

	return STrackAreaView::OnDragOver(MyGeometry, DragDropEvent);
}

FReply SSequencerTrackAreaView::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	bAllowDrop = false;
	DropFrameRange.Reset();
	WeakDroppedItem = nullptr;

	const TSharedPtr<SOutlinerView> Outliner = WeakOutliner.Pin();
	if (!Outliner.IsValid())
	{
		return STrackAreaView::OnDrop(MyGeometry, DragDropEvent);
	}

	const TSharedPtr<FTrackAreaViewModel> ViewModel = WeakViewModel.Pin();
	if (!ViewModel.IsValid())
	{
		return STrackAreaView::OnDrop(MyGeometry, DragDropEvent);
	}

	WeakDroppedItem = Outliner->HitTestNode(MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition()).Y);
	TSharedPtr<FViewModel> DroppedItem = WeakDroppedItem.Pin();

	FSequencerEditorViewModel* EditorViewModel = ViewModel->GetEditor()->CastThisChecked<FSequencerEditorViewModel>();
	TSharedPtr<FSequencer> Sequencer = EditorViewModel->GetSequencerImpl();

	if (Sequencer && DroppedItem)
	{
		ITrackExtension* TrackDestination = DroppedItem->CastThis<ITrackExtension>();
		ITrackRowExtension* TrackRowDestination = DroppedItem->CastThis<ITrackRowExtension>();
		if (TrackDestination || TrackRowDestination)
		{
			UMovieSceneTrack* Track    = TrackDestination ? TrackDestination->GetTrack() : TrackRowDestination->GetParentTrack();
			const int32       TrackRow = TrackRowDestination ? TrackRowDestination->GetRowIndex() : 0;

			TSharedPtr<IObjectBindingExtension> BindingExtension = DroppedItem->FindAncestorOfType<IObjectBindingExtension>();
			FGuid ObjectBinding = BindingExtension ? BindingExtension->GetObjectGuid() : FGuid();

			// give track editors a chance to process the drag event
			const TArray<TSharedPtr<ISequencerTrackEditor>>& TrackEditors = Sequencer->GetTrackEditors();

			FVector2D LocalPos = MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition());
			FFrameNumber DropFrameNumber = TimeToPixel->PixelToFrame(LocalPos.X).FrameNumber;
			if (Sequencer->GetSequencerSettings()->GetForceWholeFrames())
			{
				DropFrameNumber = FFrameRate::Snap(DropFrameNumber, Sequencer->GetFocusedTickResolution(), Sequencer->GetFocusedDisplayRate()).FrameNumber;
			}

			// If shift is pressed, drop onto the current time
			if (FSlateApplication::Get().GetModifierKeys().IsShiftDown())
			{
				DropFrameNumber = Sequencer->GetLocalTime().Time.FrameNumber;
			}

			FSequencerDragDropParams DragDropParams(Track, TrackRow, ObjectBinding, DropFrameNumber, TRange<FFrameNumber>());

			for (const TSharedPtr<ISequencerTrackEditor>& TrackEditor : TrackEditors)
			{
				if (TrackEditor->OnAllowDrop(DragDropEvent, DragDropParams))
				{
					WeakDroppedItem = nullptr;

					return TrackEditor->OnDrop(DragDropEvent, DragDropParams);
				}
			}
		}
	}

	WeakDroppedItem = nullptr;

	return STrackAreaView::OnDrop(MyGeometry, DragDropEvent);
}

void SSequencerTrackAreaView::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	// The base routes capture loss to the edit tool. Also forward to the time slider controller,
	// which is on this widget's input stack in both views.
	STrackAreaView::OnMouseCaptureLost(CaptureLostEvent);

	if (TimeSliderController.IsValid())
	{
		TimeSliderController->OnMouseCaptureLost();
	}
}

void SSequencerTrackAreaView::OnFocusLost(const FFocusEvent& InFocusEvent)
{
	STrackAreaView::OnFocusLost(InFocusEvent);

	// Focus loss was never routed anywhere, so drags that only receive it could not end. Route it
	// to the edit tool and the time slider controller like OnMouseCaptureLost.
	if (const TSharedPtr<FTrackAreaViewModel> TrackArea = WeakViewModel.Pin())
	{
		if (ISequencerInputHandler* const ToolInputHandler = TrackArea->GetEditTool())
		{
			ToolInputHandler->OnFocusLost(*this, InFocusEvent);
		}
	}

	if (TimeSliderController.IsValid())
	{
		TimeSliderController->OnFocusLost(*this, InFocusEvent);
	}
}

} // namespace Sequencer
} // namespace UE

