// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class IDatasmithPlmXmlTranslatorModule : public IModuleInterface
{
public:
	static const TCHAR* ModuleName;

	/**
	* Singleton-like access to the module
	*
	* @return Returns module singleton instance, loading it on demand if needed
	*/
	static IDatasmithPlmXmlTranslatorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IDatasmithPlmXmlTranslatorModule>(ModuleName);
	}

	/**
	* Checks to see if this module is loaded and ready. It is only valid to call Get() if IsAvailable() returns true.
	*
	* @return True if the module is loaded and ready to use
	*/
	static bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(ModuleName);
	}
};
