// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextureGraphToolset.h"
#include "TextureGraphTools.h"

#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

void FTextureGraphToolsetModule::StartupModule()
{
	UToolsetRegistry::RegisterToolsetClass(UTextureGraphTools::StaticClass());
}

void FTextureGraphToolsetModule::ShutdownModule()
{
	UToolsetRegistry::UnregisterToolsetClass(UTextureGraphTools::StaticClass());
}

IMPLEMENT_MODULE(FTextureGraphToolsetModule, TextureGraphToolset);
DEFINE_LOG_CATEGORY(LogTextureGraphToolset);
