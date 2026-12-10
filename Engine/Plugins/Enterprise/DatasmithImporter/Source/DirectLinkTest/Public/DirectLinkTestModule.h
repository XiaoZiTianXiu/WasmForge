// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define DIRECTLINKTEST_MODULE_NAME TEXT("DirectLinkTest")

/**
 * TODO: Module description
 */
class FDirectLinkTestModule : public IModuleInterface
{
public:
	static inline FDirectLinkTestModule& Get()
	{
		return FModuleManager::LoadModuleChecked<FDirectLinkTestModule>(DIRECTLINKTEST_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(DIRECTLINKTEST_MODULE_NAME);
	}
};
