// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartitionStreamingSourceComponentVisualizer.h"

#include "Components/ActorComponent.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Templates/Casts.h"

void FWorldPartitionStreamingSourceComponentVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
	if (const UWorldPartitionStreamingSourceComponent* StreamingSourceComponent = Cast<const UWorldPartitionStreamingSourceComponent>(Component))
	{
		StreamingSourceComponent->DrawVisualization(View, PDI);
	}
}
