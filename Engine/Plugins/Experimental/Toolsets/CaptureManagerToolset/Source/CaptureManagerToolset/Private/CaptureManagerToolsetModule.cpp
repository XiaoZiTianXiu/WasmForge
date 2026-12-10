// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerInspectionTools.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

class FCaptureManagerToolsetModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		InspectionToolsetClass = UCaptureManagerInspectionTools::StaticClass();
		UToolsetRegistry::RegisterToolsetClass(InspectionToolsetClass);
	}

	virtual void ShutdownModule() override
	{
		if (UObjectInitialized())
		{
			UToolsetRegistry::UnregisterToolsetClass(InspectionToolsetClass);
		}
	}

private:

	UClass* InspectionToolsetClass = nullptr;
};

IMPLEMENT_MODULE(FCaptureManagerToolsetModule, CaptureManagerToolset);
