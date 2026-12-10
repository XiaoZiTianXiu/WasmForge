// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimeSliderController.h"
#include "Brushes/SlateBoxBrush.h"
#include "Channels/BuiltInChannelEditors.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "Menus/SequencerMarkedFrameContextMenu.h"
#include "Misc/InputState.h"
#include "Misc/KeyHelperUtils.h"
#include "Misc/QualifiedFrameTime.h"
#include "MovieScene.h"
#include "MovieSceneTimeHelpers.h"
#include "MVVM/Extensions/IClockExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/SharedViewModelData.h"
#include "MVVM/ViewModels/CategoryModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/Views/SOutlinerView.h"
#include "MVVM/Views/STrackAreaView.h"
#include "Rendering/DrawElements.h"
#include "ScopedMarkedFrameLayout.h"
#include "SequencerChannelTraits.h"
#include "SequencerCommands.h"
#include "SequencerContextMenus.h"
#include "SequencerSettings.h"
#include "SequencerToolMenuContext.h"
#include "SSequencer.h"
#include "SSequencerSection.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "ToolableTimeline/Caches/ToolableTimelineKeyViewCacheState.h"
#include "ToolableTimeline/DragOperations/ToolableTimelineKeyAndMarkDragOperation.h"
#include "ToolableTimeline/Drawing/ToolableTimelineDrawer.h"
#include "ToolableTimeline/Menus/ToolableTimelineMenu.h"
#include "ToolableTimeline/Menus/ToolableTimelineKeyContextMenu.h"
#include "ToolableTimeline/MouseInputData.h"
#include "ToolableTimeline/ToolableTimelineSettings.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"
#include "ToolableTimeline/Tools/ToolableTimelineBaseTool.h"
#include "ToolableTimeline/Tools/ToolableTimelineKeyRenderer.h"
#include "TrackEditors/TimeWarpTrackEditor.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SToolableTimeline.h"

#define LOCTEXT_NAMESPACE "ToolableTimeSliderController"

namespace UE::Sequencer::ToolableTimeline
{

FToolableTimeSliderController::FToolableTimeSliderController(const FTimeSliderArgs& InTimeSliderArgs, FToolableTimeline& InTimeline)
	: FSequencerTimeSliderController(InTimeSliderArgs, StaticCastSharedPtr<FSequencer>(InTimeline.GetSequencer()))
	, Timeline(InTimeline)
{
}

FToolableTimeSliderController::~FToolableTimeSliderController()
{
	Timeline.GetTimelineSettings().OnSettingChanged().RemoveAll(this);

	if (const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer())
	{
		Sequencer->OnGlobalTimeChanged().RemoveAll(this);
	}
}

double FToolableTimeSliderController::ComputeHeight() const
{
	if (const FStructProperty* const StructProperty
		= FindFProperty<FStructProperty>(UToolableTimelineSettings::StaticClass(), TEXT("Settings")))
	{
		int32 MinHeight = 24;
		int32 MaxHeight = 80;

		if (const FProperty* const HeightProperty = FindFProperty<FProperty>(StructProperty->Struct, TEXT("Height")))
		{
			const FString ClampMinString = HeightProperty->GetMetaData(TEXT("ClampMin"));
			if (!ClampMinString.IsEmpty())
			{
				MinHeight = FCString::Atoi(*ClampMinString);
			}
	
			const FString ClampMaxString = HeightProperty->GetMetaData(TEXT("ClampMax"));
			if (!ClampMaxString.IsEmpty())
			{
				MaxHeight = FCString::Atoi(*ClampMaxString);
			}
		}

		const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();
		return FMath::Clamp<int32>(TimelineSettings.Settings.Height, MinHeight, MaxHeight) + GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCountThisFrame());
	}

	return FSequencerTimeSliderController::ComputeHeight();
}

bool FToolableTimeSliderController::ReservesSingleMarkRow() const
{
	// Marks never draw over this timeline's tick labels, so the single-mark row gets its own reserved row
	return true;
}

