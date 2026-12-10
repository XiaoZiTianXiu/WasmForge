// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ComponentVisualizer.h"

#define UE_API PHYSICSCONTROLEDITOR_API

class FPhysicsControlComponentVisualizer : public FComponentVisualizer
{
private:
	UE_API virtual void DrawVisualization(
		const UActorComponent*   Component, 
		const FSceneView*        View, 
		FPrimitiveDrawInterface* PDI) override;
};

#undef UE_API
