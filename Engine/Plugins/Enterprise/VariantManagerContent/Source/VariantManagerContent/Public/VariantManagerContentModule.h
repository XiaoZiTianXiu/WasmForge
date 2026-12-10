// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"		// For inline LoadModuleChecked()

#define VARIANTMANAGERCONTENTMODULE_MODULE_NAME TEXT("VariantManagerContent")


class IVariantManagerContentModule : public IModuleInterface
{
public:
	static inline IVariantManagerContentModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IVariantManagerContentModule>(VARIANTMANAGERCONTENTMODULE_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(VARIANTMANAGERCONTENTMODULE_MODULE_NAME);
	}
};