int32 FToolableTimeSliderController::OnPaintTimeSlider(const bool bInMirrorLabels
	, const FGeometry& InGeometry
	, const FSlateRect& InCullingRect
	, FSlateWindowElementList& OutDrawElements
	, int32 LayerId
	, const FWidgetStyle& InWidgetStyle
	, const bool bInParentEnabled) const
{
	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const TRange<double> ViewRange = GetViewRange();

	const float LocalSequenceLength = ViewRange.GetUpperBoundValue() - ViewRange.GetLowerBoundValue();
	if (LocalSequenceLength <= 0.f)
	{
		return LayerId;
	}

	const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();
	const ESlateDrawEffect DrawEffects = bInParentEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
	const bool bShowMarkedFrames = SequencerSettings->GetMarkedFrameDisplayMode() != EMarkedFrameDisplayMode::Hidden;
	// The row count is already zero when marks are hidden, matching the ungated calls on the hit-test paths.
	// Keep the row layout so the DrawMarkedFrames call below does not row-pack a second time.
	const FMarkedFrameBandLayout BandLayout = GetMarkedFrameBandLayout();
	const float MarkedFrameLayerHeight = GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCount(BandLayout));
	// The SimpleView timeline shows the band whenever there's any base-timeline room, so min base height is 0
	const FMarkedFrameBandGeometry BandGeometry = FMarkedFrameBandGeometry::Compute(InGeometry, MarkedFrameLayerHeight, /*InMinBaseTimelineHeight=*/0.f);
	const FScrubRangeToScreen MarkedFrameRangeToScreen(ViewRange, BandGeometry.ContentGeometry.Size);
	const FScrubRangeToScreen MarkedFrameRowsRangeToScreen(ViewRange, BandGeometry.RowsGeometry.Size);

	FMouseDrawInputData MouseDrawInput(Timeline.AsShared(), FPointerEvent()
		, BandGeometry.BaseGeometry, InCullingRect, OutDrawElements, LayerId, DrawEffects, bInMirrorLabels);

	const int32 BackgroundLayerId = MouseDrawInput.LayerId;
	Drawing::DrawBackground(MouseDrawInput);

	if (BandGeometry.bUseBand)
	{
		FSlateDrawElement::MakeBox(
			MouseDrawInput.DrawElements,
			BackgroundLayerId,
			BandGeometry.RowsGeometry.ToPaintGeometry(),
			FAppStyle::GetBrush(TEXT("WhiteBrush")),
			MouseDrawInput.DrawEffects,
			TimelineSettings.Settings.LabelBackgroundColor
		);
	}

	const float MajorTickHeight = Drawing::CalculateTickSize(MouseDrawInput);

	FDrawTickArgs DrawTickArgs;
	DrawTickArgs.AllottedGeometry = MouseDrawInput.Geometry;
	DrawTickArgs.bMirrorLabels = bInMirrorLabels;
	DrawTickArgs.bOnlyDrawMajorTicks = false;
	DrawTickArgs.TickColor = TimelineSettings.Settings.TickColor;
	DrawTickArgs.TickTextColor = TimelineSettings.Settings.TickTextColor;
	DrawTickArgs.CullingRect = InCullingRect;
	DrawTickArgs.DrawEffects = MouseDrawInput.DrawEffects;
	DrawTickArgs.StartLayer = MouseDrawInput.LayerId;
	DrawTickArgs.TickOffset = bInMirrorLabels ? 0.f : FMath::Abs(MouseDrawInput.Geometry.GetLocalSize().Y - MajorTickHeight);
	DrawTickArgs.MajorTickHeight = MajorTickHeight;

	MouseDrawInput.LayerId = Drawing::DrawTicks(MouseDrawInput, DrawTickArgs);

	static const FName PlayRangeTopL = TEXT("Sequencer.Timeline.PlayRange_Top_L");
	static const FName PlayRangeBottomL = TEXT("Sequencer.Timeline.PlayRange_Bottom_L");
	static const FName PlayRangeTopR = TEXT("Sequencer.Timeline.PlayRange_Top_R");
	static const FName PlayRangeBottomR = TEXT("Sequencer.Timeline.PlayRange_Bottom_R");

	const FSlateBrush* const PlayRangeTopLBrush = FAppStyle::GetBrush(PlayRangeTopL);
	const FSlateBrush* const PlayRangeTopRBrush = FAppStyle::GetBrush(PlayRangeTopR);
	const FSlateBrush* const PlayRangeBottomLBrush = FAppStyle::GetBrush(PlayRangeBottomL);
	const FSlateBrush* const PlayRangeBottomRBrush = FAppStyle::GetBrush(PlayRangeBottomR);

	FPaintPlaybackRangeArgs PlaybackRangeArgs(PlayRangeTopLBrush, PlayRangeTopRBrush, 6.f);
	PlaybackRangeArgs.SolidFillOpacity = 0.f;

	MouseDrawInput.LayerId = DrawPlaybackRangeExcludedRegions(MouseDrawInput.Geometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MouseDrawInput.RangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = DrawSubSequenceRangeExcludedRegions(MouseDrawInput.Geometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MouseDrawInput.RangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = Drawing::DrawKeys(MouseDrawInput,
		KeyRenderer,
		KeyRendererCache,
		KeyRendererInvalidationFlags
	);

	if (bShowMarkedFrames)
	{
		MouseDrawInput.LayerId = DrawMarkedFrames(BandGeometry.ContentGeometry,
			MarkedFrameRangeToScreen,
			MouseDrawInput.DrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MouseDrawInput.DrawEffects,
			/*bInDrawLabels=*/true,
			/*bInDrawMarkRangeFill=*/true,
			/*bInOffsetRowsForSimpleView=*/true,
			/*bInShortenVerticalLines=*/true,
			/*InMarkedFrames=*/nullptr,
			/*InGlobalMarkedFrames=*/nullptr,
			BandLayout.Layout.Get()
		);
	}

	PlaybackRangeArgs.StartBrush = PlayRangeBottomLBrush;
	PlaybackRangeArgs.EndBrush = PlayRangeBottomRBrush;

	if (BandGeometry.bUseBand)
	{
		MouseDrawInput.LayerId = DrawPlaybackRangeExcludedRegions(BandGeometry.RowsGeometry,
			InCullingRect,
			MouseDrawInput.DrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MarkedFrameRowsRangeToScreen,
			PlaybackRangeArgs
		);

		MouseDrawInput.LayerId = DrawSubSequenceRangeExcludedRegions(BandGeometry.RowsGeometry,
			InCullingRect,
			MouseDrawInput.DrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MarkedFrameRowsRangeToScreen,
			PlaybackRangeArgs
		);
	}

	PlaybackRangeArgs.StartBrush = PlayRangeTopLBrush;
	PlaybackRangeArgs.EndBrush = PlayRangeTopRBrush;
	MouseDrawInput.LayerId = DrawPlaybackRangeMarkers(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = DrawSubSequenceRangeMarkers(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = DrawSubSequenceRangeHashMarks(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	PlaybackRangeArgs.SolidFillOpacity = 0.05f;
	MouseDrawInput.LayerId = DrawSelectionRange(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	PlaybackRangeArgs.StartBrush = PlayRangeBottomLBrush;
	PlaybackRangeArgs.EndBrush = PlayRangeBottomRBrush;
	MouseDrawInput.LayerId = DrawPlaybackRangeMarkers(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = DrawSubSequenceRangeMarkers(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	MouseDrawInput.LayerId = DrawSubSequenceRangeHashMarks(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	// The selection range fill was already drawn in the first pass above (with the top bracket brushes). This
	// second pass only adds the bottom bracket brushes, so leave the fill off here. Drawing it again would
	// blend the translucent fill over itself and make the selection range darker than intended.
	PlaybackRangeArgs.SolidFillOpacity = 0.f;
	MouseDrawInput.LayerId = DrawSelectionRange(BandGeometry.ContentGeometry,
		InCullingRect,
		MouseDrawInput.DrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		MarkedFrameRangeToScreen,
		PlaybackRangeArgs
	);

	if (ActiveTool.IsValid())
	{
		MouseDrawInput.LayerId = ActiveTool->Paint(MouseDrawInput);
	}

	if (TimelineSettings.Settings.bShowDragRangeIndicator)
	{
		MouseDrawInput.LayerId = Drawing::DrawDragRangeIndicator(MouseDrawInput.IncrementDrawLayer());
	}

	if (!bHideScrubHandle)
	{
		MouseDrawInput.LayerId = Drawing::DrawScrubHandle(MouseDrawInput.IncrementDrawLayer());
	}

	if (ActiveTool.IsValid())
	{
		MouseDrawInput.LayerId = ActiveTool->PaintOverlay(MouseDrawInput.IncrementDrawLayer());
	}

	return MouseDrawInput.IncrementDrawLayer().LayerId;
}

int32 FToolableTimeSliderController::OnPaintViewArea(const FGeometry& InGeometry
	, const FSlateRect& InCullingRect
	, FSlateWindowElementList& OutDrawElements
	, int32 LayerId
	, bool bInEnabled
	, const FPaintViewAreaArgs& InArgs) const
{
	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();
	const ESlateDrawEffect DrawEffects = bInEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
	const bool bShowMarkedFrames = SequencerSettings->GetMarkedFrameDisplayMode() != EMarkedFrameDisplayMode::Hidden;

	FMouseDrawInputData MouseDrawInput(Timeline.AsShared(), FPointerEvent()
		, InGeometry, InCullingRect, OutDrawElements, LayerId, DrawEffects);

	if (InArgs.PlaybackRangeArgs.IsSet())
	{
		MouseDrawInput.LayerId = DrawPlaybackRange(InGeometry,
			InCullingRect,
			OutDrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MouseDrawInput.RangeToScreen,
			InArgs.PlaybackRangeArgs.GetValue()
		);

		MouseDrawInput.LayerId = DrawSubSequenceRange(InGeometry,
			InCullingRect,
			OutDrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MouseDrawInput.RangeToScreen,
			InArgs.PlaybackRangeArgs.GetValue()
		);

		FPaintPlaybackRangeArgs PlaybackRangeArgsCopy = InArgs.PlaybackRangeArgs.GetValue();
		PlaybackRangeArgsCopy.SolidFillOpacity = 0.f;
		MouseDrawInput.LayerId = DrawSelectionRange(InGeometry,
			InCullingRect,
			OutDrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			MouseDrawInput.RangeToScreen,
			PlaybackRangeArgsCopy
		);
	}

	if (InArgs.bDisplayTickLines)
	{
		// Draw major tick lines in the section area
		FDrawTickArgs DrawTickArgs;
		DrawTickArgs.AllottedGeometry = InGeometry;
		DrawTickArgs.bMirrorLabels = false;
		DrawTickArgs.bOnlyDrawMajorTicks = true;
		DrawTickArgs.TickColor = TimelineSettings.Settings.TickColor;
		DrawTickArgs.TickTextColor = TimelineSettings.Settings.TickTextColor;
		DrawTickArgs.CullingRect = InCullingRect;
		DrawTickArgs.DrawEffects = DrawEffects;
		// Draw major ticks under sections
		DrawTickArgs.StartLayer = MouseDrawInput.LayerId - 1;
		// Draw the tick the entire height of the section area
		DrawTickArgs.TickOffset = 0.f;
		DrawTickArgs.MajorTickHeight = InGeometry.GetLocalSize().Y;

		Drawing::DrawTicks(MouseDrawInput, DrawTickArgs);
	}

	if (bShowMarkedFrames)
	{
		MouseDrawInput.LayerId = DrawMarkedFrames(InGeometry,
			MouseDrawInput.RangeToScreen,
			OutDrawElements,
			MouseDrawInput.IncrementDrawLayer().LayerId,
			DrawEffects,
			false
		);
	}

	MouseDrawInput.LayerId = DrawScalingAnchors(InGeometry,
		MouseDrawInput.RangeToScreen,
		OutDrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		DrawEffects
	);

	MouseDrawInput.LayerId = DrawVerticalFrames(InGeometry,
		MouseDrawInput.RangeToScreen,
		OutDrawElements,
		MouseDrawInput.IncrementDrawLayer().LayerId,
		DrawEffects
	);

	MouseDrawInput.LayerId = Drawing::DrawAreaViewScrubPosition(MouseDrawInput, InArgs.bDisplayScrubPosition);

	return MouseDrawInput.LayerId;
}

FReply FToolableTimeSliderController::OnMouseButtonDown(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	FReply OutReply = FReply::Unhandled();

	const FMouseInputData MouseInput(Timeline.AsShared(), InGeometry, InPointerEvent);
	const FKey EffectingButton = InPointerEvent.GetEffectingButton();
	const bool bIsLeftOrMiddleMouse = EffectingButton == EKeys::LeftMouseButton || EffectingButton == EKeys::MiddleMouseButton;
	const bool bIsNotRightMouse = EffectingButton != EKeys::RightMouseButton;
	const bool bIsScrubTimeCommandPressed = bIsLeftOrMiddleMouse
		&& CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport);

	// A press during a live captured drag is swallowed so it cannot disturb the drag
	if (IsDragging() && HasAnyInputSurfaceMouseCapture(OwnerWidget))
	{
		return FReply::Handled();
	}

	// When a second button is pressed during a mark drag, ResetMouseDown ends the drag's "Set Mark" transaction,
	// so finalize the contents drag first to land its final section notifications inside the transaction.
	// Reset the operation or the release path would finalize it a second time.
	if (KeyAndMarkDragOperation.IsValid())
	{
		KeyAndMarkDragOperation->FinalizeDrag(Timeline.AsShared());
		KeyAndMarkDragOperation.Reset();
	}

	ResetMouseDown(InGeometry, InPointerEvent);
	ResetPendingToolActivation();

	HoverTarget.Reset();
	// A second button pressed while holding the first must not inherit the toggle skip
	bMarkSelectedOnMouseDown = false;
	ActiveDragTarget = bIsScrubTimeCommandPressed
		? TOptional<FResolvedDragTarget>()
		: ResolveDragTarget(MouseInput, /*bInFromTimeSlider=*/true, /*bInUseMouseDownPosition=*/true);

	const TSharedPtr<IToolableTimelineToolFactory> FactoryToActivate
		= FindToolFactoryToActivate(MouseInput, /*bInIsDoubleClick=*/false);

	const bool bControllerDragTarget = ActiveDragTarget.IsSet() && ActiveDragTarget->IsControllerOwned();
	const bool bControllerOwnedPress = FactoryToActivate.IsValid() || bControllerDragTarget;
	const bool bToolFactoryOverridesControllerTarget = FactoryToActivate.IsValid()
		&& ActiveDragTarget.IsSet() && ActiveDragTarget->IsScrubber();

	bool bToolWantsInputPrepass = ActiveTool.IsValid() && ActiveTool->WantsInputPrepass(MouseInput);

	// 1) Give the active tool a chance to handle the event
	if (bToolWantsInputPrepass)
	{
		OutReply = ActiveTool->OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetControllerDragTargetForToolOwnership();
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	// 2) Activate any new tool only if no current active tool handled the click
	if (FactoryToActivate.IsValid() && (!bControllerDragTarget || bToolFactoryOverridesControllerTarget))
	{
		const TSharedRef<FToolableTimelineBaseTool> NewPendingTool = FactoryToActivate->CreateTool(Timeline);

		if (NewPendingTool->WantsDeferredDragThresholdActivation())
		{
			PendingToolFactory = FactoryToActivate;
			PendingTool = NewPendingTool;

			// Give the pending tool the real press now so it can create its mouse-down operation
			// with the true initial time and pointer position. Only activation remains deferred.
			OutReply = PendingTool->OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);
			if (!ensureMsgf(OutReply.IsEventHandled()
				, TEXT("Tool '%s' wants deferred drag threshold activation but did not handle its pre-activation mouse-down. The tool will never activate.")
				, *NewPendingTool->GetIdentifier().ToString()))
			{
				ResetPendingToolActivation();
				return FReply::Unhandled();
			}

			// Threshold detection and the eventual button-up depend on receiving mouse events even
			// after the cursor leaves the widget. Guarantee capture here rather than trusting each
			// tool's reply to request it. Re-capturing releases first, which Slate reports as a capture loss.
			if (!OwnerWidget.HasMouseCapture())
			{
				OutReply.CaptureMouse(OwnerWidget.AsShared());
			}

			// IMPORTANT: once a pending tool has been armed, do NOT fall through into scrub handling
			return OutReply;
		}

		const FFrameTime InputTickTime = ComputeMouseFrameTime(MouseInput, /*bInCheckSnapping=*/true);

		ActivateTool(NewPendingTool, MouseInput, InputTickTime);

		OutReply = ActiveTool->OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetControllerDragTargetForToolOwnership();
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	// 3) Give active tool exactly one normal handling pass if it did not already pre-handle
	if (bIsNotRightMouse
		//!bControllerOwnedPress
		&& ActiveTool.IsValid()
		&& !bToolWantsInputPrepass)
	{
		OutReply = ActiveTool->OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetControllerDragTargetForToolOwnership();
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	// 4) Begin controller-owned mark/range drag
	if (bIsLeftOrMiddleMouse && ActiveDragTarget.IsSet())
	{
		if (ActiveDragTarget->IsMark() && !TimeSliderArgs.AreMarkedFramesLocked.Get())
		{
			// The middle button never drags a mark, matching the full view. The press takes capture and
			// defers, the first move starts a scrub and a release without one clicks the mark.
			if (EffectingButton == EKeys::MiddleMouseButton)
			{
				LastMousePosition = MouseDownPosition.GetValue();

				return Utils::MakeDragCaptureReply(OwnerWidget.AsShared());
			}

			OutReply = TryBeginMarkDrag(MouseInput);
			if (OutReply.IsEventHandled())
			{
				return OutReply;
			}
		}
		else if (ActiveDragTarget->IsScrubber())
		{
			OutReply = TryBeginScrub(MouseInput);
			if (OutReply.IsEventHandled())
			{
				return OutReply;
			}
		}
		else if (EffectingButton == EKeys::LeftMouseButton
			&& (ActiveDragTarget->IsSelectionRange() || ActiveDragTarget->IsPlaybackRange()))
		{
			// Do not set MouseDragType here.
			// Do not fire begin-drag delegates here.
			// Let the base controller own drag-mode selection and drag-begin notification.
			LastMousePosition = MouseDownPosition.GetValue();

			return Utils::MakeDragCaptureReply(OwnerWidget.AsShared());
		}
	}

	// 5) Only do normal scrub if tool did not handle
	if (bIsLeftOrMiddleMouse && !bControllerOwnedPress)
	{
		OutReply = TryBeginScrub(MouseInput);
		if (OutReply.IsEventHandled())
		{
			return OutReply;
		}
	}

	// 6) Fall back to controller behavior
	if (EffectingButton == EKeys::RightMouseButton)
	{
		return FSequencerTimeSliderController::OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);
	}

	return OutReply;
}

FReply FToolableTimeSliderController::HandleMarkClickRelease(const FKey& InEffectingButton)
{
	// The marks can change while the button is held, so validate the index before using it
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	const int32 MarkIndex = ActiveDragTarget->MarkIndex;

	// Close the transaction mouse down opened before the click handling below, so the selection range
	// sync does not get folded into it
	EndAnyInProgressTransactionalDrag();

	if (MarkedFrames.IsValidIndex(MarkIndex))
	{
		if (bMarkSelectedOnMouseDown)
		{
			// Mouse down already made the selection, so only the selection range sync is left to run
			SyncSelectionRangeToMarkRange(MarkIndex);
		}
		else
		{
			FSequencerTimeSliderController::HandleDragMark_NoDragType(MarkIndex, /*bInForDragStart=*/false);
		}
	}

	// Match the full view: teleport the playhead to the mark's start frame on Shift or when snapping
	// the play time to pressed keys
	const USequencerSettings* const SequencerSettings = Timeline.GetSequencerSettings();
	const bool bSnapPlayTimeToPressedKey = SequencerSettings && SequencerSettings->GetSnapPlayTimeToPressedKey();
	const FModifierKeysState ModifierKeys = FSlateApplication::Get().GetModifierKeys();
	const bool bSnapPlayTimeToMark = ModifierKeys.AreModifersDown(EModifierKey::Shift);
	if ((bSnapPlayTimeToMark || bSnapPlayTimeToPressedKey) && MarkedFrames.IsValidIndex(MarkIndex))
	{
		const FFrameNumber MarkTime = MarkedFrames[MarkIndex].GetStartFrame();
		const bool bEvaluate = InEffectingButton != EKeys::MiddleMouseButton;
		CommitScrubPosition(FFrameTime(MarkTime), /*bIsScrubbing=*/false, bEvaluate);
	}

	ResetInput();
	return FReply::Handled().ReleaseMouseCapture();
}

FReply FToolableTimeSliderController::OnMouseButtonUp(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	FReply OutReply = FReply::Unhandled();

	const FMouseInputData MouseInput(Timeline.AsShared(), InGeometry, InPointerEvent);
	const FKey EffectingButton = InPointerEvent.GetEffectingButton();
	const bool bIsNotRightMouse = EffectingButton != EKeys::RightMouseButton;

	// No controller drag begins from a right press, so a right release must not settle a live
	// drag or open a menu over it. A stale drag without capture falls through and settles below.
	if (IsDragging() && EffectingButton == EKeys::RightMouseButton && HasAnyInputSurfaceMouseCapture(OwnerWidget))
	{
		return FReply::Handled();
	}

	UpdateScrubHoveredKeys();

	// 1) Give the active tool a chance to handle the event
	if (bIsNotRightMouse && ActiveTool.IsValid())
	{
		OutReply = ActiveTool->OnMouseButtonUp(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetInput();
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	// 2) Open timeline context menu
	if (EffectingButton == EKeys::RightMouseButton)
	{
		OutReply = OnMouseButtonUp_ContextMenu(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetInput();
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	const bool bHasMouseCapture = OwnerWidget.HasMouseCapture();

	const bool bLeftMouseUp = EffectingButton == EKeys::LeftMouseButton && bHasMouseCapture;
	const bool bRightMouseUp = EffectingButton == EKeys::RightMouseButton && bHasMouseCapture && TimeSliderArgs.AllowZoom;
	const bool bMiddleMouseUp = EffectingButton == EKeys::MiddleMouseButton && bHasMouseCapture;
	const bool bAnyMouseButtonUp = bLeftMouseUp || bMiddleMouseUp || bRightMouseUp;

	const bool bHasControllerDrag = MouseDragType != DRAG_NONE
		|| ScrubDragOperation.IsSet()
		|| KeyAndMarkDragOperation.IsValid();
	const bool bHasTransactionalDrag = HasTransactionalDrag();

	// A middle press on a mark deferred without starting a drag, see OnMouseButtonDown. Releasing it
	// without a move is a click on that mark, matching the full view, so it resolves before the key
	// selection below can take the release.
	if (bMiddleMouseUp && !bHasControllerDrag && ActiveDragTarget.IsSet() && ActiveDragTarget->IsMark())
	{
		return HandleMarkClickRelease(EffectingButton);
	}

	// 3) Key click/selection handling
	if (!bHasTransactionalDrag && HandleScrubReleaseKeySelection(MouseInput))
	{
		ResetInput();
		return FReply::Handled().ReleaseMouseCapture();
	}

	if (bAnyMouseButtonUp
		&& PendingTool.IsValid()
		&& ActiveDragTarget.IsSet()
		&& ActiveDragTarget->IsMark())
	{
		return HandleMarkClickRelease(EffectingButton);
	}

	// 4) Base class fall through for state management and event broadcasting
	if (bAnyMouseButtonUp && bHasControllerDrag)
	{
		if (KeyAndMarkDragOperation.IsValid() && ActiveDragTarget.IsSet() && ActiveDragTarget->IsMark())
		{
			const FVector2D AccumulatedDelta = KeyAndMarkDragOperation->GetAccumulatedLocalDelta();
			const bool bDidActuallyDrag = !FMath::IsNearlyZero(AccumulatedDelta.X) || !FMath::IsNearlyZero(AccumulatedDelta.Y);
			if (!bDidActuallyDrag)
			{
				return HandleMarkClickRelease(EffectingButton);
			}
		}

		// A zero-move release of a range edge press is a click. Match the full view, where an edge press
		// defers to OnMouseMove and a no-move release selects or toggles the range, teleporting the
		// playhead only on a plain click.
		if ((MouseDragType == DRAG_MARK_START || MouseDragType == DRAG_MARK_END)
			&& DistanceDragged == 0.f
			&& ActiveDragTarget.IsSet() && ActiveDragTarget->IsRangeEdge())
		{
			return HandleMarkClickRelease(EffectingButton);
		}

		if (bHasTransactionalDrag)
		{
			EndAnyInProgressTransactionalDrag();
			ResetInput();
			return FReply::Handled().ReleaseMouseCapture();
		}

		const FFrameTime MouseTime = ComputeMouseFrameTime(MouseInput, true);

		const bool bBaseEndsScrub = MouseDragType == DRAG_SCRUBBING_TIME;

		OutReply = OnMouseButtonUp_MouseDragType(OwnerWidget, InGeometry, InPointerEvent, MouseInput.RangeToScreen, MouseTime);

		if (OutReply.IsEventHandled())
		{
			// The base scrub release branch already fired OnEndScrubberMovement, so drop the
			// operation or ResetInput fires the end delegate a second time
			if (bBaseEndsScrub)
			{
				ScrubDragOperation.Reset();
			}
			ResetInput();
			return OutReply;
		}
	}

	// If Slate has already moved mouse capture elsewhere, we can still receive the
	// button-up after a transactional range/mark drag and must end the BeginDrag.
	if (!bAnyMouseButtonUp
		&& (EffectingButton == EKeys::LeftMouseButton || EffectingButton == EKeys::MiddleMouseButton)
		&& bHasTransactionalDrag)
	{
		EndAnyInProgressTransactionalDrag();
		ResetInput();
		return FReply::Handled().ReleaseMouseCapture();
	}

	ResetInput();
	return OutReply;
}

FReply FToolableTimeSliderController::OnTimeSliderMouseButtonDown(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	// The base override routes time slider presses into the full view's press logic. This timeline's
	// presses must run this controller's own handler, as the interface default did before the override.
	return OnMouseButtonDown(OwnerWidget, InGeometry, InPointerEvent);
}

FReply FToolableTimeSliderController::OnTimeSliderMouseButtonDoubleClick(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	// Same routing as OnTimeSliderMouseButtonDown above
	return OnMouseButtonDoubleClick(OwnerWidget, InGeometry, InPointerEvent);
}

FReply FToolableTimeSliderController::OnMouseMove(SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseMoveImpl(OwnerWidget, InGeometry, InPointerEvent, true);
}

FReply FToolableTimeSliderController::OnMouseMoveImpl(SWidget& OwnerWidget
	, const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const bool bInFromTimeSlider)
{
	const USequencerSettings* const SequencerSettings = Timeline.GetSequencerSettings();
	if (!SequencerSettings)
	{
		return FReply::Unhandled();
	}

	const FMouseInputData MouseInput(Timeline.AsShared(), InGeometry, InPointerEvent);

	FReply OutReply = FReply::Unhandled();

	const bool bLeftMouseDown = InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton);
	const bool bRightMouseDown = InPointerEvent.IsMouseButtonDown(EKeys::RightMouseButton) && TimeSliderArgs.AllowZoom;
	const bool bMiddleMouseDown = InPointerEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);

	// 1) If a tool candidate is pending, only activate it after drag threshold
	if (ShouldBeginPendingToolActivation(InPointerEvent))
	{
		// The pending tool already received the original mouse-down and owns that operation.
		// Activate it now, then let this threshold-crossing event fall through as its first move.
		const FFrameTime InputTickTime = ComputeMouseFrameTime(MouseInput, /*bInCheckSnapping=*/true);

		ActivateTool(PendingTool.ToSharedRef(), MouseInput, InputTickTime);

		// Once the tool has successfully taken over the mouse-down interaction, the
		// controller's original hit target becomes stale and must not keep steering
		// subsequent mouse-move routing.
		ResetControllerDragTargetForToolOwnership();

		// Intentionally fall through to below
	}

	// 2) Handle controller mouse drag
	if (bRightMouseDown)
	{
		OutReply = OnMouseMove_RightMouseDown(InGeometry, InPointerEvent, *SequencerSettings);
	}
	else if ((bLeftMouseDown || bMiddleMouseDown) && KeyAndMarkDragOperation.IsValid())
	{
		if (bDragMarkMovesRangeContents && ActiveDragTarget.IsSet() && ActiveDragTarget->IsMark())
		{
			bDragMarkMovesRangeContents = false;

			// Shift+dragging a range body also carries the range's contents, sampled at the first drag
			// update to match where the full view samples it
			if (InPointerEvent.IsShiftDown())
			{
				CaptureMarkRangeContents(ActiveDragTarget->MarkIndex);

				TSet<FSequencerSelectedKey> RangeKeys;
				TSet<UMovieSceneSection*> RangeSections;
				if (const TSharedPtr<FSequencer> Sequencer = MouseInput.Timeline->GetSequencer())
				{
					KeyHelperUtils::ResolveCapturedRangeContents(*Sequencer->GetNodeTree()
						, DragMarkRangeKeys, DragMarkRangeSections, &RangeKeys, &RangeSections);
				}

				// Expand to the full moving set, adding grouped partner sections and dropping groups with a
				// locked member, matching the full view's HandleDragMark
				const TSet<UMovieSceneSection*> MovingSections = KeyHelperUtils::GetMovableSectionSet(RangeSections);

				// Rebuild the drag operation around the captured contents rather than letting it read the
				// selection, which still holds the keys and sections the user picked and which must stay
				// put. This also re-anchors the drag on this first move, matching the full view's drag
				// threshold.
				KeyAndMarkDragOperation = MakeUnique<FToolableTimelineKeyAndMarkDragOperation<FChannelKeyCache>>(MouseInput
					, GetViewRange()
					, ActiveDragTarget->MarkIndex
					, MoveTemp(RangeKeys)
					, MovingSections);
			}
		}

		KeyAndMarkDragOperation->UpdateMarkDragAndKeys(MouseInput);

		LastMousePosition = InPointerEvent.GetScreenSpacePosition();

		OutReply = Utils::MakeDragCaptureReply(MouseInput.OwnerWidget);
	}
	else if ((bLeftMouseDown || bMiddleMouseDown) && ScrubDragOperation.IsSet())
	{
		ScrubDragOperation->UpdateDrag(MouseInput);

		LastMousePosition = InPointerEvent.GetScreenSpacePosition();

		const FFrameTime ScrubTime = ResolveAndUpdateScrubTime(MouseInput);
		if (!LastCommittedScrubTime.IsSet() || LastCommittedScrubTime.GetValue() != ScrubTime)
		{
			CommitScrubPosition(ScrubTime, /*bIsScrubbing=*/true, /*bEvaluate=*/!bMiddleMouseDown);
			LastCommittedScrubTime = ScrubTime;
		}

		return Utils::MakeDragCaptureReply(MouseInput.OwnerWidget);
	}
	else if (bLeftMouseDown || bMiddleMouseDown)
	{
		// A middle press on a mark deferred, so its first move starts a scrub, matching the full view
		if (bMiddleMouseDown && MouseDragType == DRAG_NONE && ActiveDragTarget.IsSet() && ActiveDragTarget->IsMark())
		{
			return BeginScrubAt(MouseInput);
		}

		const bool bHasDragType = MouseDragType != DRAG_NONE;
		const bool bIsTargetRangeStartEnd = ActiveDragTarget.IsSet()
				&& (ActiveDragTarget->IsPlaybackRange() || ActiveDragTarget->IsSelectionRange());
		const bool bShouldRouteRangeDragToBase = MouseDownPosition.IsSet() && (bHasDragType || bIsTargetRangeStartEnd);

		if (bShouldRouteRangeDragToBase)
		{
			FSequencerTimeSliderController::OnMouseMove_LeftAndMiddleMouseDown(
				InGeometry,
				InPointerEvent,
				bInFromTimeSlider,
				MouseInput.RangeToScreen,
				*SequencerSettings
			);

			return Utils::MakeDragCaptureReply(MouseInput.OwnerWidget);
		}
	}

	// 3) Only do hover/hit test when not actively dragging
	const bool bIsDragging = MouseDragType != DRAG_NONE
		|| KeyAndMarkDragOperation.IsValid()
		|| ScrubDragOperation.IsSet();

	if (!bIsDragging)
	{
		if (CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
		{
			HoverTarget.Reset();
			HoverMarkIndex = INDEX_NONE;
			HoverMarkedFrameRangeIndex = INDEX_NONE;
			Timeline.GetKeySelection().ClearHoveredKeys();
		}
		else
		{
			HoverTarget = ResolveDragTarget(MouseInput, bInFromTimeSlider, /*bInUseMouseDownPosition=*/false);

			// Restrict the marked frames hover highlight to where the element is actually drawn. Ranges only within
			// the band's mark rows (not the tick/frame-number/key area below), and single-frame marks only on the
			// band's bottom row, which in Stack mode is the single shared row. Edge/body dragging can still reach
			// into the timeline area. That is resolved separately on mouse-down, so only the highlight is gated here.
			const float MarkedFrameLayerHeight = GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCountThisFrame());
			const float SingleLayerHeight = GetMarkedFrameLayerHeight(1);
			const float MarkRowTopY = FMath::Max(0.f, MarkedFrameLayerHeight - SingleLayerHeight);
			const float MarkRowBottomY = FMath::Max(MarkedFrameLayerHeight, SingleLayerHeight);
			const float MarkRangeRowsBottomY = MarkedFrameLayerHeight;
			const double CursorY = MouseInput.LocalPosition.Y;
			const bool bCursorInBand = CursorY <= MarkRangeRowsBottomY;
			const bool bCursorOnMarkRow = CursorY >= MarkRowTopY && CursorY <= MarkRowBottomY;

			const bool bHoverMark = HoverTarget.IsSet() && HoverTarget->IsMark() && !HoverTarget->IsRange() && bCursorOnMarkRow;
			const bool bHoverMarkRange = HoverTarget.IsSet() && HoverTarget->IsRange() && bCursorInBand;

			HoverMarkIndex = bHoverMark ? HoverTarget->MarkIndex : INDEX_NONE;
			HoverMarkedFrameRangeIndex = bHoverMarkRange ? HoverTarget->MarkIndex : INDEX_NONE;

			// ResolveDragTarget's key query already produced the strict hovered-key set, except when the
			// active tool pre-empted it before the query ran. Its X-pixel fallback keys are looser than
			// the highlight wants, but that path only runs when the strict query found nothing.
			if (HoverTarget->HitType == EResolvedMouseHit::Tool
				&& HoverTarget->bToolHasPriorityHit
				&& !HoverTarget->bToolBlocksContent)
			{
				TSet<FSequencerSelectedKey> NewHoveredKeys;
				GetKeysUnderMouse(MouseInput, InPointerEvent.GetScreenSpacePosition(), NewHoveredKeys);
				Timeline.GetKeySelection().SetHoveredKeys(NewHoveredKeys);
			}
			else if (HoverTarget->bHoveredKeysFromPixelFallback)
			{
				Timeline.GetKeySelection().ClearHoveredKeys(/*bInSync=*/false);
			}
			else
			{
				Timeline.GetKeySelection().SetHoveredKeys(HoverTarget->HoveredKeys);
			}
		}
	}

	// 4) Give the active tool a chance to handle the event first
	if (ActiveTool.IsValid())
	{
		OutReply = ActiveTool->OnMouseMove(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	return OutReply;
}

FReply FToolableTimeSliderController::OnMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	// A double click during a live captured drag is swallowed like the press above
	if (IsDragging() && HasAnyInputSurfaceMouseCapture(OwnerWidget))
	{
		return FReply::Handled();
	}

	FReply OutReply = FReply::Unhandled();

	// Give the active tool a chance to handle the event
	if (ActiveTool.IsValid())
	{
		OutReply = ActiveTool->OnMouseButtonDoubleClick(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}
	}

	const FMouseInputData MouseInput(Timeline.AsShared(), InGeometry, InPointerEvent);

	// Handle mark double-click before tool activation, because falling through would activate the retime tool,
	// which sets the selection range to the view range
	if (TryOpenMarkedFrameEditDialog(InGeometry, InPointerEvent, /*bInFromTimeSlider=*/true))
	{
		return FReply::Handled();
	}

	if (const TSharedPtr<IToolableTimelineToolFactory> FactoryToActivate = FindToolFactoryToActivate(MouseInput, /*bInIsDoubleClick=*/true))
	{
		const TSharedRef<FToolableTimelineBaseTool> NewTool = FactoryToActivate->CreateTool(Timeline);
		const FFrameTime MouseFrameTime = ComputeMouseFrameTime(MouseInput, /*bInCheckSnapping=*/true);

		ActivateTool(NewTool, MouseInput, MouseFrameTime);

		OutReply = ActiveTool->OnMouseButtonDoubleClick(OwnerWidget, InGeometry, InPointerEvent);

		TryCloseActiveToolRequest();

		if (OutReply.IsEventHandled())
		{
			ResetControllerDragTargetForToolOwnership();

			return ActiveTool.IsValid() ? OutReply : FReply::Handled().ReleaseMouseCapture();
		}

		DeactivateTool();
	}

	// This handler only receives time slider band events, so the base fall-through takes the band path.
	// The mark edit dialog attempt already ran above, so the fall-through skips its hit test.
	return OnMouseButtonDoubleClickImpl(OwnerWidget, InGeometry, InPointerEvent, /*bInFromTimeSlider=*/true, /*bInTryMarkEditDialog=*/false);
}

void FToolableTimeSliderController::OnMouseEnter(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	if (ActiveTool.IsValid())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		ActiveTool->OnMouseEnter(OwnerWidget, InGeometry, InPointerEvent);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		TryCloseActiveToolRequest();
	}
}

void FToolableTimeSliderController::OnMouseLeave(SWidget& OwnerWidget, const FPointerEvent& InPointerEvent)
{
	HoverTarget.Reset();
	HoverMarkIndex = INDEX_NONE;
	HoverMarkedFrameRangeIndex = INDEX_NONE;

	Timeline.GetKeySelection().ResetHoveredKeysAndSelectionPreview();

	InvalidateKeyRendererKeyState();

	if (ActiveTool.IsValid())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		ActiveTool->OnMouseLeave(OwnerWidget, InPointerEvent);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		TryCloseActiveToolRequest();
	}
}

FCursorReply FToolableTimeSliderController::OnCursorQuery(const SWidget& OwnerWidget
	, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) const
{
	const bool bIsScrubDragging = InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton)
		&& CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport);
	if (bIsScrubDragging)
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}

	if (ActiveTool.IsValid())
	{
		const FCursorReply Reply = ActiveTool->OnCursorQuery(OwnerWidget, InGeometry, InPointerEvent);
		if (Reply.IsEventHandled())
		{
			return Reply;
		}
	}

	// A range's edges resize with a plain drag and show the resize cursor. Any other mark hit moves
	// whole and shows the move cursor, matching the base time slider. The move drag operation also
	// shows it, because that drag only ever moves marks whole (with any keys riding along).
	if (KeyAndMarkDragOperation.IsValid())
	{
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}

	if (MouseDragType == DRAG_MARK_START
		|| MouseDragType == DRAG_MARK_END)
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}

	if (MouseDragType == DRAG_MARK)
	{
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}

	const FResolvedDragTarget* CursorTarget = nullptr;
	if (ActiveDragTarget.IsSet() && ActiveDragTarget->IsResizeTarget())
	{
		CursorTarget = &ActiveDragTarget.GetValue();
	}
	else if (HoverTarget.IsSet() && HoverTarget->IsResizeTarget())
	{
		CursorTarget = &HoverTarget.GetValue();
	}

	if (CursorTarget)
	{
		// Selection and playback range bounds keep the resize cursor
		const bool bWholeMarkMove = CursorTarget->IsMark() && !CursorTarget->IsRangeEdge();
		return FCursorReply::Cursor(bWholeMarkMove ? EMouseCursor::CardinalCross : EMouseCursor::ResizeLeftRight);
	}

	return FCursorReply::Unhandled();
}

FReply FToolableTimeSliderController::OnKeyDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (ActiveTool.IsValid())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const FReply Reply = ActiveTool->OnKeyDown(OwnerWidget, InGeometry, InKeyEvent);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		TryCloseActiveToolRequest();

		if (Reply.IsEventHandled())
		{
			return Reply;
		}
	}

	if (Timeline.GetCommandList()->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply FToolableTimeSliderController::OnKeyUp(SWidget& OwnerWidget, const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (ActiveTool.IsValid())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const FReply Reply = ActiveTool->OnKeyUp(OwnerWidget, InGeometry, InKeyEvent);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		TryCloseActiveToolRequest();

		if (Reply.IsEventHandled())
		{
			return Reply;
		}
	}

	return FReply::Unhandled();
}

void FToolableTimeSliderController::OnMouseCaptureLost()
{
	// Controller-level cleanup for an abandoned controller drag or pending press
	FSequencerTimeSliderController::OnMouseCaptureLost();

	if (ActiveTool.IsValid())
	{
		ActiveTool->OnMouseCaptureLost();
	}
}

void FToolableTimeSliderController::OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent)
{
	// Controller-level cleanup for an abandoned controller drag or pending press
	FSequencerTimeSliderController::OnFocusLost(OwnerWidget, InFocusEvent);

	if (ActiveTool.IsValid())
	{
		ActiveTool->OnFocusLost(OwnerWidget, InFocusEvent);
	}
}

bool FToolableTimeSliderController::HasAnyInputSurfaceMouseCapture(const SWidget& InEventWidget) const
{
	return InEventWidget.HasMouseCapture() || Utils::HasTimelineMouseCapture(Timeline);
}

TSharedPtr<SWidget> FToolableTimeSliderController::OpenContextMenu(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	using namespace UE::Sequencer::MarkedFrameContextMenu;

	const FMouseInputData MouseInput(Timeline.AsShared(), InGeometry, InPointerEvent);

	if (const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer())
	{
		TSet<FSequencerSelectedKey> KeysUnderMouse;
		GetKeysUnderMouse(MouseInput, InPointerEvent.GetScreenSpacePosition(), KeysUnderMouse);

		// Keys are tested before marks, matching ResolveDragTarget's press priority, so a key
		// rendered at a marked frame's pixel still gets its own context menu
		if (KeysUnderMouse.IsEmpty())
		{
			FSequencerMarkedFrameContextMenu::FArgs MarkedFrameArgs;
			MarkedFrameArgs.WeakSequencer = Sequencer;
			MarkedFrameArgs.WeakTimeSliderController = AsShared();
			MarkedFrameArgs.Geometry = InGeometry;
			MarkedFrameArgs.PointerEvent = InPointerEvent;
			MarkedFrameArgs.FrameNumber = ComputeMouseFrameTime(MouseInput, /*bInCheckSnapping=*/true).FrameNumber;
			if (const TSharedPtr<SWidget> MarkedFrameMenu = FSequencerMarkedFrameContextMenu::GenerateMarkedFrameContextMenu(MarkedFrameArgs))
			{
				return MarkedFrameMenu;
			}
		}

		FToolableTimelineKeySelection& KeySelection = Timeline.GetKeySelection();
		const USequencerSettings* const SequencerSettings = Timeline.GetSequencerSettings();

		const bool bShouldSelectRightClickedKeys = SequencerSettings
			&& SequencerSettings->IsSimpleView()
			&& !Utils::ShouldUseControlModifierToMoveKeys()
			&& !KeysUnderMouse.IsEmpty();

		if (bShouldSelectRightClickedKeys)
		{
			const TSet<FSequencerSelectedKey> SelectedKeys = KeySelection.GetSelectedKeys();

			// Preserve existing multi-selection if the clicked key is already selected
			if (KeysUnderMouse.Intersect(SelectedKeys).Num() == 0)
			{
				KeySelection.SelectKeys(KeysUnderMouse, /*bInAddToSelection=*/false);
			}
		}

		// Only generate the key context menu if the keys under the mouse match the selected keys
		const TSet<FSequencerSelectedKey> SelectedKeys = Timeline.GetKeySelection().GetSelectedKeys();

		if (!KeysUnderMouse.IsEmpty() && KeysUnderMouse.Intersect(SelectedKeys).Num() > 0)
		{
			return FToolableTimelineKeyContextMenu::GenerateWidget(MouseInput);
		}
	}

	return FToolableTimelineMenu::GenerateWidget(MouseInput);
}

bool FToolableTimeSliderController::AreRangesDisplayFrameAligned() const
{
	// This timeline draws whole display frames, so a range is presented as covering every frame it touches
	return true;
}

TSharedPtr<FToolableTimelineBaseTool> FToolableTimeSliderController::GetActiveTool() const
{
	return ActiveTool;
}

TSharedPtr<FToolableTimelineBaseTool> FToolableTimeSliderController::GetToolWithMouseDownOperation() const
{
	return ActiveTool.IsValid() && ActiveTool->HasMouseDownOperation() ? ActiveTool : PendingTool;
}

void FToolableTimeSliderController::AbandonToolWithMouseDownOperation()
{
	const TSharedPtr<FToolableTimelineBaseTool> Tool = GetToolWithMouseDownOperation();
	if (!Tool.IsValid())
	{
		return;
	}

	Tool->AbandonDrag();

	// A pending tool has no OnToolClosed binding yet, so its close request alone cannot tear it down
	if (Tool == PendingTool)
	{
		ResetPendingToolActivation();
	}
}

void FToolableTimeSliderController::ActivateTool(const TSharedRef<FToolableTimelineBaseTool>& InTool
	, const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime)
{
	if (ActiveTool.IsValid())
	{
		DeactivateTool();
	}

	ActiveTool = InTool;

	ActiveTool->BindCommands(Timeline.GetCommandList());
	ActiveTool->OnToolClosed().AddSP(this, &FToolableTimeSliderController::DeactivateTool);
	ActiveTool->NotifyToolActivated(InMouseInput, InInputTickTime);

	Timeline.NotifyToolActivated();

	bHideScrubHandle = ActiveTool->ShouldHideScrubberOnActivation();

	ResetPendingToolActivation();
}

void FToolableTimeSliderController::DeactivateTool()
{
	if (ActiveTool.IsValid())
	{
		ActiveTool->OnToolClosed().RemoveAll(this);
		ActiveTool->UnbindCommands(Timeline.GetCommandList());
		ActiveTool->NotifyToolDeactivated();

		Timeline.NotifyToolDeactivated();

		ActiveTool.Reset();

		Timeline.KeySelection.ClearHoveredKeys();
		Timeline.KeySelection.ClearSelectionPreview();
	}

	bHideScrubHandle = false;
}

double FToolableTimeSliderController::GetMajorTickDrawSize() const
{
	if (FontMeasureService.IsValid())
	{
		const double FontSize = Timeline.GetTimelineSettings().Settings.MajorTickFontSize;
		const FSlateFontInfo TickFrameFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), FontSize);
		const FVector2d TextDrawSize = FontMeasureService->Measure(TEXT("0"), TickFrameFont);
		return TextDrawSize.Y + (Drawing::Constants::FrameLabelOffset.Y * 2.);
	}
	return 0.;
}

int32 FToolableTimeSliderController::GetMarkedFrameBandRowCountThisFrame() const
{
	if (!CachedMarkedFrameBandRowCount.IsSet())
	{
		CachedMarkedFrameBandRowCount = GetMarkedFrameBandRowCount();
	}

	return CachedMarkedFrameBandRowCount.GetValue();
}

FGeometry FToolableTimeSliderController::GetBaseTimelineGeometry(const FGeometry& InGeometry) const
{
	// The SimpleView timeline shows the band whenever there's any base-timeline room, so min base height is 0
	const FMarkedFrameBandGeometry BandGeometry = FMarkedFrameBandGeometry::Compute(InGeometry
		, GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCountThisFrame()), /*InMinBaseTimelineHeight=*/0.f);

	return BandGeometry.BaseGeometry;
}

