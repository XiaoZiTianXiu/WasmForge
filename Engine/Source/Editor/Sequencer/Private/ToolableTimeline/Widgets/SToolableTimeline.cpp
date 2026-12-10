// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SToolableTimeline.h"
#include "CurveEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "ISequencerWidgetsModule.h"
#include "ITimeSlider.h"
#include "Misc/Optional.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "SSequencer.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "SToolableTimelineAreaView"

namespace UE::Sequencer::ToolableTimeline
{

void SToolableTimeline::Construct(const FArguments& InArgs, const TSharedRef<FToolableTimeline>& InTimeline)
{
	Timeline = InTimeline;

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();

	InputStack.AddHandler(&TimeSliderController.Get());

	TimeToPixel = MakeShared<FTimeToPixelSpace>(100.f, TimeSliderController->GetViewRange(), TimeSliderController->GetTickResolution());

	ISequencerWidgetsModule& SequencerWidgets = FModuleManager::Get().LoadModuleChecked<ISequencerWidgetsModule>(TEXT("SequencerWidgets"));
	const bool bMirrorLabels = Timeline->GetTimelineSettings().Settings.LabelVerticalAlignment == VAlign_Top;
	TimeSliderWidget = SequencerWidgets.CreateTimeSlider(TimeSliderController, bMirrorLabels);

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.ZOrder(0)
		[
			TimeSliderWidget.ToSharedRef()
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.ZOrder(1)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("PlainBorder")))
			.BorderBackgroundColor(FStyleColors::Error.GetSpecifiedColor().CopyWithNewOpacity(.5f))
			.Visibility(this, &SToolableTimeline::GetLockedAnimationBorderVisibility)
		]
	];
}

void SToolableTimeline::RequestRecacheChannels()
{
	bRequestRecacheChannels = true;
}

void SToolableTimeline::RequestRevalidateChannelFilters()
{
	bRequestRevalidateChannelFilters = true;
}

FVector2D SToolableTimeline::ComputeDesiredSize(float) const
{
	if (!Timeline.IsValid())
	{
		return FVector2D::ZeroVector;
	}

	const TSharedPtr<SWidget> ParentWidget = GetParentWidget();
	if (!ParentWidget.IsValid())
	{
		return FVector2D::ZeroVector;
	}

	return FVector2D(ParentWidget->GetDesiredSize().X, Timeline->GetTimeSliderController()->ComputeHeight());
}

FReply SToolableTimeline::OnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (TextInputWidget.IsValid() && InKeyEvent.GetKey() == EKeys::Escape)
	{
		CloseInput();

		return FReply::Handled();
	}

	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		// @TODO: deselect all visible selected keys?
	}

	const TSharedPtr<FUICommandList> TimelineCommands = Timeline.IsValid()
		? Timeline->GetCommandList().ToSharedPtr() : nullptr;

	if (TimelineCommands.IsValid() && TimelineCommands->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}

	// If CanDeleteSelectedKeys() returns false for the local GenericCommands.Delete binding,
	// do not fall through to Sequencer's global GenericCommands.Delete binding.
	// Deliberately unconditional, Delete must never reach the global binding even without a valid Timeline.
	if (InKeyEvent.GetKey() == EKeys::Delete)
	{
		return FReply::Handled();
	}

	if (const TSharedPtr<ISequencer> Sequencer = Timeline.IsValid() ? Timeline->GetSequencer() : nullptr)
	{
		if (const TSharedPtr<FUICommandList> CommandBindings = Sequencer->GetCommandBindings())
		{
			if (CommandBindings->ProcessCommandBindings(InKeyEvent))
			{
				return FReply::Handled();
			}
		}

		if (FCurveEditorExtension* const CurveEditorExtension = Sequencer->GetViewModel()->CastDynamic<FCurveEditorExtension>())
		{
			if (const TSharedPtr<FCurveEditor> CurveEditor = CurveEditorExtension->GetCurveEditor())
			{
				if (const TSharedPtr<FUICommandList> CurveEditorCommands = CurveEditor->GetCommands())
				{
					if (CurveEditorCommands->ProcessCommandBindings(InKeyEvent))
					{
						return FReply::Handled();
					}
				}
			}
		}
	}

	return SCompoundWidget::OnKeyDown(InGeometry, InKeyEvent);
}

