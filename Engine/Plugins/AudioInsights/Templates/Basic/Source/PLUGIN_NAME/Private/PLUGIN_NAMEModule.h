// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

#define UE_API PLUGIN_NAME_API

/**
 * Module entry point for this Audio Insights plugin.
 * StartupModule registers the dashboard view factory with Audio Insights,
 * which creates the tab in the Audio Insights dashboard.
 * ShutdownModule unregisters it on plugin teardown.
 */
class FPLUGIN_NAMEModule : public IModuleInterface
{
public:
	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;
};

#undef UE_API
