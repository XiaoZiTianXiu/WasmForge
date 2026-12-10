// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimelineMenuContext.generated.h"

UCLASS(MinimalAPI)
class UToolableTimelineMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<UE::Sequencer::ToolableTimeline::FToolableTimeline> WeakTimeline;
};
