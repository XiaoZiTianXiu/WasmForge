// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeTestsModule.h"
#include "InterchangeTestsLog.h"
#include "Modules/ModuleManager.h"


#define LOCTEXT_NAMESPACE "InterchangeEditorModule"

DEFINE_LOG_CATEGORY(LogInterchangeTests);


FInterchangeTestsModule& FInterchangeTestsModule::Get()
{
	return FModuleManager::LoadModuleChecked<FInterchangeTestsModule>(INTERCHANGETESTS_MODULE_NAME);
}


bool FInterchangeTestsModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded(INTERCHANGETESTS_MODULE_NAME);
}


void FInterchangeTestsModule::StartupModule()
{
}


IMPLEMENT_MODULE(FInterchangeTestsModule, InterchangeTests);


#undef LOCTEXT_NAMESPACE

