// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LightMixerEditorSettings.generated.h"

UCLASS(MinimalAPI, config = ObjectMixer)
class ULightMixerEditorSettings : public UObject
{
	GENERATED_BODY()
public:
	
	ULightMixerEditorSettings(const FObjectInitializer& ObjectInitializer)
	{}

	/**
	 * If true, the Object Mixer menu item will be disabled and removed.
	 * This is useful if you only want to use Light Mixer and to avoid cluttering the menus.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Light Mixer", meta = (ConfigRestartRequired = true))
	bool bHideObjectMixerMenuItem = false;
};
