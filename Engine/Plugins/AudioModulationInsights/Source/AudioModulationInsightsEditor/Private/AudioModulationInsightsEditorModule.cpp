// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioModulationInsightsEditorModule.h"
#include "Modules/ModuleManager.h"

namespace AudioModulationInsights::Editor
{
	void FAudioModulationInsightsEditorModule::StartupModule()
	{
	}

	void FAudioModulationInsightsEditorModule::ShutdownModule()
	{
	}
}

IMPLEMENT_MODULE(AudioModulationInsights::Editor::FAudioModulationInsightsEditorModule, AudioModulationInsightsEditor)
