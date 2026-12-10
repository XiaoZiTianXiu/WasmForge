// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FMetaHumanFootageIngestModule
	: public IModuleInterface
{
public:

	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	class FCaptureManager* CaptureManager = nullptr;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
};
