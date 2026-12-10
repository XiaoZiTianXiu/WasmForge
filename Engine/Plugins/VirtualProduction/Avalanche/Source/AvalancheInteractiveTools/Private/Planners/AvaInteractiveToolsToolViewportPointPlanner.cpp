// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Planners/AvaInteractiveToolsToolViewportPointPlanner.h"
#include "InputState.h"
#include "Tools/AvaInteractiveToolsToolBase.h"

void UAvaInteractiveToolsToolViewportPointPlanner::SetViewportPosition(const FVector2f& InViewportPosition)
{
	ViewportPosition = InViewportPosition;
}

void UAvaInteractiveToolsToolViewportPointPlanner::Setup(UAvaInteractiveToolsToolBase* InTool)
{
	Super::Setup(InTool);

	ViewportPosition = FVector2f::ZeroVector;
}

void UAvaInteractiveToolsToolViewportPointPlanner::OnTick(float InDeltaTime)
{
	Super::OnTick(InDeltaTime);

	if (Tool)
	{
		ViewportPosition = GetConstrainedMousePosition();
		SnapLocation(ViewportPosition);

		Tool->OnViewportPlannerUpdate();
	}
}

void UAvaInteractiveToolsToolViewportPointPlanner::OnClicked(const FInputDeviceRay& InClickPos)
{
	if (Tool)
	{
		ViewportPosition = GetConstrainedMousePosition();
		SnapLocation(ViewportPosition);

		Tool->OnViewportPlannerComplete();
	}
}
