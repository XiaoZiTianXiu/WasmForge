// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

#include "Async/CaptureTimerManager.h"

#define UE_API CAPTUREUTILS_API

class FCaptureUtilsModule : public IModuleInterface
{
public:

	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;

	UE_API TSharedRef<UE::CaptureManager::FCaptureTimerManager> GetTimerManager();

private:

	TSharedPtr<UE::CaptureManager::FCaptureTimerManager> TimerManager;
};

#undef UE_API
