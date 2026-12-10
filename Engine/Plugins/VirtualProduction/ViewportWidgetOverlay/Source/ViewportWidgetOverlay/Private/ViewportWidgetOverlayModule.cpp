// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportWidgetOverlayModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

namespace UE::ViewportWidgetOverlay
{
void FViewportWidgetOverlayModule::StartupModule()
{
	const FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("ViewportWidgetOverlay"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/ViewportWidgetOverlay"), PluginShaderDir);
}

void FViewportWidgetOverlayModule::ShutdownModule()
{}

IMPLEMENT_MODULE(FViewportWidgetOverlayModule, ViewportWidgetOverlay);
}
