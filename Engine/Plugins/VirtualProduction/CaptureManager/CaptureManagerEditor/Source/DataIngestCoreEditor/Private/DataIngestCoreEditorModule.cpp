// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

class FDataIngestCoreEditorModule : public IModuleInterface
{
public:
	
	void StartupModule()
	{
	}

	void ShutdownModule()
	{
	}
};

IMPLEMENT_MODULE(FDataIngestCoreEditorModule, DataIngestCoreEditor)
