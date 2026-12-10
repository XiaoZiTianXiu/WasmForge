// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "ScribbleEdGraphCommands.h"
#include "ScribbleEdGraphPanelNodeFactory.h"

class FScribbleEditorModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override
	{
		ScribbleEdGraphPanelNodeFactory = MakeShareable(new FScribbleEdGraphPanelNodeFactory());
		FEdGraphUtilities::RegisterVisualNodeFactory(ScribbleEdGraphPanelNodeFactory);
		FScribbleEdGraphCommands::Register();
	}
	
	virtual void ShutdownModule() override
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(ScribbleEdGraphPanelNodeFactory);
		FScribbleEdGraphCommands::Unregister();
	}

private:
	TSharedPtr<FScribbleEdGraphPanelNodeFactory> ScribbleEdGraphPanelNodeFactory;
};

IMPLEMENT_MODULE(FScribbleEditorModule, ScribbleEditor)
