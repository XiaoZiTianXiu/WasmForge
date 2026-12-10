// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRCreativeEditorModule.h"
#include "Modules/ModuleManager.h"


DEFINE_LOG_CATEGORY(LogXRCreativeEditor);


class FXRCreativeEditorModule : public IModuleInterface
{
private:
	virtual void StartupModule() override
	{
	}

	virtual void ShutdownModule() override
	{
	}
};


IMPLEMENT_MODULE(FXRCreativeEditorModule, XRCreativeEditor);
