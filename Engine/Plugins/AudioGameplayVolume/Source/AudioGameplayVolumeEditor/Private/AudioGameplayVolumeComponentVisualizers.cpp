// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioGameplayVolumeComponentVisualizers.h"

#include "AudioGameplayVolumeComponent.h"
#include "AudioGameplayVolumeProxy.h"

void FAudioGameplayVolumeComponentVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
	if (const UAudioGameplayVolumeComponent* AGVComponent = Cast<const UAudioGameplayVolumeComponent>(Component))
	{
		UAudioGameplayVolumeProxy* Proxy = AGVComponent->GetProxy();
		if (!AGVComponent->IsActive() || Proxy == nullptr)
		{
			return;
		}

		Proxy->DrawVisualization(Component, View, PDI);
	}
}
