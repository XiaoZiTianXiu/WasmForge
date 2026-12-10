// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterStageActorComponent.h"

#include "DisplayClusterLightCardStageActorComponent.generated.h"

/**
 * Stage Actor Component to be placed in light card actors
 */
UCLASS(MinimalAPI, ClassGroup = (DisplayCluster), meta = (DisplayName = "Light Card Stage Actor"), HideCategories=(Physics, Collision, Lighting, Navigation, Cooking, LOD, MaterialParameters, HLOD, RayTracing, TextureStreaming, Mobile))
class UDisplayClusterLightCardStageActorComponent final : public UDisplayClusterStageActorComponent
{
	GENERATED_BODY()
};