// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"

#include "EngineIdentitySettings.generated.h"

/**
 * What a manifest discloses about the engine build that recorded it.
 *
 * Separate from the settings object that holds it so that code writing a manifest can be handed the values alone,
 * without reaching for the settings object and picking up whatever else lands there later.
 */
USTRUCT()
struct FEngineIdentitySettings
{
	GENERATED_BODY()

	/**
	 * Whether the branch the engine was built from is named alongside its version and changelist.
	 *
	 * A changelist only identifies a build together with the stream it came from, so naming the branch is what makes
	 * the recorded version precise enough to tell two builds apart. Off by default because a manifest is signed and
	 * may be published, and an internal branch name is not something to disclose by accident.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Engine Identity")
	bool bIncludeBranchName = false;
};