bool FToolableTimeSliderController::IsDragging() const
{
	return KeyAndMarkDragOperation.IsValid()
		|| ScrubDragOperation.IsSet()
		|| MouseDragType != DRAG_NONE;
}

const TOptional<FToolableTimelineScrubDragOperation>& FToolableTimeSliderController::GetScrubDragOperation() const
{
	return ScrubDragOperation;
}

bool FToolableTimeSliderController::IsScrubHandleHidden() const
{
	return bHideScrubHandle;
}

bool FToolableTimeSliderController::GetGridMetrics(const FGeometry& InGeometry, double& OutMajorGridStep, int32& OutMinorDivisions) const
{
	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	const TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface = Sequencer->GetNumericTypeInterface();
	if (!NumericTypeInterface.IsValid())
	{
		return false;
	}

	const float LocalWidth = InGeometry.GetLocalSize().X;
	if (LocalWidth <= 0)
	{
		return false;
	}

	const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();
	const FFrameRate FocusedDisplayRate = Sequencer->GetFocusedDisplayRate();
	const TRange<double> ViewRange = GetViewRange();

	const double ViewStart = ViewRange.GetLowerBoundValue();
	const double ViewEnd = ViewRange.GetUpperBoundValue();

	return FocusedDisplayRate.ComputeGridSpacing(
		LocalWidth / (ViewEnd - ViewStart),
		OutMajorGridStep,
		OutMinorDivisions,
		TimelineSettings.Settings.MinMinorTickSize,
		TimelineSettings.Settings.DesiredMajorTickSize
	);
}

