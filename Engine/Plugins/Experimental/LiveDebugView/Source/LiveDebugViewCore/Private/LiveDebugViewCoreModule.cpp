// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewCheatExtension.h"
#include "LiveDebugViewLog.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogLiveDebugView);

class FLiveDebugViewCoreModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		ULiveDebugViewCheatExtension::Register();
	}

	virtual void ShutdownModule() override
	{
		ULiveDebugViewCheatExtension::Unregister();
	}
};

IMPLEMENT_MODULE(FLiveDebugViewCoreModule, LiveDebugViewCore);
