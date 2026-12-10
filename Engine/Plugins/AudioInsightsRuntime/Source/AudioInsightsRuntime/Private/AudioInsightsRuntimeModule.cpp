// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioInsightsRuntimeModule.h"

#include "Modules/ModuleManager.h"

namespace UE::Audio::Insights
{
	void FAudioInsightsRuntimeModule::StartupModule()
	{
	}

	void FAudioInsightsRuntimeModule::ShutdownModule()
	{
	}

} // namespace UE::Audio::Insights

IMPLEMENT_MODULE(UE::Audio::Insights::FAudioInsightsRuntimeModule, AudioInsightsRuntime)
