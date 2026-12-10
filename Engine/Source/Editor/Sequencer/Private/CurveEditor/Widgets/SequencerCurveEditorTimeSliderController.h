// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SequencerTimeSliderController.h"

class ISequencer;
class FSequencer;

class FSequencerCurveEditorTimeSliderController : public FSequencerTimeSliderController
{
public:
	FSequencerCurveEditorTimeSliderController(const FTimeSliderArgs& InArgs, TWeakPtr<FSequencer> InWeakSequencer, TSharedRef<FCurveEditor> InCurveEditor);

	//~ Begin FSequencerTimeSliderController
	virtual void ClampViewRange(double& NewRangeMin, double& NewRangeMax) override;
	virtual void SetViewRange(double NewRangeMin, double NewRangeMax, EViewRangeInterpolation Interpolation) override;
	virtual FAnimatedRange GetViewRange() const override;
	virtual EMarkedFrameDisplayMode GetMarkedFrameDisplayMode() const override;
	virtual void SetMarkedFrameDisplayMode(const EMarkedFrameDisplayMode InDisplayMode) override;
	virtual double ComputeHeight() const override;
	//~ End FSequencerTimeSliderController

private:
	TWeakPtr<ISequencer> WeakSequencer;
	TWeakPtr<FCurveEditor> WeakCurveEditor;
};
