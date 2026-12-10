// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "AvaMRQEditorSettings.generated.h"

class UMoviePipelinePrimaryConfig;

UCLASS(config=EditorPerProjectUserSettings, meta=(DisplayName="Movie Render Queue"))
class UAvaMRQEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAvaMRQEditorSettings();

	UPROPERTY(Config, EditAnywhere, Category="Motion Design")
	TSoftObjectPtr<UMoviePipelinePrimaryConfig> PresetConfig;
};