bool FToolableTimeSliderController::IsSnapEnabled() const
{
	const USequencerSettings* const SequencerSettings = Timeline.GetSequencerSettings();
	return SequencerSettings ? SequencerSettings->GetIsSnapEnabled() : false;
}

FToolableTimeSliderController::FScrubberMetrics FToolableTimeSliderController::GetScrubPixelMetrics(const FQualifiedFrameTime& InScrubTime
	, const FScrubRangeToScreen& InRangeToScreen, const float InDilationPixels) const
{
	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return FScrubberMetrics();
	}

	static constexpr float MinScrubSize = 1.f;
	static constexpr float HalfMinScrubSize = MinScrubSize * .5f;

	const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();
	const FFrameRate DisplayRate = GetDisplayRate();
	const FFrameNumber Frame = InScrubTime.ConvertTo(DisplayRate).FloorToFrame();

	float FrameStartPixel = InRangeToScreen.InputToLocalX(Frame / DisplayRate);
	float FrameEndPixel = InRangeToScreen.InputToLocalX((Frame + 1) / DisplayRate);

	const float RoundedStartPixel = FMath::RoundToInt(FrameStartPixel);

	FrameStartPixel = RoundedStartPixel;
	FrameEndPixel -= (FrameStartPixel - RoundedStartPixel);
	FrameEndPixel = FMath::Max(FrameEndPixel, FrameStartPixel + 1);

	FScrubberMetrics Metrics;

	// Store off the pixel width of the frame
	Metrics.FrameExtentsPx = TRange<float>(FrameStartPixel - InDilationPixels, FrameEndPixel + InDilationPixels);

	// Set the style of the scrub handle
	Metrics.Style = Sequencer->GetScrubStyle();

	// Always draw the extents on the section area for frame block styles
	Metrics.bDrawExtents = true;

	const float ScrubPixel = InRangeToScreen.InputToLocalX(InScrubTime.AsSeconds());

	Metrics.HandleRangePx = TimelineSettings.Settings.bDrawWholeFrameScrubber
		? Metrics.FrameExtentsPx
		: TRange<float>(ScrubPixel - HalfMinScrubSize - InDilationPixels
			, ScrubPixel + HalfMinScrubSize + InDilationPixels);

	return Metrics;
}

