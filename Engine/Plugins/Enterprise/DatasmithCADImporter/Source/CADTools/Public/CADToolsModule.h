// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"

#define CADTOOLS_MODULE_NAME TEXT("CADTools")

class CADTOOLS_API FCADToolsModule : public IModuleInterface
{
public:
	static FCADToolsModule& Get();
	static bool IsAvailable();

	static uint32 GetCacheVersion();
};
