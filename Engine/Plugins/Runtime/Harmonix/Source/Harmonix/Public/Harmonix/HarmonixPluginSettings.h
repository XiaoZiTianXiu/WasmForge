// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "HarmonixPluginSettings.generated.h"

#define UE_API HARMONIX_API

UCLASS(MinimalAPI, config = Engine, defaultconfig, Meta = (DisplayName = "Harmonix"))
class UHarmonixPluginSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

public:

#if WITH_EDITOR
	//~ UDeveloperSettings interface
	UE_API virtual FText GetSectionText() const override;
#endif

	UE_API UHarmonixPluginSettings();
};

#undef UE_API
