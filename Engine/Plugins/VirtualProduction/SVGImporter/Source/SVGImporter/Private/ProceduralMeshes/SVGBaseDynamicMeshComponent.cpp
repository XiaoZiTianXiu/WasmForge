// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProceduralMeshes/SVGBaseDynamicMeshComponent.h"
#include "SVGEngineSubsystem.h"

USVGBaseDynamicMeshComponent::USVGBaseDynamicMeshComponent()
{
	bMeshHasBeenUpdated = false;
}

void USVGBaseDynamicMeshComponent::OnRegister()
{
	Super::OnRegister();

	if (bMeshHasBeenUpdated)
	{
		if (AActor* Owner = GetOwner())
		{
			USVGEngineSubsystem::OnSVGShapesUpdated().ExecuteIfBound(Owner);
		}

		bMeshHasBeenUpdated = false;
	}
}

void USVGBaseDynamicMeshComponent::MarkSVGMeshUpdated()
{
	bMeshHasBeenUpdated = true;
}
