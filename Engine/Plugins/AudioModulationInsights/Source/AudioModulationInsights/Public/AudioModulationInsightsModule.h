// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"
#include "Views/AudioModulationDashboardViewFactory.h"

#define UE_API AUDIOMODULATIONINSIGHTS_API

class FAudioModulationInsightsModule : public IModuleInterface
{
public:
	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;

private:
	TSharedPtr<AudioModulationInsights::FAudioModulationDashboardViewFactory> AudioModulationDashboardViewFactory;
};

#undef UE_API
