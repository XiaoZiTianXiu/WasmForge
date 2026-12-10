// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"

#define INTERCHANGEEDITOR_MODULE_NAME TEXT("InterchangeEditor")

/**
 * This module allows out-of-process Interchange translators in case a third-party SDK is not thread-safe.
 */
class FInterchangeEditorModule : public IModuleInterface
{
public:
	static FInterchangeEditorModule& Get();
	static bool IsAvailable();

private:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
