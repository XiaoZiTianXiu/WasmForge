// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FLiveLinkFaceSourceModule : public IModuleInterface
{
public:
	
	// ~IModuleInterface Interface
	
	virtual void ShutdownModule() override;
	virtual void StartupModule() override;
	
	// ~IModuleInterface Interface
};
