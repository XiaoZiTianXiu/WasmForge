// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Modules/ModuleManager.h"

/**
* The public interface of the DatasmithImporter module
*/
class FEditorScriptingUtilitiesModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
	}

	virtual void ShutdownModule() override
	{
	}
};


IMPLEMENT_MODULE(FEditorScriptingUtilitiesModule, EditorScriptingUtilities)
