// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleInterface.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMediaFrameworkUtilities, Log, All);

class IMediaProfileManager;

/**
 * Implements the MediaFrameworkUtilitiesModule module.
 */
class IMediaFrameworkUtilitiesModule : public IModuleInterface
{
public:
	virtual IMediaProfileManager& GetProfileManager() = 0;
};