FReply FToolableTimeSliderController::TryBeginScrub(const FMouseInputData& InMouseInput)
{
	if (!bMouseDownInRegion || MouseDragType != DRAG_NONE)
	{
		return FReply::Unhandled();
	}

	if (ActiveDragTarget.IsSet())
	{
		if (ActiveDragTarget->IsSelectionRange()
			|| ActiveDragTarget->IsPlaybackRange()
			|| ActiveDragTarget->IsMark())
		{
			return FReply::Unhandled();
		}
	}

	return BeginScrubAt(InMouseInput);
}

FReply FToolableTimeSliderController::BeginScrubAt(const FMouseInputData& InMouseInput)
{
	// If scrub begins on empty space, clear key selection immediately.
	// If scrub begins over keys, keep selection so mouse-up can decide the key selection behavior.
	if (Timeline.GetTimelineSettings().Settings.bClearSelectionOnScrub)
	{
		TSet<FSequencerSelectedKey> KeysUnderMouse;
		GetKeysUnderMouse(InMouseInput, InMouseInput.PointerEvent.GetScreenSpacePosition(), KeysUnderMouse);
		if (KeysUnderMouse.IsEmpty())
		{
			Timeline.GetKeySelection().ClearSelectedKeys();
		}
	}

	ClearMarkSelection();

	// A second button press can reach here with the previous scrub still open, so close it first
	EndAnyInProgressScrub();

	LastMousePosition = InMouseInput.PointerEvent.GetScreenSpacePosition();
	MouseDragType = DRAG_SCRUBBING_TIME;
	bHideScrubHandle = false;
	ScrubDragOperation.Emplace(InMouseInput, GetViewRange());

	TimeSliderArgs.OnBeginScrubberMovement.ExecuteIfBound();

	// Move the scrub head to the click location immediately on mouse-down, rather than waiting for the
	// first drag or the mouse-up. Mirrors the drag-update commit in OnMouseMoveImpl so a plain press
	// jumps the playhead straight away.
	const bool bMiddleMouseDown = InMouseInput.PointerEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);
	const FFrameTime ScrubTime = ResolveAndUpdateScrubTime(InMouseInput);
	if (!LastCommittedScrubTime.IsSet() || LastCommittedScrubTime.GetValue() != ScrubTime)
	{
		CommitScrubPosition(ScrubTime, /*bIsScrubbing=*/true, /*bEvaluate=*/!bMiddleMouseDown);
		LastCommittedScrubTime = ScrubTime;
	}

	return Utils::MakeDragCaptureReply(InMouseInput.OwnerWidget);
}

