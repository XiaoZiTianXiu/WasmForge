// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "DynamicWindProjectSettings.generated.h"

UCLASS(config=DynamicWind, defaultconfig, meta=(DisplayName="Dynamic Wind (Foliage)"), MinimalAPI)
class UDynamicWindProjectSettings : public UDeveloperSettings
{
	GENERATED_UCLASS_BODY()

public:	

#if WITH_EDITORONLY_DATA
	/**
	 * When true, will automatically import DynamicWindSkeletalData from USD files that contain skeletal
	 * meshes with the DynamicWindSkeletonAPI applied to their skeleton. See schema.usda in the
	 * resources of this plugin for more info.
	 * NOTE: Requires Interchange USD support, and isn't supported by the legacy importer.
	 */
	UPROPERTY(config, EditAnywhere, Category="USD Import", meta=(ConfigRequiresRestart=true))
	bool bEnableUSDImport = true;
#endif
};