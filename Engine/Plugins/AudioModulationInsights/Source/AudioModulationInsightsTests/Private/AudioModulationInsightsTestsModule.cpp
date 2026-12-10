// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioModulationInsightsTestsModule.h"
#include "Modules/ModuleManager.h"

namespace AudioModulationInsights::Tests
{
	void FAudioModulationInsightsTestsModule::StartupModule()
	{
	}

	void FAudioModulationInsightsTestsModule::ShutdownModule()
	{
	}
}

IMPLEMENT_MODULE(AudioModulationInsights::Tests::FAudioModulationInsightsTestsModule, AudioModulationInsightsTests)
