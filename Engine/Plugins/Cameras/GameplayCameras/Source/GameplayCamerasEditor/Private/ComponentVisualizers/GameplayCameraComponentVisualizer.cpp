// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComponentVisualizers/GameplayCameraComponentVisualizer.h"

#include "GameFramework/GameplayCameraComponentBase.h"

namespace UE::Cameras
{

void FGameplayCameraComponentVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
}

void FGameplayCameraComponentVisualizer::DrawVisualizationHUD(const UActorComponent* Component, const FViewport* Viewport, const FSceneView* View, FCanvas* Canvas)
{
	if (const UGameplayCameraComponentBase* GameplayCameraComponent = Cast<const UGameplayCameraComponentBase>(Component))
	{
		GameplayCameraComponent->OnDrawVisualizationHUD(Viewport, View, Canvas);
	}
}

}  // namespace UE::Cameras

