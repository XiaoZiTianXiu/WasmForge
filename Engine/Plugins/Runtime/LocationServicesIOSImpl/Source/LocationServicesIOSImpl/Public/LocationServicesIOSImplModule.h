// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class ULocationServicesIOSImpl;
/**
 * The public interface to this module
 */
class FLocationServicesIOSImplModule :
	public IModuleInterface
{
	//--------------------------------------------------------------------------
	// Module functionality
	//--------------------------------------------------------------------------
public:
	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static inline FLocationServicesIOSImplModule& Get()
	{
		return FModuleManager::LoadModuleChecked< FLocationServicesIOSImplModule >( "LocationServicesIOSImpl" );
	}

private:
	ULocationServicesIOSImpl* ImplInstance;
	
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

