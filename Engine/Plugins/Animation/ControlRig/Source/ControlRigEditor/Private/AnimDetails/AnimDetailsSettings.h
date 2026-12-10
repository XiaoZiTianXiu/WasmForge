// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimDetailsSettings.generated.h"

/** Settings for Anim Details */
UCLASS(config = EditorPerProjectUserSettings)
class UAnimDetailsSettings
	: public UObject
{
	GENERATED_BODY()

public:
	/** Expand transform properties in anim details */
	UPROPERTY(config, EditAnywhere, Category = "Animation Settings")
	bool bExpandTransformProperties = true;

	/** The number of fractional digits displayed in anim details */
	UPROPERTY(config, EditAnywhere, Category = "Animation Settings")
	uint8 NumFractionalDigits = 2;

	/** If true, selects a range when the left mouse button is down */
	UPROPERTY(config, EditAnywhere, Category = "Animation Settings")
	bool bLMBSelectsRange = true;

	/** If true, the sequencer simple view timeline only shows keys of the properties selected in anim details */
	UPROPERTY(config, EditAnywhere, Category = "Animation Settings")
	bool bSyncTimelineDisplay = false;
};
