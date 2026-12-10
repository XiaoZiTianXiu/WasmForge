// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Volume.h"
#include "VisualLoggerFilterVolume.generated.h"

/**
 * A volume to be placed in the level while browsing visual logger output.
 */
UCLASS(MinimalAPI)
class AVisualLoggerFilterVolume : public AVolume
{
	GENERATED_BODY()
public:
	ENGINE_API AVisualLoggerFilterVolume(const FObjectInitializer& ObjectInitializer);
	
};
