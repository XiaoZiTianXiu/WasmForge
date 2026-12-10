// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassAgentComponent.h"
#include "MassSettings.h"
#include "MassEntityConfigAsset.h"

#include "MassCharacterSettings.generated.h"

/**
 * Settings for MassCharacters
 */
UCLASS(MinimalAPI, Config = Mass, DefaultConfig, DisplayName = "Mass Characters")
class UMassCharacterSettings : public UMassModuleSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Config, Category = Default)
	TArray<TSoftObjectPtr<UMassEntityConfigAsset>> CharacterEntityConfigsToRegister;
};
