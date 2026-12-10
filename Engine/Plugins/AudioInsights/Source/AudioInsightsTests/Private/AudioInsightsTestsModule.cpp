// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioInsightsTestsModule.h"
#include "Modules/ModuleManager.h"

namespace UE::Audio::Insights::Tests
{
	void FAudioInsightsTestsModule::StartupModule()
	{
	}

	void FAudioInsightsTestsModule::ShutdownModule()
	{
	}
}

IMPLEMENT_MODULE(UE::Audio::Insights::Tests::FAudioInsightsTestsModule, AudioInsightsTests)
