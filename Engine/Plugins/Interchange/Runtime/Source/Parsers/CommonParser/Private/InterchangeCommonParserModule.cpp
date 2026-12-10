// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "InterchangeCommonParserModule.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"



FInterchangeCommonParserModule& FInterchangeCommonParserModule::Get()
{
	return FModuleManager::LoadModuleChecked< FInterchangeCommonParserModule >(INTERCHANGECOMMONPARSER_MODULE_NAME);
}

bool FInterchangeCommonParserModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded(INTERCHANGECOMMONPARSER_MODULE_NAME);
}

void FInterchangeCommonParserModule::StartupModule()
{
}

IMPLEMENT_MODULE(FInterchangeCommonParserModule, InterchangeCommonParser);
