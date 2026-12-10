// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandmassEditorModule.h"
#include "Modules/ModuleManager.h"


class FLandmassEditorModule : public ILandmassEditorModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// If a plugin's *content* directory contains Blutilities (blueprints inheriting classes from the Blutility engine module), there is no
		// guarantee that the Blutility engine module is loaded when the plugin gets loaded. The following is a workaround to enforce that the
		// required parent classes are loaded before we try to compile this plugin's content.
		FModuleManager::Get().LoadModuleChecked("Blutility");
	}

	virtual void ShutdownModule() override
	{
	}
};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FLandmassEditorModule, LandmassEditor);

