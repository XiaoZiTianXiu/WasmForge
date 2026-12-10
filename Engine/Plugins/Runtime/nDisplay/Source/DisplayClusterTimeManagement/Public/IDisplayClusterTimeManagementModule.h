// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "Modules/ModuleInterface.h"


/**
 * Public module interface
 */
class IDisplayClusterTimeManagementModule
	: public IModuleInterface
{
public:

	/** Module name */
	static constexpr const TCHAR* ModuleName = TEXT("DisplayClusterTimeManagement");

public:

	virtual ~IDisplayClusterTimeManagementModule() = default;

public:

	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static inline IDisplayClusterTimeManagementModule& Get()
	{
		return FModuleManager::GetModuleChecked<IDisplayClusterTimeManagementModule>(IDisplayClusterTimeManagementModule::ModuleName);
	}

	/**
	 * Checks to see if this module is loaded and ready.  It is only valid to call Get() if IsAvailable() returns true.
	 *
	 * @return True if the module is loaded and ready to use
	 */
	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(IDisplayClusterTimeManagementModule::ModuleName);
	}
};
