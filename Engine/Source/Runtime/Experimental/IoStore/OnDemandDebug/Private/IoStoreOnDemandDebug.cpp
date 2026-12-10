// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreOnDemandHudPanel.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"

namespace UE::IoStore
{

class FIoStoreOnDemandDebugModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOGF(LogIoStoreOnDemand, Log, "Initializing 'IoStoreOnDemandDebug'");
		HudPanel = MakeUnique<FIoStoreOnDemandHudPanel>();
	}

	virtual void ShutdownModule() override
	{
		HudPanel.Reset();
	}

private:
	TUniquePtr<FIoStoreOnDemandHudPanel> HudPanel;
};

} // namespace UE::IoStore

IMPLEMENT_MODULE(UE::IoStore::FIoStoreOnDemandDebugModule, IoStoreOnDemandDebug)
