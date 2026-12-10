// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"


class DATASMITHMVRTRANSLATOR_API IDatasmithMVRTranslatorModule
	: public IModuleInterface
{
public:
	static IDatasmithMVRTranslatorModule& Get()
	{
		return FModuleManager::Get().GetModuleChecked<IDatasmithMVRTranslatorModule>("DatasmithMVRTranslator");
	}

	/** Enables or disables the native translator (translator for .udatasmith files) implemented in this module. When the module is started, the translator is enabled */
	virtual void SetDatasmithMVRNativeTanslatorEnabled(bool bEnabled) = 0;
};
