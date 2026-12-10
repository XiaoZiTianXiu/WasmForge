// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGPythonInteropEditorModule.h"
#include "Modules/ModuleManager.h"

class FPCGPythonInteropEditorModule final : public IModuleInterface
{
public:
	//~ IModuleInterface implementation
	virtual bool SupportsDynamicReloading() override
	{
		return true;
	}
	//~ End IModuleInterface implementation
};

IMPLEMENT_MODULE(FPCGPythonInteropEditorModule, PCGPythonInteropEditor);

DEFINE_LOG_CATEGORY(LogPCGPython);