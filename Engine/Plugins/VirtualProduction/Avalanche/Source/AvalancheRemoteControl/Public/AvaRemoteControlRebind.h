// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class ULevel;
class URemoteControlPreset;

struct FAvaRemoteControlRebind
{
	/**
	 * @brief Resolved the bindings and exposed entities, transient objects are allowed. 
	 * @param InPreset Preset to rebind. 
	 * @param InLevel Specify the level to constrain the binding resolution to. Will use the parent world if not specified. 
	 */
	AVALANCHEREMOTECONTROL_API static void RebindUnboundEntities(URemoteControlPreset* InPreset, const ULevel* InLevel = nullptr);

	/**
	 * Ensure all the Remote Control Fields have a properly resolved FieldPathInfo.
	 * This must be called after RebindUnboundEntities.
	 */
	AVALANCHEREMOTECONTROL_API static void ResolveAllFieldPathInfos(URemoteControlPreset* InPreset);
};