FReply FToolableTimeSliderController::TryBeginMarkDrag(const FMouseInputData& InMouseInput)
{
	const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	if (!SequencerSelection.IsValid()
		|| !ActiveDragTarget.IsSet()
		|| !ActiveDragTarget->IsMark()
		|| !MarkedFrames.IsValidIndex(ActiveDragTarget->MarkIndex))
	{
		return FReply::Unhandled();
	}

	FMarkedFrameSelection& MarkedFrameSelection = SequencerSelection->MarkedFrames;

	const bool bControlDown = InMouseInput.PointerEvent.IsControlDown();
	const bool bShiftDown = InMouseInput.PointerEvent.IsShiftDown();

	const bool bHitRangeMark = MarkedFrames[ActiveDragTarget->MarkIndex].IsRange();

	const bool bToggleSelection = bControlDown || bShiftDown;
	const bool bMarkAlreadySelected = MarkedFrameSelection.IsSelected(ActiveDragTarget->MarkIndex);

	// Match the full view. A plain grab of an unselected mark starts a mark only move, so the keys must
	// not ride along. Recorded here instead of clearing the key selection to enforce it, which threw the
	// user's selection away just for grabbing a mark.
	bDragMarkCarriesKeySelection = bToggleSelection || bMarkAlreadySelected;

	if (!bToggleSelection && !bMarkAlreadySelected)
	{
		// Only the mark selection is exclusive. The keys, sections and outliner rows the user had selected survive the grab.
		MarkedFrameSelection.Empty();
		MarkedFrameSelection.Select(ActiveDragTarget->MarkIndex);
		bMarkSelectedOnMouseDown = true;
	}
	else if (bToggleSelection && !bMarkAlreadySelected)
	{
		// Ctrl/Shift also selects the grabbed mark so the drag moves it too, matching the full view.
		// This must happen at mouse down, because the drag operation below snapshots the moving set on construction.
		MarkedFrameSelection.Select(ActiveDragTarget->MarkIndex);
		bMarkSelectedOnMouseDown = true;
	}

	// Capturing the range's contents is deferred to the first drag update in OnMouseMoveImpl.
	// Capturing here would walk the tree for a Shift+click that never drags, which the full view
	// avoids by capturing only after its drag threshold. Shift is read there too, so both
	// views decide contents-carry from the same moment.
	bDragMarkMovesRangeContents = ActiveDragTarget->bIsRangeBody && bHitRangeMark;

	if (ActiveDragTarget->IsRangeEdge())
	{
		LastMousePosition = InMouseInput.PointerEvent.GetScreenSpacePosition();
		MouseDragType = ActiveDragTarget->bIsRangeStartEdge ? DRAG_MARK_START : DRAG_MARK_END;
		DragMarkedFrameIndex = ActiveDragTarget->MarkIndex;
		const FMovieSceneMarkedFrame& HitMarkedFrame = MarkedFrames[ActiveDragTarget->MarkIndex];
		DragMarkedFrameBounds = TRange<FFrameNumber>(HitMarkedFrame.GetStartFrame(), HitMarkedFrame.GetEndFrame());
		TimeSliderArgs.OnMarkBeginDrag.ExecuteIfBound();

		return Utils::MakeDragCaptureReply(InMouseInput.OwnerWidget);
	}

	// Alt expands the drag to every mark sharing the start frame only for line and label grabs,
	// matching the full view. A range-body grab moves just the grabbed range.
	if (InMouseInput.PointerEvent.IsAltDown() && !bControlDown && !bShiftDown && !ActiveDragTarget->bIsRangeBody)
	{
		SelectMarksAtSameStartFrame(ActiveDragTarget->MarkIndex);
	}

	LastMousePosition = InMouseInput.PointerEvent.GetScreenSpacePosition();
	MouseDragType = DRAG_MARK;

	// This drag is driven by KeyAndMarkDragOperation, clear anything the shared base path accumulated
	ResetPendingMarkDrag();

	TimeSliderArgs.OnMarkBeginDrag.ExecuteIfBound();
	KeyAndMarkDragOperation = MakeUnique<FToolableTimelineKeyAndMarkDragOperation<FChannelKeyCache>>(InMouseInput
		, GetViewRange()
		, ActiveDragTarget->MarkIndex
		, bDragMarkCarriesKeySelection);

	return Utils::MakeDragCaptureReply(InMouseInput.OwnerWidget);
}

TSharedPtr<FSequencerEditorViewModel> FToolableTimeSliderController::GetSequencerViewModel() const
{
	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	return Sequencer.IsValid() ? Sequencer->GetViewModel() : nullptr;
}

TSharedPtr<FSequencerSelection> FToolableTimeSliderController::GetSequencerSelection() const
{
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = GetSequencerViewModel();
	return ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
}

TSharedPtr<FSequenceModel> FToolableTimeSliderController::GetRootSequenceModel() const
{
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = GetSequencerViewModel();
	return ViewModel.IsValid() ? ViewModel->GetRootSequenceModel() : nullptr;
}

TRange<FFrameNumber> FToolableTimeSliderController::GetScrubWholeFrameRange() const
{
	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline.GetTimeSliderController();
	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();

	const FFrameTime ScrubTimeTick = TimeSliderController->GetScrubPosition();

	// Find the display frame under the scrubber
	const FFrameTime ScrubTimeDisplay = FFrameRate::TransformTime(ScrubTimeTick, TickResolution, DisplayRate);
	const FFrameNumber DisplayFrame = ScrubTimeDisplay.FloorToFrame();

	return Utils::MakeTickRangeFromDisplayFrame(DisplayFrame, DisplayRate, TickResolution);
}

TRange<FFrameNumber> FToolableTimeSliderController::GetValidKeyRange() const
{
	const TRange<FFrameNumber> UnboundedKeyRange = FToolableTimelineKeyViewCacheState::GetUnboundedKeyRange();

	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return UnboundedKeyRange;
	}

	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return UnboundedKeyRange;
	}

	const UMovieScene* const FocusedMovieScene = FocusedSequence->GetMovieScene();
	if (!FocusedMovieScene)
	{
		return UnboundedKeyRange;
	}

	const TRange<FFrameNumber> KeyRange = Sequencer->GetSubSequenceRange().Get(FocusedMovieScene->GetPlaybackRange());
	if (KeyRange.IsEmpty())
	{
		return KeyRange;
	}

	// Both bounds round up to the first whole tick that lands in the presented frame span
	const FFrameNumber RangeStart = GetRangeStartTickTime(MovieScene::DiscreteInclusiveLower(KeyRange)).CeilToFrame();
	const FFrameNumber RangeEnd = GetRangeEndTickTime(MovieScene::DiscreteExclusiveUpper(KeyRange)).CeilToFrame();

	return TRange<FFrameNumber>(TRangeBound<FFrameNumber>::Inclusive(RangeStart), TRangeBound<FFrameNumber>::Exclusive(RangeEnd));
}

FFrameTime FToolableTimeSliderController::SnapFrameTimeToDisplayFrame(const FFrameTime& InTickTime) const
{
	const FFrameRate TickResolution = GetTickResolution();
	const FFrameRate DisplayRate = GetDisplayRate();

	return FFrameRate::Snap(InTickTime, TickResolution, DisplayRate);
}

void FToolableTimeSliderController::ResetInput()
{
	// Several mouse up paths return before the base class end of drag handling, so close the scrub here
	EndAnyInProgressScrub();

	ResetMouseInput();

	MouseDragType = DRAG_NONE;
	DragMarkedFrameIndex = INDEX_NONE;
	DistanceDragged = 0.f;
	bMarkSelectedOnMouseDown = false;

	ScrubDragOperation.Reset();
	KeyAndMarkDragOperation.Reset();

	bHideScrubHandle = false;

	ActiveDragTarget.Reset();
	HoverTarget.Reset();
	LastCommittedScrubTime.Reset();

	ResetPendingToolActivation();

	Timeline.GetKeySelection().ResetHoveredKeysAndSelectionPreview();
}

void FToolableTimeSliderController::EndAnyInProgressTransactionalDrag()
{
	// Finalize a range contents drag inside the "Set Mark" transaction before it is ended.
	// This issues the final ValueSet OnSectionMoved and FixRowIndices that tracks (e.g. camera cuts)
	// rely on for their end-of-drag cleanup. A net-zero drag can still have moved sections out and
	// back, and FinalizeDrag does nothing when no section ever moved.
	if (KeyAndMarkDragOperation.IsValid())
	{
		KeyAndMarkDragOperation->FinalizeDrag(Timeline.AsShared());
	}

	FSequencerTimeSliderController::EndAnyInProgressTransactionalDrag();

	// The clear below hides an in progress scrub from ResetInput, so close it first
	EndAnyInProgressScrub();

	// Unlike the base, always clear the drag state. The toolable callers fully reset input after
	// this and must not treat an interrupted non-transactional drag as a click.
	MouseDragType = DRAG_NONE;
	bMouseDownInRegion = false;
}

void FToolableTimeSliderController::EndAnyInProgressScrub()
{
	// A scrub can be open under either signal alone: base class paths clear MouseDragType without
	// ending the scrub, and base-started scrubs never set ScrubDragOperation. Reset the operation
	// so a second call cannot fire the end delegate again.
	if (MouseDragType == DRAG_SCRUBBING_TIME || ScrubDragOperation.IsSet())
	{
		TimeSliderArgs.OnEndScrubberMovement.ExecuteIfBound();
	}

	ScrubDragOperation.Reset();
}

bool FToolableTimeSliderController::HasAbandonableDrag() const
{
	// A pending tool holds only its pre-activation press, which must not activate it from a later move
	return FSequencerTimeSliderController::HasAbandonableDrag() || PendingTool.IsValid();
}

void FToolableTimeSliderController::CleanupAbandonedDrag()
{
	// Scrubbing stays excluded, matching the base
	if (!HasAbandonableDrag())
	{
		return;
	}

	// A pending tool's press abandons like the undo path does, before the reset below destroys the tool
	if (PendingTool.IsValid())
	{
		PendingTool->AbandonDrag();
	}

	// Mirror the release path so the contents drag finalizes inside the transaction and the drag
	// state, including any pending tool, does not outlive it
	EndAnyInProgressTransactionalDrag();
	ResetInput();
}

FFrameTime FToolableTimeSliderController::ComputeMouseFrameTime(const FMouseInputData& InMouseInput, const bool bInCheckSnapping) const
{
	if (ScrubDragOperation.IsSet())
	{
		const double LocalX = ScrubDragOperation->GetVirtualLocalPosition().X;
		const double MouseValue = InMouseInput.RangeToScreen.LocalXToInput(LocalX);

		if (bInCheckSnapping)
		{
			if (const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer())
			{
				const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
				if (SequencerSettings && SequencerSettings->GetForceWholeFrames())
				{
					const FFrameNumber SnappedFrameNumber = (MouseValue * GetDisplayRate()).FloorToFrame();
					const FQualifiedFrameTime RoundedPlayFrame(SnappedFrameNumber, GetDisplayRate());
					return RoundedPlayFrame.ConvertTo(GetTickResolution());
				}
			}
		}

		return MouseValue * GetTickResolution();
	}

	return ComputeFrameTimeFromMouse(InMouseInput.Geometry
		, InMouseInput.PointerEvent.GetScreenSpacePosition()
		, InMouseInput.RangeToScreen
		, bInCheckSnapping);
}

bool FToolableTimeSliderController::TryCloseActiveToolRequest()
{
	bool bToolWasDeactivated = false;

	if (ActiveTool.IsValid() && ActiveTool->IsCloseRequested())
	{
		DeactivateTool();

		bToolWasDeactivated = true;
	}

	return bToolWasDeactivated;
}

