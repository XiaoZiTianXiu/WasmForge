// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

namespace DisasterRecoveryUtil
{
	/** Returns the container name for the settings. */
	static inline FName GetSettingsContainerName() { return "Project"; }

	/** Returns the category name for the settings. */
	static inline FName GetSettingsCategoryName() { return "Plugins"; }

	/** Returns the section name for the settings. */
	static inline FName GetSettingsSectionName() { return "Disaster Recovery"; }
}
