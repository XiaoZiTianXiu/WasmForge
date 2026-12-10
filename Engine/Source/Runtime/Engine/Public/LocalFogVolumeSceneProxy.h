// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Color.h"

class ULocalFogVolumeComponent;

/** Represents a UVolumetricCloudComponent to the rendering thread, created game side from the component. */
class FLocalFogVolumeSceneProxy
{
public:

	// Initialization constructor.
	ENGINE_API FLocalFogVolumeSceneProxy(const ULocalFogVolumeComponent* InComponent);
	ENGINE_API ~FLocalFogVolumeSceneProxy();

	void UpdateComponentTransform(const FTransform& Transform);

	FTransform FogTransform;

	float RadialFogExtinction;
	float HeightFogExtinction;
	float HeightFogFalloff;
	float HeightFogOffset;
	float FogUniformScale;

	uint8 FogSortPriority;
	float FogStartDistance;

	float FogPhaseG;
	FLinearColor FogAlbedo;
	FLinearColor FogEmissive;
private:
};
