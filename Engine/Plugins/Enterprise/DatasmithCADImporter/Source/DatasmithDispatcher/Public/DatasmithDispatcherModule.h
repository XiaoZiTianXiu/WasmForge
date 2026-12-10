// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"

#define DATASMITHDISPATCHER_MODULE_NAME TEXT("DatasmithDispatcher")

/**
 * This module exposes additional features for assets containing CoreTech data.
 */
class FDatasmithDispatcherModule : public IModuleInterface
{
public:
	static FDatasmithDispatcherModule& Get();
	static bool IsAvailable();

private:
	virtual void StartupModule() override;
};
