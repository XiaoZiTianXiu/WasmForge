// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "PropertyBindingSettings.generated.h"

UCLASS(MinimalAPI, config = Engine, defaultconfig)
class UPropertyBindingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPropertyBindingSettings();

	/**
	 * Meta-data that are not in the MetaDataToKeepWhenPromotingToParameter are removed when a property is promoted.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Property Binding")
	TArray<FName> MetaDataToKeepWhenPromotingToParameter;
};