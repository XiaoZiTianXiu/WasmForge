// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportInteractions/SKMModelingToolsGeometryDoubleClickSelection.h"

#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "Selection/GeometrySelectionManager.h"
#include "ViewportInteractions/ViewportInteractionsBehaviorSource.h"

TOptional<FInputCapturePriority> USkeletalMeshModelingToolsGeometryDoubleClickBehavior::GetCapturePriority(
	UE::Editor::ViewportInteractions::EInputStage Stage,
	const FInputDeviceState& InputState) const
{
	if (InputState.Mouse.Left.bDoubleClicked)
	{
		return FInputCapturePriority(FInputCapturePriority::DEFAULT_GIZMO_PRIORITY - 1);
	}
	return TOptional<FInputCapturePriority>();
}


USkeletalMeshModelingToolsGeometryDoubleClickSelection::USkeletalMeshModelingToolsGeometryDoubleClickSelection()
{
	InteractionName = TEXT("Skeletal Mesh Modeling Tools Geometry Double Click Selection");
	Groups = { UE::Editor::ViewportInteractions::ViewportClick };
}

void USkeletalMeshModelingToolsGeometryDoubleClickSelection::BuildBehaviors()
{
	using namespace UE::Editor::ViewportInteractions;

	USkeletalMeshModelingToolsGeometryDoubleClickBehavior* ClickBehavior =
		NewObject<USkeletalMeshModelingToolsGeometryDoubleClickBehavior>();
	ClickBehavior->Initialize(this);
	ClickBehavior->SetAllowsCaptureStealing(true);
	ClickBehavior->SetBindings({
		FButtonBinding(EKeys::LeftMouseButton).TriggersStart(true),
		FButtonBinding(EKeys::LeftControl).Required(false),
		FButtonBinding(EKeys::LeftShift).Required(false)
	});

	RegisterInputBehavior(ClickBehavior);
	ClickBehaviorWeak = ClickBehavior;
}

void USkeletalMeshModelingToolsGeometryDoubleClickSelection::OnClickUp(const FInputDeviceRay& InClickPos)
{
	if (UViewportInteractionsBehaviorSource* const ViewportInteractionBehaviorSource = GetViewportInteractionsBehaviorSource())
	{
		ViewportInteractionBehaviorSource->ClearMouseCursorOverride();
	}

	if (!SelectionManager.IsValid())
	{
		return;
	}

	// Same gestures as UDynamicMeshElementSelectionMechanic, which handles element selection inside tools
	using namespace UE::Geometry;
	FGeometrySelectionUpdateConfig IslandConfig;
	IslandConfig.ChangeType = EGeometrySelectionChangeType::Replace;
	if (IsCtrlDown())
	{
		IslandConfig.ChangeType = EGeometrySelectionChangeType::Remove;
	}
	else if (IsShiftDown())
	{
		// The first click of the double-click selected the last clicked element
		FGeometrySelectionUpdateResult LoopResult;
		SelectionManager->UpdateSelectionViaLoop(LoopResult);
		if (LoopResult.bSelectionModified)
		{
			return;
		}
		IslandConfig.ChangeType = EGeometrySelectionChangeType::Add;
	}

	FGeometrySelectionUpdateResult IslandResult;
	SelectionManager->UpdateSelectionViaIslandRaycast(InClickPos, IslandConfig, IslandResult);
}

void USkeletalMeshModelingToolsGeometryDoubleClickSelection::BindSelectionManager(UGeometrySelectionManager* InSelectionManager)
{
	SelectionManager = InSelectionManager;
}
