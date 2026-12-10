// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#define VREDTRANSLATOR_MODULE_NAME TEXT("DatasmithVREDTranslator")

class IDatasmithVREDTranslatorModule : public IModuleInterface
{
public:
	static inline IDatasmithVREDTranslatorModule& Get()
	{
		return FModuleManager::LoadModuleChecked< IDatasmithVREDTranslatorModule >(VREDTRANSLATOR_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(VREDTRANSLATOR_MODULE_NAME);
	}
};
