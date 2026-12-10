// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PlatformDLC.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class GDKPLATFORMDLC_API IGDKPlatformDLCModule : public IPlatformDLCFactoryModule
{
public:
	/**
	 * Singleton-like access to the MS Gaming Runtime module instance
	 * @return Returns IGDKPlatformDLCModule singleton instance, loading the module on demand if needed
	 */
	static inline IGDKPlatformDLCModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IGDKPlatformDLCModule>("GDKPlatformDLC");
	}

	// get the platform DLC for this factory
	virtual TSharedPtr<IPlatformDLC> GetPlatformDLC() = 0;
};

