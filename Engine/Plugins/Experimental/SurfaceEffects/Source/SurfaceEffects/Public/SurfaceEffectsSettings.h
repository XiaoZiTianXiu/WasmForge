// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Engine/DeveloperSettings.h"

#include "SurfaceEffectsSettings.generated.h"

UCLASS(MinimalAPI, config=Engine, defaultconfig, meta=(DisplayName="Surface Effects"))
class USurfaceEffectsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/**
	 * Data table for storing surface effect rules @see FSurfaceEffectTableRow
	 */
	UPROPERTY(config, EditAnywhere, Category = GameplayTags, meta = (AllowedClasses = "/Script/Engine.DataTable", RowType = "/Script/SurfaceEffects.SurfaceEffectTableRow"))
	FSoftObjectPath SurfaceEffectsDataTable;
};