FToolableTimeSliderController::FResolvedDragTarget FToolableTimeSliderController::ResolveDragTarget(const FMouseInputData& InMouseInput
	, const bool bInFromTimeSlider, const bool bUseMouseDownPosition) const
{
	FResolvedDragTarget Result;

	const FVector2D ScreenPosition = (bUseMouseDownPosition && MouseDownPosition.IsSet())
		? MouseDownPosition.GetValue() : InMouseInput.PointerEvent.GetScreenSpacePosition();
	const float MousePixel = InMouseInput.Geometry.AbsoluteToLocal(ScreenPosition).X;
	const bool bHitScrubber = GetHitTestScrubPixelMetrics(InMouseInput.RangeToScreen).HandleRangePx.Contains(MousePixel);

	// 1) Active Tool
	if (ActiveTool.IsValid())
	{
		Result.bToolHasPriorityHit = ActiveTool->WantsPriorityOverControllerHit(InMouseInput);

		// The tool paints over the keys, the marks and the range handles, so its own hit
		// boxes take those pixels too. Only the scrub handle is resolved after the tool.
		Result.bToolBlocksContent = ActiveTool->WantsPriorityOverContent(InMouseInput);

		// The playhead draws over the tool's hit boxes, so it keeps its pixels
		if (Result.bToolBlocksContent && bHitScrubber)
		{
			Result.HitType = EResolvedMouseHit::Scrubber;
			return Result;
		}

		if ((Result.bToolHasPriorityHit && ActiveTool->HasHoverHit())
			|| Result.bToolBlocksContent)
		{
			Result.HitType = EResolvedMouseHit::Tool;
			return Result;
		}
	}

	// 2) Keys. Tested before the range handles and marks. Key hits are Y-gated to the base timeline
	// (not the mark range band), and a key rendered at a range-handle pixel should be grabbable there.
	GetKeysUnderMouse(InMouseInput, ScreenPosition, Result.HoveredKeys);
	if (Result.HoveredKeys.Num() > 0)
	{
		Result.HitType = EResolvedMouseHit::Key;
		return Result;
	}

	// The middle button never starts a range handle drag, so the handles do not take its press and the
	// marks below resolve it instead. Move events carry no effecting button, so the pressed set covers a
	// held middle drag.
	const bool bMiddleButtonPress = InMouseInput.PointerEvent.GetEffectingButton() == EKeys::MiddleMouseButton
		|| InMouseInput.PointerEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);

	const FFrameRate TickResolution = GetTickResolution();

	// 3) Selection Range. Unless the middle button is down the handles keep their frame, so a mark or a
	// mark range edge on that frame yields to them, including both edges of a mark range while Sync
	// Selection Range To Mark Range is on. The base time slider orders its drag resolution the same way.
	const TRange<double> SelectionRange = TimeSliderArgs.SelectionRange.Get() / TickResolution;
	if (!bMiddleButtonPress && !bHitScrubber && !SelectionRange.IsEmpty())
	{
		if (HitTestRangeEnd(InMouseInput.RangeToScreen, SelectionRange, MousePixel))
		{
			Result.HitType = EResolvedMouseHit::SelectionEnd;
			return Result;
		}

		if (HitTestRangeStart(InMouseInput.RangeToScreen, SelectionRange, MousePixel))
		{
			Result.HitType = EResolvedMouseHit::SelectionStart;
			return Result;
		}
	}

	// 4) Playback Range
	const TRange<double> PlaybackRange = TimeSliderArgs.PlaybackRange.Get() / TickResolution;
	if (!bMiddleButtonPress && !bHitScrubber && !TimeSliderArgs.IsPlaybackRangeLocked.Get())
	{
		if (HitTestRangeEnd(InMouseInput.RangeToScreen, PlaybackRange, MousePixel))
		{
			Result.HitType = EResolvedMouseHit::PlaybackEnd;
			return Result;
		}

		if (HitTestRangeStart(InMouseInput.RangeToScreen, PlaybackRange, MousePixel))
		{
			Result.HitType = EResolvedMouseHit::PlaybackStart;
			return Result;
		}
	}

	// Resolved after the single mark lines and the mark range edges below, which are thin targets a wide
	// mark range body would otherwise swallow. A mark range's own line or label is recorded here only
	// when no body was hit, so it stays the last resort it has always been.
	int32 MarkRangeBodyIndex = INDEX_NONE;
	int32 MarkLineOrLabelIndex = INDEX_NONE;
	bool bMarkLineOrLabelIsRange = false;

	// 5) Marks and mark range edges. The keys, the scrub handle and the range handles above keep priority
	// over these, and so does the active tool when it claims priority or blocks content. A tool that only
	// has a hover hit is resolved after the marks, below.
	if (!bHitScrubber && !TimeSliderArgs.AreMarkedFramesLocked.Get())
	{
		const float MarkedFrameLayerHeight = GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCountThisFrame());
		const float MajorTickDrawSize = static_cast<float>(GetMajorTickDrawSize());
		const float TickLabelAreaStartY = FMath::Max(0.f, InMouseInput.Geometry.GetLocalSize().Y - MajorTickDrawSize);

		const FMarkedFrameHitTestContext MarkedFrameContext(*this);

		// A single mark draws on top of a range body and of a range's edges, so it wins the hover and the
		// grab over both. Range hits (line or label) resolve as the body on hover so ranges still
		// highlight. On mouse-down the body is only taken on a miss.
		int32 HitTestMarkIndex = INDEX_NONE;
		const bool bHitTestMarkHit = HitTestMark(InMouseInput.Geometry
			, InMouseInput.RangeToScreen
			, MousePixel
			, bInFromTimeSlider
			, MarkedFrameContext
			, &HitTestMarkIndex
			, nullptr
			, bInFromTimeSlider ? TOptional<float>(InMouseInput.LocalPosition.Y) : TOptional<float>());

		const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MarkedFrameContext.MarkedFrames;
		const bool bHitSingleMark = bHitTestMarkHit
			&& MarkedFrames.IsValidIndex(HitTestMarkIndex)
			&& !MarkedFrames[HitTestMarkIndex].IsRange();
		if (bHitSingleMark)
		{
			Result.MarkIndex = HitTestMarkIndex;
			Result.HitType = EResolvedMouseHit::Mark;
			return Result;
		}

		const bool bCanHitMarkedFrameRangeEdges = bInFromTimeSlider
			&& (InMouseInput.LocalPosition.Y <= MarkedFrameLayerHeight || InMouseInput.LocalPosition.Y >= TickLabelAreaStartY);
		if (bCanHitMarkedFrameRangeEdges)
		{
			bool bIsStartEdge = false;
			if (HitTestMarkedFrameRangeEitherEdge(InMouseInput.Geometry, InMouseInput.RangeToScreen, InMouseInput.LocalPosition.X, MarkedFrameContext, &Result.MarkIndex, &bIsStartEdge, /*bInIncludeTimelineArea=*/true, InMouseInput.LocalPosition.Y))
			{
				Result.HitType = EResolvedMouseHit::Mark;
				Result.bIsRangeStartEdge = bIsStartEdge;
				Result.bIsRangeEndEdge = !bIsStartEdge;
				return Result;
			}
		}

		// A mouse-down on a range's own line or label grabs the range whole, before its body
		if (bHitTestMarkHit && bUseMouseDownPosition && MarkedFrames.IsValidIndex(HitTestMarkIndex))
		{
			Result.MarkIndex = HitTestMarkIndex;
			Result.HitType = EResolvedMouseHit::Mark;
			return Result;
		}

		if (bInFromTimeSlider)
		{
			HitTestMarkedFrameRange(InMouseInput.Geometry, InMouseInput.RangeToScreen, InMouseInput.LocalPosition, MarkedFrameContext, &MarkRangeBodyIndex);
		}

		if (MarkRangeBodyIndex == INDEX_NONE && bHitTestMarkHit)
		{
			MarkLineOrLabelIndex = HitTestMarkIndex;
			bMarkLineOrLabelIsRange = MarkedFrames.IsValidIndex(HitTestMarkIndex) && MarkedFrames[HitTestMarkIndex].IsRange();
		}
	}

	// 6) Mark range bodies, and a mark range's own line or label when the cursor is off its body
	if (MarkRangeBodyIndex != INDEX_NONE)
	{
		Result.MarkIndex = MarkRangeBodyIndex;
		Result.HitType = EResolvedMouseHit::Mark;
		Result.bIsRangeBody = true;
		return Result;
	}

	if (MarkLineOrLabelIndex != INDEX_NONE)
	{
		// Carry the range flag so the hover gate treats the hit like the body it belongs to instead of a
		// single-frame mark
		Result.MarkIndex = MarkLineOrLabelIndex;
		Result.HitType = EResolvedMouseHit::Mark;
		Result.bIsRangeBody = bMarkLineOrLabelIsRange;
		return Result;
	}

	if (ActiveTool.IsValid() && ActiveTool->HasHoverHit())
	{
		Result.HitType = EResolvedMouseHit::Tool;
		return Result;
	}

	GetKeysAtPixelX(InMouseInput, MousePixel, Result.HoveredKeys);
	if (Result.HoveredKeys.Num() > 0)
	{
		Result.HitType = EResolvedMouseHit::Key;
		Result.bHoveredKeysFromPixelFallback = true;
		return Result;
	}

	if (bHitScrubber)
	{
		Result.HitType = EResolvedMouseHit::Scrubber;
		return Result;
	}

	return Result;
}

void FToolableTimeSliderController::ReinitializeKeyRenderer(const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakViewModels)
{
	TSet<FWeakViewModelPtr> ViewModels;
	ViewModels.Reserve(InWeakViewModels.Num());

	TMap<uint32, uint32> GroupIDsByModelID;
	GroupIDsByModelID.Reserve(InWeakViewModels.Num());

	// Simple view draws multiple full view rows with one key renderer. Preserve full view partial key
	// semantics by evaluating each channel against its category row, or the channel row if uncategorized.
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InWeakViewModels)
	{
		if (const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin())
		{
			const TViewModelPtr<FCategoryModel> CategoryModel = ChannelModel->FindAncestorOfType<FCategoryModel>();
			const uint32 FullViewPartialKeyGroupID = CategoryModel.IsValid()
				? CategoryModel->GetModelID() : ChannelModel->GetModelID();

			ViewModels.Add(ChannelModel.AsModel());
			GroupIDsByModelID.Add(ChannelModel->GetModelID(), FullViewPartialKeyGroupID);
		}
	}

	KeyRenderer.InitializeGrouped(ViewModels, MoveTemp(GroupIDsByModelID));

	InvalidateKeyRendererCache();
}

void FToolableTimeSliderController::GetKeysUnderMouse(const FMouseInputData& InMouseInput
	, const FVector2D& InMousePosition, TSet<FSequencerSelectedKey>& OutKeys) const
{
	if (!KeyRendererCache.IsSet())
	{
		return;
	}

	const UToolableTimelineSettings& TimelineSettings = Timeline.GetTimelineSettings();

	// Keys render in the base-timeline area below the marked frame band (the KeyRenderer draws into
	// BaseGeometry). Map the cursor into that base area, so the key hover zone lines up with where keys
	// are drawn instead of sitting up in the band.
	const FGeometry BaseGeometry = GetBaseTimelineGeometry(InMouseInput.Geometry);
	const FVector2D LocalMousePosition = BaseGeometry.AbsoluteToLocal(InMousePosition);
	const float LocalHeight = BaseGeometry.GetLocalSize().Y;
	const float LocalMouseY = LocalMousePosition.Y;

	float KeyTop = 0.f;
	float KeyBottom = LocalHeight;

	switch (TimelineSettings.Settings.KeyDrawStyle)
	{
	case EKeyRendererStyleConfig::Line:
		switch (TimelineSettings.Settings.LabelVerticalAlignment)
		{
		case VAlign_Fill:
			KeyTop = 0.f;
			break;
		case VAlign_Center:
			KeyTop = (LocalHeight - KeyRendererCache->KeySizePx.Y) * .5f;
			break;
		default:
		case VAlign_Top:
			KeyTop = LocalHeight - KeyRendererCache->KeySizePx.Y;
			break;
		case VAlign_Bottom:
			KeyTop = 0.f;
			break;
		}
		KeyBottom = KeyTop + KeyRendererCache->KeySizePx.Y;
		break;

	case EKeyRendererStyleConfig::FrameBlock:
		{
			static constexpr float BlockPadding = 1.f;

			switch (TimelineSettings.Settings.LabelVerticalAlignment)
			{
			default:
			case VAlign_Fill:
			case VAlign_Center:
				KeyTop = BlockPadding;
				break;
			case VAlign_Top:
				KeyTop = GetMajorTickDrawSize() + BlockPadding;
				break;
			case VAlign_Bottom:
				KeyTop = BlockPadding;
				break;
			}

			KeyBottom = KeyTop + KeyRendererCache->KeySizePx.Y;
			break;
		}

	default:
	case EKeyRendererStyleConfig::Circle:
	case EKeyRendererStyleConfig::Diamond:
		{
			float KeyCenterY = LocalHeight * .5f;

			switch (TimelineSettings.Settings.LabelVerticalAlignment)
			{
			default:
			case VAlign_Fill:
			case VAlign_Center:
				break;
			case VAlign_Top:
				KeyCenterY += GetMajorTickDrawSize() * .5f;
				break;
			case VAlign_Bottom:
				KeyCenterY -= GetMajorTickDrawSize() * .5f;
				break;
			}

			const float HalfKeyHeight = KeyRendererCache->KeySizePx.Y * .5f;
			KeyTop = KeyCenterY - HalfKeyHeight;
			KeyBottom = KeyCenterY + HalfKeyHeight;
			break;
		}
	}

	if (LocalMouseY >= KeyTop && LocalMouseY <= KeyBottom)
	{
		GetKeysAtPixelX(InMouseInput, LocalMousePosition.X, OutKeys);
	}
}

void FToolableTimeSliderController::GetKeysAtPixelX(const FMouseInputData& InMouseInput
	, const float InLocalMousePixelX, TSet<FSequencerSelectedKey>& OutKeys) const
{
	const FFrameRate TickResolution = GetTickResolution();

	TArray<FKeyRenderer::FKeysForModel> Results;
	const bool bLeftAlignHit = Timeline.GetTimelineSettings().Settings.KeyDrawStyle == EKeyRendererStyleConfig::FrameBlock;

	// Convert pixel to frame using RangeToScreen instead of RelativeTimeToPixel
	const double MouseSeconds = InMouseInput.RangeToScreen.LocalXToInput(InLocalMousePixelX);
	const FFrameTime MouseFrame = MouseSeconds * TickResolution;

	KeyRenderer.HitTestKeys(MouseFrame, Results, bLeftAlignHit);

	OutKeys = Utils::KeyRendererResultToSelectedKeys(Results);
}

