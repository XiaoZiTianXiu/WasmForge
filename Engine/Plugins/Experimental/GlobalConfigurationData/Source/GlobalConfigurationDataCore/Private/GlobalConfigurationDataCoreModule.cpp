// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#include "GlobalConfigurationDataInternal.h"
#include "Logging/LogMacros.h"
#include "Routers/GlobalConfigurationConfigRouter.h"
#include "Routers/GlobalConfigurationConsoleCommandRouter.h"

DEFINE_LOG_CATEGORY(LogGlobalConfigurationData);

class FGlobalConfigurationDataCoreModule : public IModuleInterface
{
public:
	FGlobalConfigurationDataCoreModule()
	: LowPriorityConfigRouter(TEXT("GlobalConfigurationData"), TEXT("ConfigLow"), INT32_MIN)
	, HighPriorityConfigRouter(TEXT("GlobalConfigurationDataHotfix"), TEXT("ConfigHigh"), INT32_MAX-1) // Console command still wins since it's for debugging
	{
	}
	
private:
	// Just existing is enough for these
	FGlobalConfigurationConfigRouter LowPriorityConfigRouter;
	FGlobalConfigurationConfigRouter HighPriorityConfigRouter;

#if !UE_BUILD_SHIPPING
	FGlobalConfigurationConsoleCommandRouter ConsoleCommandRouter;
#endif
};

IMPLEMENT_MODULE(FGlobalConfigurationDataCoreModule, GlobalConfigurationDataCore);
