// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkHubUnrealDeviceAux.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"


class FLiveLinkUnrealDeviceModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual ~FLiveLinkUnrealDeviceModule() = default;

	virtual void StartupModule()
	{
		FCoreDelegates::GetOnPostEngineInit().AddLambda(
			[this]()
			{
				UnrealDeviceAuxManager = MakeUnique<FLiveLinkHubUnrealDeviceAuxManager>();
			}
		);
	}

	virtual void PreUnloadCallback()
	{
		UnrealDeviceAuxManager.Reset();
	}
	//~ End IModuleInterface

private:
	TUniquePtr<FLiveLinkHubUnrealDeviceAuxManager> UnrealDeviceAuxManager;
};


IMPLEMENT_MODULE(FLiveLinkUnrealDeviceModule, LiveLinkUnrealDevice);
