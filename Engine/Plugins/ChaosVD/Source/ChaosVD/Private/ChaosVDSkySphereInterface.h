// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "ChaosVDSkySphereInterface.generated.h"

class ADirectionalLight;

UINTERFACE()
class UChaosVDSkySphereInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Simple interface to allow update the light source in the BP SkySphere from C++
 */
class IChaosVDSkySphereInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, CallInEditor)
	void SetDirectionalLightSource(ADirectionalLight* NewLightSource);

	UFUNCTION(BlueprintNativeEvent, CallInEditor)
	void Refresh();
};
