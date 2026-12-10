// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

namespace UE::Doodle
{

void FSlateModule::StartupModule()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME);
	check(Plugin.IsValid());
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/Doodle"), FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
}

void FSlateModule::ShutdownModule()
{
}

} // UE::Doodle

IMPLEMENT_MODULE(UE::Doodle::FSlateModule, DoodleSlate);
