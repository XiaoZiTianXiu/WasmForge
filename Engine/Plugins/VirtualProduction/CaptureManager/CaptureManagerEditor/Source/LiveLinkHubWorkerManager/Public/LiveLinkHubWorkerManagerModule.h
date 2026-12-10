// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

#include "LiveLinkHubWorkerManager.h"

#define UE_API LIVELINKHUBWORKERMANAGER_API

class FLiveLinkHubWorkerManagerModule : public IModuleInterface
{
public:

	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;

	UE_API TSharedRef<FLiveLinkHubWorkerManager> GetManager();

private:

	UE_API void PostEngineInit();
	UE_API void EnginePreExit();

	UE_API bool CheckExportServerAvailability(float InDelay);

	TSharedPtr<FLiveLinkHubWorkerManager> Manager;
	FTSTicker::FDelegateHandle Delegate;
};

#undef UE_API
