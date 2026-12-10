// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleViewRetimeToolFactory.h"
#include "SimpleView/Tools/SimpleViewRetimeTool.h"
#include "ToolableTimeline/MouseInputData.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/Tools/ToolableTimelineBaseTool.h"

namespace UE::Sequencer::SimpleView
{

const FName FSimpleViewRetimeToolFactory::StaticToolId = TEXT("RetimeRange");

FName FSimpleViewRetimeToolFactory::GetIdentifier() const
{
	return StaticToolId;
}

float FSimpleViewRetimeToolFactory::GetPriority() const
{
	return 20.f;
}

bool FSimpleViewRetimeToolFactory::WantsToActivate(const FMouseInputData& InMouseInput, const bool bInMouseHitKeyFrame) const
{
	return InMouseInput.PointerEvent.GetEffectingButton() == EKeys::LeftMouseButton
		&& InMouseInput.PointerEvent.IsShiftDown();
}

bool FSimpleViewRetimeToolFactory::WantsToActivateOnDoubleClick(const FMouseInputData& InMouseInput, const bool bInMouseHitKeyFrame) const
{
	return InMouseInput.PointerEvent.GetEffectingButton() == EKeys::LeftMouseButton;
}

TSharedRef<FToolableTimelineBaseTool> FSimpleViewRetimeToolFactory::CreateTool(FToolableTimeline& InTimeline) const
{
	return MakeShared<FSimpleViewRetimeTool>(InTimeline.AsShared());
}

} // namespace UE::Sequencer::SimpleView
