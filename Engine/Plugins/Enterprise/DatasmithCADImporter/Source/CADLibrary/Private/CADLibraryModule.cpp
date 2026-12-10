// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class FCADLibraryModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// #ueent_todo: startup external module (Coretech)
		// (currently in CADTranslator)
	}

	virtual void ShutdownModule() override
	{
	}
};

IMPLEMENT_MODULE(FCADLibraryModule, CADLibrary);
