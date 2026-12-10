// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AlembicImporterModule.h"
#include "AlembicLibraryModule.h"

class FAlembicImporterModule : public IAlembicImporterModuleInterface
{
	virtual void StartupModule() override
	{
		FModuleManager::LoadModuleChecked< IAlembicLibraryModule >("AlembicLibrary");
	}
};

IMPLEMENT_MODULE(FAlembicImporterModule, AlembicImporter);