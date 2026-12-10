// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleManager.h"	

#define MS_MODULE_NAME TEXT("Bridge")


class IBridgeModule : public IModuleInterface
{
public:
	static inline IBridgeModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IBridgeModule>(MS_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(MS_MODULE_NAME);
	}
};
