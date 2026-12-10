// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CADToolsModule.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FCADToolsModule"

FCADToolsModule& FCADToolsModule::Get()
{
	return FModuleManager::LoadModuleChecked< FCADToolsModule >(CADTOOLS_MODULE_NAME);
}

bool FCADToolsModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded(CADTOOLS_MODULE_NAME);
}

uint32 FCADToolsModule::GetCacheVersion()
{
	return 580;
}

IMPLEMENT_MODULE(FCADToolsModule, CADTools);

#undef LOCTEXT_NAMESPACE

