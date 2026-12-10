// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Camera/CameraActor.h"

#include "ICVFXTestLocation.generated.h"

/**
 * Actor used when running ICVFX perf tests. For every test location, the display cluster root actor will be moved to this location and perf data will be connected for a minute.
 */
UCLASS(Blueprintable, BlueprintType, Category="ICVFX", DisplayName="ICVFXTestLocation")
class ICVFXTESTING_API AICVFXTestLocation : public ACameraActor
{
public:
    GENERATED_BODY()
    
};