// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportPanelStyleModule.h"

#include "ViewportPanelStyle.h"
#include "Modules/ModuleManager.h"

void FViewportPanelStyleModule::StartupModule()
{
	FViewportPanelStyle::Initialize();
}

void FViewportPanelStyleModule::ShutdownModule()
{
	FViewportPanelStyle::Shutdown();
}

IMPLEMENT_MODULE(FViewportPanelStyleModule, ViewportPanelStyle)
