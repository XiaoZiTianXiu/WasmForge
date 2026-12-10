// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineScrubDragOperation.h"
#include "ToolableTimeline/MouseInputData.h"

namespace UE::Sequencer::ToolableTimeline
{

FToolableTimelineScrubDragOperation::FToolableTimelineScrubDragOperation(const FMouseInputData& InMouseInput
	, const TRange<double>& InViewRange)
	: FToolableTimelineDragOperation(InMouseInput, InViewRange)
{
}

void FToolableTimelineScrubDragOperation::UpdateDrag(const FMouseInputData& InMouseInput)
{
	FToolableTimelineDragOperation::UpdateDrag(InMouseInput);
}

void FToolableTimelineScrubDragOperation::ResetDrag()
{
}

} // UE::Sequencer::ToolableTimeline
