// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"


class FVirtualScoutingOpenXRExtension;


class VIRTUALSCOUTINGOPENXR_API FVirtualScoutingOpenXRModule : public IModuleInterface
{
public:
	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static FVirtualScoutingOpenXRModule& Get()
	{
		static const FName ModuleName = "VirtualScoutingOpenXR";
		return FModuleManager::LoadModuleChecked<FVirtualScoutingOpenXRModule>(ModuleName);
	};

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	const TSharedPtr<FVirtualScoutingOpenXRExtension>& GetOpenXRExt() { return OpenXRExt; }

private:
	TSharedPtr<FVirtualScoutingOpenXRExtension> OpenXRExt;
};
