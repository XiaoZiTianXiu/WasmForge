// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Color.h"

class UAmbientLightingVolumeComponent;

/** Represents a UAmbientLightingVolumeComponent to the rendering thread, created game side from the component. */
class FAmbientLightingVolumeSceneProxy
{
public:

	// Initialization constructor.
	ENGINE_API FAmbientLightingVolumeSceneProxy(const UAmbientLightingVolumeComponent* InComponent);
	ENGINE_API ~FAmbientLightingVolumeSceneProxy();

	void UpdateComponentTransform(const FTransform& Transform);

	FTransform VolumeTransform;

	uint8 VolumeShape;
	FLinearColor Tint;
	float SoftTransitionDistance;

	uint8 VolumeSortPriority;

private:
};
