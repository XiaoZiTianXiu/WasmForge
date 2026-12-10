// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Layout/Geometry.h"
#include "Input/Events.h"
#include "Math/Range.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "SequencerToolMenuContext.generated.h"

class FSequencerTimeSliderController;
class ISequencer;
class SSequencerPlayRateCombo;

UCLASS(MinimalAPI)
class USequencerToolMenuContext : public UObject
{
	GENERATED_BODY()
public:
	TWeakPtr<ISequencer> WeakSequencer;
};

UCLASS(MinimalAPI)
class USequencerClockSourceMenuContext : public USequencerToolMenuContext
{
	GENERATED_BODY()
public:
	TWeakPtr<SSequencerPlayRateCombo> WeakSequencerCombo;
};

UCLASS(MinimalAPI)
class USequencerTimeSliderControllerMenuContext : public UObject
{
	GENERATED_BODY()
	
public:

	// The time slider controller associated with this context
	TWeakPtr<FSequencerTimeSliderController> WeakTimeSliderController;

	FGeometry Geometry;

	FPointerEvent PointerEvent;

	FFrameNumber FrameNumber;

	/** Optionally returns the active tool's frame range for the add-from-tool-range menu entry */
	TFunction<TOptional<TRange<FFrameNumber>>()> GetToolRange;

	/** True when the mouse position is in the time slider band rather than the track area */
	bool bFromTimeSlider = true;
};