TRange<FFrameNumber> FToolableTimeSliderController::GetPlayheadScrubRange() const
{
	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return TRange<FFrameNumber>::Empty();
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return TRange<FFrameNumber>::Empty();
	}

	return SequencerSettings->GetPlayheadScrubbingRange(Sequencer);
}

bool FToolableTimeSliderController::ShouldUseVirtualScrubCoordinates(const FMouseInputData& InMouseInput
	, const TRange<FFrameNumber>& InScrubRange) const
{
	if (!Timeline.GetTimelineSettings().Settings.bUseVirtualScrub)
	{
		return false;
	}

	if (!FToolableTimelineBaseTool::IsValidToolRange(InScrubRange))
	{
		return true;
	}

	const FFrameRate TickResolution = GetTickResolution();
	const TRange<double> ViewRange = GetViewRange();

	const double ViewStartSeconds = ViewRange.GetLowerBoundValue();
	const double ViewEndSeconds = ViewRange.GetUpperBoundValue();

	const double RangeMinSeconds = InScrubRange.GetLowerBoundValue() / TickResolution;
	const double RangeMaxSeconds = InScrubRange.GetUpperBoundValue() / TickResolution;

	const bool bLeftBoundOffscreen = RangeMinSeconds < ViewStartSeconds;
	const bool bRightBoundOffscreen = RangeMaxSeconds > ViewEndSeconds;

	const float CursorDeltaX = InMouseInput.PointerEvent.GetCursorDelta().X;
	if (FMath::IsNearlyZero(CursorDeltaX))
	{
		return false;
	}

	const FVector2D LocalMousePosition =
		InMouseInput.Geometry.AbsoluteToLocal(InMouseInput.PointerEvent.GetScreenSpacePosition());

	const float LocalWidth = InMouseInput.Geometry.GetLocalSize().X;

	// Small pixel tolerance so the mouse does not need to land on the exact edge
	static constexpr float EdgeTolerancePx = 2.f;

	const bool bAtLeftEdge = LocalMousePosition.X <= EdgeTolerancePx;
	const bool bAtRightEdge = LocalMousePosition.X >= (LocalWidth - EdgeTolerancePx);

	if (CursorDeltaX > 0.f)
	{
		// Dragging right: only allow virtual scrub once the real cursor is at the
		// right edge and the scrub range still extends offscreen to the right
		return bRightBoundOffscreen && bAtRightEdge;
	}

	// Dragging left: only allow virtual scrub once the real cursor is at the
	// left edge and the scrub range still extends offscreen to the left
	return bLeftBoundOffscreen && bAtLeftEdge;
}

FFrameTime FToolableTimeSliderController::ResolveAndUpdateScrubTime(const FMouseInputData& InMouseInput)
{
	const TRange<FFrameNumber> ScrubRange = GetPlayheadScrubRange();

	if (const TOptional<FFrameTime> SelectedKeyTime = GetFirstSelectedHoveredKeyTime(Timeline))
	{
		FFrameTime ScrubTime = SelectedKeyTime.GetValue();

		if (FToolableTimelineBaseTool::IsValidToolRange(ScrubRange))
		{
			ScrubTime = FMath::Clamp(ScrubTime, FFrameTime(ScrubRange.GetLowerBoundValue()), FFrameTime(ScrubRange.GetUpperBoundValue()));
		}

		return ScrubTime;
	}

	FFrameTime ScrubTime;

	const bool bUseVirtualScrub = ShouldUseVirtualScrubCoordinates(InMouseInput, ScrubRange);
	if (bUseVirtualScrub)
	{
		LastMousePosition = ScrubDragOperation->GetLastScreenSpacePosition();

		const double PanSeconds = ScrubDragOperation->ComputePanSecondsFromVirtualPointerOverflow()
			* Timeline.GetTimelineSettings().Settings.VirtualScrubSpeed;
		if (!FMath::IsNearlyZero(PanSeconds))
		{
			double NewViewMin = ScrubDragOperation->GetInitialViewRange().GetLowerBoundValue() + PanSeconds;
			double NewViewMax = ScrubDragOperation->GetInitialViewRange().GetUpperBoundValue() + PanSeconds;

			ClampViewRange(NewViewMin, NewViewMax);
			SetViewRange(NewViewMin, NewViewMax, EViewRangeInterpolation::Immediate);
		}

		ScrubTime = ScrubDragOperation->ComputeDraggedTickTime(GetTickResolution(), GetDisplayRate(), /*bInSnapEnabled=*/false);
	}
	else
	{
		LastMousePosition = InMouseInput.PointerEvent.GetScreenSpacePosition();

		ScrubTime = ComputeMouseFrameTime(InMouseInput, /*bInCheckSnapping=*/false);
	}

	if (FToolableTimelineBaseTool::IsValidToolRange(ScrubRange))
	{
		ScrubTime = FMath::Clamp(ScrubTime, FFrameTime(ScrubRange.GetLowerBoundValue()), FFrameTime(ScrubRange.GetUpperBoundValue()));
	}

	return ScrubTime;
}

TOptional<FFrameTime> FToolableTimeSliderController::GetFirstSelectedHoveredKeyTime(const FToolableTimeline& InTimeline)
{
	const FToolableTimelineKeySelection& KeySelection = InTimeline.GetKeySelection();

	const TSet<FSequencerSelectedKey>& HoveredKeys = KeySelection.GetHoveredKeys();
	if (HoveredKeys.IsEmpty())
	{
		return TOptional<FFrameTime>();
	}

	const FSequencerSelectedKey& FirstHoveredKey = *HoveredKeys.CreateConstIterator();
	const TSet<FSequencerSelectedKey> SelectedKeys = KeySelection.GetSelectedKeys();

	if (!SelectedKeys.Contains(FirstHoveredKey))
	{
		return TOptional<FFrameTime>();
	}

	const TViewModelPtr<FChannelModel> ChannelModel = FirstHoveredKey.WeakChannel.Pin();
	if (!ChannelModel.IsValid())
	{
		return TOptional<FFrameTime>();
	}

	const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
	if (!KeyArea.IsValid())
	{
		return TOptional<FFrameTime>();
	}

	TArray<FKeyHandle> KeyHandles;
	KeyHandles.Add(FirstHoveredKey.KeyHandle);

	TArray<FFrameNumber> KeyTimes;
	KeyTimes.SetNumUninitialized(1);
	KeyArea->GetKeyTimes(KeyHandles, KeyTimes);

	return FFrameTime(KeyTimes[0]);
}

TSharedPtr<IToolableTimelineToolFactory> FToolableTimeSliderController::FindToolFactoryToActivate(const FMouseInputData& InMouseInput
	, const bool bInIsDoubleClick)
{
	if (ActiveTool.IsValid())
	{
		return nullptr;
	}

	const bool bMouseHitKeyFrame = ActiveDragTarget.IsSet() && ActiveDragTarget->IsKey();

	TSharedPtr<IToolableTimelineToolFactory> FoundFactory;
	float FoundPriority = 0.f;

	for (const TSharedRef<IToolableTimelineToolFactory>& Factory : Timeline.ToolFactories)
	{
		const bool bWantsToActivate = bInIsDoubleClick
			? Factory->WantsToActivateOnDoubleClick(InMouseInput, bMouseHitKeyFrame)
			: Factory->WantsToActivate(InMouseInput, bMouseHitKeyFrame);
		if (!bWantsToActivate)
		{
			continue;
		}

		const float Priority = Factory->GetPriority();
		if (!FoundFactory.IsValid() || Priority < FoundPriority)
		{
			FoundFactory = Factory;
			FoundPriority = Priority;
		}
	}

	return FoundFactory;
}

bool FToolableTimeSliderController::HasActiveToolKeySelection() const
{
	return ActiveTool.IsValid()
		&& ActiveTool->HasValidToolRange()
		&& ActiveTool->GetToolRangeKeys().Num() > 0;
}

bool FToolableTimeSliderController::ShouldBeginPendingToolActivation(const FPointerEvent& InPointerEvent) const
{
	if (ActiveTool.IsValid()
		|| !PendingToolFactory.IsValid()
		|| !PendingTool.IsValid()
		|| !MouseDownPosition.IsSet()
		|| !InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
	{
		return false;
	}

	return FSlateApplication::Get().HasTraveledFarEnoughToTriggerDrag(InPointerEvent, MouseDownPosition.GetValue());
}

void FToolableTimeSliderController::ResetPendingToolActivation()
{
	PendingToolFactory.Reset();
	PendingTool.Reset();
}

void FToolableTimeSliderController::ResetControllerDragTargetForToolOwnership()
{
	ActiveDragTarget.Reset();
}

void FToolableTimeSliderController::UpdateScrubHoveredKeys()
{
	if (ActiveTool.IsValid() && HasActiveToolKeySelection())
	{
		return;
	}

	const TSet<FSequencerSelectedKey> ScrubRangeKeys = Timeline.GetScrubRangeKeys();
	Timeline.GetKeySelection().SetHoveredKeys(ScrubRangeKeys);
}

bool FToolableTimeSliderController::HandleScrubReleaseKeySelection(const FMouseInputData& InMouseInput)
{
	TSet<FSequencerSelectedKey> KeysUnderMouse;
	GetKeysUnderMouse(InMouseInput, InMouseInput.PointerEvent.GetScreenSpacePosition(), KeysUnderMouse);
	if (KeysUnderMouse.IsEmpty())
	{
		return false;
	}

	const bool bShiftDown = InMouseInput.PointerEvent.IsShiftDown();
	const bool bControlDown = InMouseInput.PointerEvent.IsControlDown();
	const bool bShiftOrControlDown = bShiftDown || bControlDown;
	if (bShiftOrControlDown && InMouseInput.PointerEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		FToolableTimelineKeySelection& KeySelection = Timeline.GetKeySelection();
		const TSet<FSequencerSelectedKey> SelectedKeys = KeySelection.GetSelectedKeys();
		const TSet<FSequencerSelectedKey> SelectedKeysUnderMouse = KeysUnderMouse.Intersect(SelectedKeys);

		if (bShiftDown)
		{
			if (!SelectedKeysUnderMouse.IsEmpty())
			{
				TSet<FSequencerSelectedKey> NewSelectedKeys = SelectedKeys;

				for (const FSequencerSelectedKey& Key : SelectedKeysUnderMouse)
				{
					NewSelectedKeys.Remove(Key);
				}

				KeySelection.SetSelectedKeys(NewSelectedKeys, /*bInSync=*/true);
			}
			else
			{
				KeySelection.SelectKeys(KeysUnderMouse, /*bInAddToSelection=*/true);
			}

			return true;
		}

		if (bControlDown)
		{
			if (SelectedKeysUnderMouse.IsEmpty())
			{
				KeySelection.SelectKeys(KeysUnderMouse, /*bInAddToSelection=*/true);
			}

			return true;
		}
	}

	// Plain click over a key should scrub to it and not change selection
	if (const TOptional<FFrameTime> FirstKeyTime = Utils::GetFirstKeyTime(KeysUnderMouse))
	{
		if (Timeline.GetTimelineSettings().Settings.bSelectScrubFrameKeys)
		{
			Timeline.KeySelection.SetSelectedKeys(KeysUnderMouse, /*bInSync=*/true);
		}

		const bool bEvaluate = InMouseInput.PointerEvent.GetEffectingButton() != EKeys::MiddleMouseButton;
		CommitScrubPosition(FirstKeyTime.GetValue(), /*bIsScrubbing=*/false, /*bEvaluate=*/bEvaluate);

		return true;
	}

	return false;
}

void FToolableTimeSliderController::InvalidateKeyRendererCache()
{
	KeyRendererInvalidationFlags |= EViewDependentCacheFlags::DataChanged;
}

void FToolableTimeSliderController::InvalidateKeyRendererKeyData()
{
	KeyRendererInvalidationFlags |= EViewDependentCacheFlags::KeyDataChanged;
}

void FToolableTimeSliderController::InvalidateKeyRendererKeyState()
{
	KeyRendererInvalidationFlags |= EViewDependentCacheFlags::KeyStateChanged;
}

} // namespace UE::Sequencer::ToolableTimeline

#undef LOCTEXT_NAMESPACE
