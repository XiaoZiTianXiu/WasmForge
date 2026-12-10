// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeSliderControllerMenuContext.generated.h"

UCLASS(MinimalAPI)
class UToolableTimeSliderControllerMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<UE::Sequencer::ToolableTimeline::FToolableTimeline> WeakTimeline;

	FGeometry Geometry;

	FPointerEvent PointerEvent;

	FFrameNumber FrameNumber;
};
