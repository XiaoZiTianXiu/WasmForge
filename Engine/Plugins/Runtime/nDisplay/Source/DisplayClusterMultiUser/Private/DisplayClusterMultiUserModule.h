// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterMultiUserManager.h"

#include "Modules/ModuleInterface.h"
#include "Templates/UniquePtr.h"

class FMediaAssetMultiUserManager;

class FDisplayClusterMultiUserModule :
	public IModuleInterface
{
public:
	// Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// ~ End IModuleInterface
private:
	// Manager for multi user connections.
	TUniquePtr<FDisplayClusterMultiUserManager> MultiUserManager;

#if WITH_EDITOR
	TUniquePtr<FMediaAssetMultiUserManager> MediaAssetMUManager;
#endif
};
