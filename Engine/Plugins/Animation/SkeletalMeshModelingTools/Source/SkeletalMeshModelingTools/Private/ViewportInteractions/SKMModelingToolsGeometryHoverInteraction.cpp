// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportInteractions/SKMModelingToolsGeometryHoverInteraction.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "Selection/GeometrySelectionManager.h"


USkeletalMeshModelingToolsGeometryHoverInteraction::USkeletalMeshModelingToolsGeometryHoverInteraction()
{
	InteractionName = TEXT("Skeletal Mesh Modeling Tools Geometry Hover Interaction");
	
	HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Initialize(this);
	
	RegisterInputBehavior(HoverBehavior);
}

void USkeletalMeshModelingToolsGeometryHoverInteraction::BindSelectionManager(UGeometrySelectionManager* InSelectionManager)
{
	SelectionManager = InSelectionManager;
}

FInputRayHit USkeletalMeshModelingToolsGeometryHoverInteraction::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	if (!IsEnabled())
	{
		return {};
	}

	FInputRayHit ActiveObjectHit = FInputRayHit();
	SelectionManager->RayHitTest(PressPos, ActiveObjectHit);
	return ActiveObjectHit;
}


void USkeletalMeshModelingToolsGeometryHoverInteraction::OnBeginHover(const FInputDeviceRay& DevicePos)
{
	SelectionManager->UpdateSelectionPreviewViaRaycast(DevicePos);
}

bool USkeletalMeshModelingToolsGeometryHoverInteraction::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return SelectionManager->UpdateSelectionPreviewViaRaycast(DevicePos);
}

void USkeletalMeshModelingToolsGeometryHoverInteraction::OnEndHover()
{
	SelectionManager->ClearSelectionPreview();
}

