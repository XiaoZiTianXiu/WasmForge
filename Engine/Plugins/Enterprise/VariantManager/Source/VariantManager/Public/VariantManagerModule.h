// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"		// For inline LoadModuleChecked()

class FVariantManager;
class ULevelVariantSets;

#define VARIANTMANAGERMODULE_MODULE_NAME TEXT("VariantManager")

class IVariantManagerModule : public IModuleInterface
{
public:
	static inline IVariantManagerModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IVariantManagerModule>(VARIANTMANAGERMODULE_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(VARIANTMANAGERMODULE_MODULE_NAME);
	}

	virtual TSharedRef<FVariantManager> CreateVariantManager(ULevelVariantSets* InLevelVariantSets) = 0;
};

