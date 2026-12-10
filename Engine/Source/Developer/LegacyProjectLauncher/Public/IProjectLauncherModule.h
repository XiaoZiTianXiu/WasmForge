// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"


/**
 * Interface for launcher UI modules.
 */
class ILegacyProjectLauncherModule
	: public IModuleInterface
{
public:

	/** Virtual destructor. */
	virtual ~ILegacyProjectLauncherModule() = default;
};
