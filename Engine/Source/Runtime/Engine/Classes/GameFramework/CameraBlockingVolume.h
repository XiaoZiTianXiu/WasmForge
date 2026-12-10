// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Volume.h"
#include "CameraBlockingVolume.generated.h"

/**
 * A volume which blocks the Camera channel by default.
 */
UCLASS(MinimalAPI)
class ACameraBlockingVolume : public AVolume
{
	GENERATED_UCLASS_BODY()
};



