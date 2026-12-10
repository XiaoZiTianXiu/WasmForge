// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SequencerCurveEditorTimeSliderController.h"

#include "CurveEditor.h"
#include "CurveEditorSettings.h"
#include "Sequencer.h"
#include "SequencerSettings.h"

FSequencerCurveEditorTimeSliderController::FSequencerCurveEditorTimeSliderController(const FTimeSliderArgs& InArgs, TWeakPtr<FSequencer> InWeakSequencer, TSharedRef<FCurveEditor> InCurveEditor)
	: FSequencerTimeSliderController(InArgs, InWeakSequencer)
{
	WeakSequencer = InWeakSequencer;
	WeakCurveEditor = InCurveEditor;
}


void FSequencerCurveEditorTimeSliderController::ClampViewRange(double& NewRangeMin, double& NewRangeMax)
{
	// Since the CurveEditor uses a different view range (potentially) we have to be careful about which one we clamp.
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const bool bLinkedTimeRange = Sequencer->GetSequencerSettings()->GetLinkCurveEditorTimeRange();
	if (bLinkedTimeRange)
	{
		return FSequencerTimeSliderController::ClampViewRange(NewRangeMin, NewRangeMax);
	}
	else
	{
		TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		if (CurveEditor.IsValid())
		{
			double InputMin, InputMax;
			CurveEditor->GetBounds().GetInputBounds(InputMin, InputMax);

			bool bNeedsClampSet = false;
			double NewClampRangeMin = InputMin;
			if (NewRangeMin < InputMin)
			{
				NewClampRangeMin = NewRangeMin;
				bNeedsClampSet = true;
			}

			double NewClampRangeMax = InputMax;
			if (NewRangeMax > InputMax)
			{
				NewClampRangeMax = NewRangeMax;
				bNeedsClampSet = true;
			}

			if (bNeedsClampSet)
			{
				CurveEditor->GetBounds().SetInputBounds(NewClampRangeMin, NewClampRangeMax);
			}

		}
	}
}

void FSequencerCurveEditorTimeSliderController::SetViewRange(double NewRangeMin, double NewRangeMax, EViewRangeInterpolation Interpolation)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const bool bLinkedTimeRange = Sequencer->GetSequencerSettings()->GetLinkCurveEditorTimeRange();
	if (bLinkedTimeRange)
	{
		return FSequencerTimeSliderController::SetViewRange(NewRangeMin, NewRangeMax, Interpolation);
	}
	else
	{
		// Clamp to a minimum size to avoid zero-sized or negative visible ranges
		double MinVisibleTimeRange = FFrameNumber(1) / GetTickResolution();
		TRange<double> ExistingViewRange = GetViewRange();

		if (NewRangeMax == ExistingViewRange.GetUpperBoundValue())
		{
			if (NewRangeMin > NewRangeMax - MinVisibleTimeRange)
			{
				NewRangeMin = NewRangeMax - MinVisibleTimeRange;
			}
		}
		else if (NewRangeMax < NewRangeMin + MinVisibleTimeRange)
		{
			NewRangeMax = NewRangeMin + MinVisibleTimeRange;
		}

		TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		if (CurveEditor.IsValid())
		{
			CurveEditor->GetBounds().SetInputBounds(NewRangeMin, NewRangeMax);
		}
	}
}

FAnimatedRange FSequencerCurveEditorTimeSliderController::GetViewRange() const
{ 
	// If they've linked the Sequencer timerange we can return the internal controller's view range, otherwise we return the bounds (which internally does the same check)
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return FAnimatedRange();
	}
	const bool bLinkedTimeRange = Sequencer->GetSequencerSettings()->GetLinkCurveEditorTimeRange();
	if (bLinkedTimeRange)
	{
		return FSequencerTimeSliderController::GetViewRange();
	}
	else
	{
		TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		if (CurveEditor.IsValid())
		{
			double InputMin, InputMax;
			CurveEditor->GetBounds().GetInputBounds(InputMin, InputMax);

			return FAnimatedRange(InputMin, InputMax);
		}
	}

	return FAnimatedRange();
}

EMarkedFrameDisplayMode FSequencerCurveEditorTimeSliderController::GetMarkedFrameDisplayMode() const
{
	const UCurveEditorSettings* const CurveEditorSettings = GetDefault<UCurveEditorSettings>();
	return CurveEditorSettings ? CurveEditorSettings->GetMarkedFrameDisplayMode() : EMarkedFrameDisplayMode::CurveEditorDefault;
}

void FSequencerCurveEditorTimeSliderController::SetMarkedFrameDisplayMode(const EMarkedFrameDisplayMode InDisplayMode)
{
	if (UCurveEditorSettings* const CurveEditorSettings = GetMutableDefault<UCurveEditorSettings>())
	{
		CurveEditorSettings->SetMarkedFrameDisplayMode(InDisplayMode);
	}
}

double FSequencerCurveEditorTimeSliderController::ComputeHeight() const
{
	// The mark row draws over the top of the tick strip, so the base needs room for both. The main timeline
	// gets that room from the outliner filter row it is sized to; this slider sizes itself.
	const double MinBaseHeight = GetMarkedFrameLayerHeight(1) + GetTickStripHeight();
	const double BaseHeight = FMath::Max(FSequencerTimeSliderController::ComputeHeight(), MinBaseHeight);
	return BaseHeight + GetMarkedFrameLayerHeight();
}