void SToolableTimeline::Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(InGeometry, InCurrentTime, InDeltaTime);

	if (Timeline.IsValid())
	{
		// Defer all rebuild and revalidation work while a tool is mid-drag: the rebuild would reallocate the
		// view models the drag caches by weak pointer and abort the drag, and a revalidation result could not
		// be consumed until the drag ends anyway. The data change can come from the tool's own edits (switch-key
		// recompensation) or from scrub evaluation (e.g. Control Rig post-construction on the first evaluation
		// after editor load). Both request flags stay set so the work runs on the first Tick after the drag ends.

		// The weak-pointer caches exist from mouse down, before any drag threshold is crossed
		const bool bDeferForMouseDown = Timeline->GetToolWithMouseDownOperation().IsValid();

		if (!bDeferForMouseDown)
		{
			Timeline->RequestRevalidateChannelFiltersIfMovieSceneChanged();

			TOptional<TSet<TWeakViewModelPtr<FChannelModel>>> RefilteredChannelModels;

			if (!bRequestRecacheChannels
				&& bRequestRevalidateChannelFilters
				&& Timeline->ShouldRecacheForChannelFilters(RefilteredChannelModels))
			{
				bRequestRecacheChannels = true;
			}

			bRequestRevalidateChannelFilters = false;

			if (bRequestRecacheChannels)
			{
				// The revalidation already refiltered the stored gather, so reuse it rather than walking the tree again
				if (RefilteredChannelModels.IsSet())
				{
					Timeline->RecacheChannelModelsFromFilterResult(MoveTemp(RefilteredChannelModels.GetValue()));
				}
				else
				{
					Timeline->RecacheChannelModels();
				}

				bRequestRecacheChannels = false;
			}
		}
	}

	// Cache the size of the window and rescale the timeline if the size changes
	const FVector2D LocalSize = InGeometry.GetLocalSize();
	if (SizeLastFrame.IsSet() && LocalSize.X >= 1.0 && LocalSize.X != SizeLastFrame->X)
	{
		OnResized(SizeLastFrame.GetValue(), LocalSize);
	}
	// Keep the last usable width so re-expanding after a collapse rescales from the pre collapse width
	if (LocalSize.X >= 1.0)
	{
		SizeLastFrame = LocalSize;
	}

	// Make sure we close text input if we no longer have focus
	if (TextInputWidget.IsValid() && !TextInputWidget->HasKeyboardFocus())
	{
		CloseInput();
	}
}

