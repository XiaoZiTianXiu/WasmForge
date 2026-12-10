// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Online/OnlineServicesEpicCommonModule.h"

#include "Modules/ModuleManager.h"
#include "Online/OnlineServicesEpicCommon.h"
#include "Online/OnlineServicesEpicCommonPlatformFactory.h"
#include "Online/OnlineServicesRegistry.h"

namespace UE::Online
{

void FOnlineServicesEpicCommonModule::StartupModule()
{
	FModuleManager::Get().LoadModuleChecked(TEXT("OnlineServicesInterface"));
	FModuleManager::Get().LoadModuleChecked(TEXT("EOSShared"));

	// Initialize the platform factory on startup.  This is necessary for the SDK to bind to rendering and input very early.
	FOnlineServicesEpicCommonPlatformFactory::Get();
}

void FOnlineServicesEpicCommonModule::ShutdownModule()
{
	UE::Online::FOnlineServicesEpicCommonPlatformFactory::TearDown();
}

/* UE::Online */ }

IMPLEMENT_MODULE(UE::Online::FOnlineServicesEpicCommonModule, OnlineServicesEpicCommon);
