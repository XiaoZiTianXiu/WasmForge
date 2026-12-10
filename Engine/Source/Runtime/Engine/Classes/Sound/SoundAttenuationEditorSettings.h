// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SoundAttenuationEditorSettings.generated.h"

/**
 * Implements Editor settings for sound attenuation assets and is used when switching editor modes.
 */
UCLASS(MinimalAPI)
class USoundAttenuationEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	/** Enables adjusting reverb sends based on distance. */
	UPROPERTY()
	bool bEnableReverbSend = true;

	/** Enables/Disables AudioLink on all sources using this attenuation */
	UPROPERTY()
	bool bEnableSendToAudioLink = true;
};