int32 SToolableTimeline::OnPaint(const FPaintArgs& InArgs
	, const FGeometry& InGeometry
	, const FSlateRect& InCullingRect
	, FSlateWindowElementList& OutDrawElements
	, int32 InLayerId
	, const FWidgetStyle& InWidgetStyle
	, const bool bInParentEnabled) const
{
	if (!Timeline.IsValid())
	{
		return InLayerId;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();

	// Reassign the time <-> pixel space for this frame
	*TimeToPixel = FTimeToPixelSpace(InGeometry, TimeSliderController->GetViewRange(), TimeSliderController->GetTickResolution());

	return SCompoundWidget::OnPaint(InArgs
		, InGeometry
		, InCullingRect
		, OutDrawElements
		, InLayerId
		, InWidgetStyle
		, bInParentEnabled);
}

void SToolableTimeline::OnResized(const FVector2D& InOldSize, const FVector2D& InNewSize)
{
	if (!Timeline.IsValid())
	{
		return;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();
	TimeSliderController->RescaleViewRange(InOldSize.X, InNewSize.X);
}

double SToolableTimeline::GetScrubToFrameValue() const
{
	if (!Timeline.IsValid())
	{
		return 0.0;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();
	return TimeSliderController->GetScrubPosition().GetFrame().Value;
}

void SToolableTimeline::HandleScrubToFrameCommitted(const double InNewValue, const ETextCommit::Type InTextCommit)
{
	if (Timeline.IsValid() && InTextCommit == ETextCommit::OnEnter)
	{
		Timeline->CenterFrameOnScreen(InNewValue, true);
	}

	CloseInput();
}

double SToolableTimeline::GetScrubToFrameDelta() const
{
	if (!Timeline.IsValid())
	{
		return 0.0;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = Timeline->GetTimeSliderController();
	return TimeSliderController->GetTickResolution().AsDecimal() * TimeSliderController->GetDisplayRate().AsInterval();
}

void SToolableTimeline::CreateInputPopup(const TSharedRef<SWidget>& InWidget, const FText& InLabel)
{
	TextInputWidget = InWidget;

	TSharedRef<SWidget> OutContent = InWidget;

	if (!InLabel.IsEmptyOrWhitespace())
	{
		OutContent = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.ColorAndOpacity(FStyleColors::Foreground)
				.Text(InLabel)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.f, 0.f, 0.f, 0.f)
			[
				InWidget
			];
	}

	const TSharedRef<SWidget> PopupWindowContent = SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("Menu.Background")))
		.Padding(10.f, 6.f)
		.VAlign(VAlign_Center)
		[
			OutContent
		];

	const FVector2D LocalSize = GetCachedGeometry().GetLocalSize();
	const FVector2D LocalCenter = LocalSize * .5f;
	const FVector2D ScreenCenter = GetCachedGeometry().LocalToAbsolute(LocalCenter);

	ActiveInputMenu = FSlateApplication::Get().PushMenu(
		AsShared(),
		FWidgetPath(),
		PopupWindowContent,
		ScreenCenter,
		FPopupTransitionEffect(FPopupTransitionEffect::TypeInPopup),
		/*bFocusImmediately=*/false
	);

	FSlateApplication::Get().SetKeyboardFocus(InWidget, EFocusCause::SetDirectly);
}

EVisibility SToolableTimeline::GetLockedAnimationBorderVisibility() const
{
	if (!Timeline.IsValid())
	{
		return EVisibility::Collapsed;
	}

	const TSharedPtr<FSequencer> Sequencer = Timeline->GetSequencer();
	return Sequencer.IsValid() && Sequencer->IsReadOnly() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

void SToolableTimeline::CloseInput()
{
	if (ActiveInputMenu.IsValid())
	{
		ActiveInputMenu->Dismiss();
		ActiveInputMenu.Reset();
	}

	TextInputWidget.Reset();
}

void SToolableTimeline::DoScrubToFrameInput()
{
	if (!Timeline.IsValid())
	{
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = Timeline->GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const FText Label = LOCTEXT("ScrubToFrameLabel", "Scrub To Frame");

	const TSharedRef<SSpinBox<double>> ScrubToFrameSpinBox = SNew(SSpinBox<double>)
		.ToolTipText(Label)
		.TypeInterface(Sequencer->GetNumericTypeInterface())
		.MinDesiredWidth(40.f)
		.LinearDeltaSensitivity(25)
		.ClearKeyboardFocusOnCommit(true)
		.MinValue(TOptional<double>())
		.MaxValue(TOptional<double>())
		.Value(this, &SToolableTimeline::GetScrubToFrameValue)
		.OnValueCommitted(this, &SToolableTimeline::HandleScrubToFrameCommitted)
		.Delta(this, &SToolableTimeline::GetScrubToFrameDelta);

	CreateInputPopup(ScrubToFrameSpinBox, Label);
}

} // namespace UE::Sequencer::ToolableTimeline

#undef LOCTEXT_NAMESPACE
