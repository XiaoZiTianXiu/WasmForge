// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaInstanceSettings.generated.h"

/**
 * Settings applied when instancing a Motion Design Asset for playback.
 */
USTRUCT()
struct FAvaInstanceSettings
{
	GENERATED_BODY()

	/** Enable loading dependent levels as sub-playables. */
	UPROPERTY(config, EditAnywhere, Category = Settings)
	bool bEnableLoadSubPlayables = true;

	/**
	 * For default playable transitions (when there is no transition tree),
	 * wait for the sequences to finish before ending the transition.
	 */
	UPROPERTY(config, EditAnywhere, Category = Settings)
	bool bDefaultPlayableTransitionWaitForSequences = false;
};
