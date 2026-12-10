// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

#include "MediaRWManager.h"

#define UE_API CAPTUREMANAGERMEDIARW_API

class FCaptureManagerMediaRWModule : public IModuleInterface
{
public:

	UE_API void StartupModule();
	UE_API void ShutdownModule();

	UE_API FMediaRWManager& Get();

private:

	TUniquePtr<FMediaRWManager> MediaRWManager;
};

#undef UE_API