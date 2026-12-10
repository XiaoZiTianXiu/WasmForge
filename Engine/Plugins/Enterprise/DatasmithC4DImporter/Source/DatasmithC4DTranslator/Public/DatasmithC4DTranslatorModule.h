// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#define C4DTRANSLATOR_MODULE_NAME TEXT("DatasmithC4DTranslator")

class IDatasmithC4DTranslatorModule : public IModuleInterface
{

public:
	static inline IDatasmithC4DTranslatorModule& Get()
	{
		return FModuleManager::LoadModuleChecked< IDatasmithC4DTranslatorModule >(C4DTRANSLATOR_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(C4DTRANSLATOR_MODULE_NAME);
	}
};
