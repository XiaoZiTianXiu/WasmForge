// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "IDeviceProfileServicesUIManager.h"

/**
 * Device Profile Editor module
 */
class IDeviceProfileServicesModule 
	: public IModuleInterface
{
public:

	/**
	 * Gets the profile services manager.
	 *
	 * @return The profile services manager.
	 */
	virtual IDeviceProfileServicesUIManagerRef GetProfileServicesManager( ) = 0;

public:

	/** Virtual destructor. */
	virtual ~IDeviceProfileServicesModule( ) = default;
};
