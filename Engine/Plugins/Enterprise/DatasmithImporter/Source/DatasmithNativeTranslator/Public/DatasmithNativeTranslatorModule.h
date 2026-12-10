// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define DATASMITHNATIVETRANSLATOR_MODULE_NAME TEXT("DatasmithNativeTranslator")

/**
 * Datasmith Translator for .udatasmith files.
 */
class FDatasmithNativeTranslatorModule : public IModuleInterface
{
public:

    static FDatasmithNativeTranslatorModule& Get()
    {
        return FModuleManager::LoadModuleChecked< FDatasmithNativeTranslatorModule >(DATASMITHNATIVETRANSLATOR_MODULE_NAME);
    }

    static bool IsAvailable()
    {
        return FModuleManager::Get().IsModuleLoaded(DATASMITHNATIVETRANSLATOR_MODULE_NAME);
    }

	virtual void StartupModule() override;

	virtual void ShutdownModule() override;
};
