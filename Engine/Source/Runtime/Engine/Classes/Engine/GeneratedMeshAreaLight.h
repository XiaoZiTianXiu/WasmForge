// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Engine/SpotLight.h"
#include "GeneratedMeshAreaLight.generated.h"

/**
 * Implements a light that is created after a lighting build with Lightmass and handles mesh area light influence on dynamic objects.
 */
UCLASS(notplaceable, MinimalAPI)
class AGeneratedMeshAreaLight
	: public ASpotLight
{
	GENERATED_UCLASS_BODY()
};
