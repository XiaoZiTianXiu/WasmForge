// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsControlComponentVisualizer.h"
#include "PhysicsControlComponent.h"

//======================================================================================================================
void FPhysicsControlComponentVisualizer::DrawVisualization(
	const UActorComponent*   Component,
	const FSceneView*        View,
	FPrimitiveDrawInterface* PDI)
{
	if (const UPhysicsControlComponent* PCC = Cast<const UPhysicsControlComponent>(Component))
	{
		PCC->DebugDraw(PDI);
	}
}
