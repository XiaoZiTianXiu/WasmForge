// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaShapeMeshComponentMaterialBridge.h"
#include "AvaShapeActor.h"
#include "Components/DynamicMeshComponent.h"

namespace UE::Ava
{

const UStruct* FShapeMeshComponentMaterialBridge::OnGetBridgedType() const
{
	return UDynamicMeshComponent::StaticClass();
}

bool FShapeMeshComponentMaterialBridge::OnIsMaterialContainerSupported(FConstDataView InMaterialContainer) const
{
	const UDynamicMeshComponent& MeshComponent = InMaterialContainer.Get<const UDynamicMeshComponent>();

	const AAvaShapeActor* ShapeActor = Cast<AAvaShapeActor>(MeshComponent.GetOuter());

	return ShapeActor && ShapeActor->GetShapeMeshComponent() == &MeshComponent;
}
} // UE::Ava
