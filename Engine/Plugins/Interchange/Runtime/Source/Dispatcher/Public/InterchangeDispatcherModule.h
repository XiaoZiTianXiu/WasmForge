// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"

#define INTERCHANGEDISPATCHER_MODULE_NAME TEXT("InterchangeDispatcher")

/**
 * This module allows out-of-process Interchange translators in case a third-party SDK is not thread-safe.
 */
class FInterchangeDispatcherModule : public IModuleInterface
{
public:
	static FInterchangeDispatcherModule& Get();
	static bool IsAvailable();

private:
	virtual void StartupModule() override;
};
