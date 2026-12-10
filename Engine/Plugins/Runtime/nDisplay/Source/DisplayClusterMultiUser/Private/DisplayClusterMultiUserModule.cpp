// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMultiUserModule.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "MediaAssetMultiUserManager.h"
#endif


void FDisplayClusterMultiUserModule::StartupModule()
{
	MultiUserManager = MakeUnique<FDisplayClusterMultiUserManager>();
#if WITH_EDITOR
	MediaAssetMUManager = MakeUnique<FMediaAssetMultiUserManager>();
#endif
}

void FDisplayClusterMultiUserModule::ShutdownModule()
{
	MultiUserManager.Reset();
#if WITH_EDITOR
	MediaAssetMUManager.Reset();
#endif
}

IMPLEMENT_MODULE(FDisplayClusterMultiUserModule, DisplayClusterMultiUser);
