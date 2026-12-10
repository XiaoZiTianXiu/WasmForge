// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

UNREALCANVASVIEWERS_API DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasViewers, Log, All);

class FUnrealCanvasViewersModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
