// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DatasmithNativeTranslatorModule.h"

#include "DatasmithNativeTranslator.h"
#include "DatasmithTranslator.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDatasmithNativeTranslatorModule, DatasmithNativeTranslator);

void FDatasmithNativeTranslatorModule::StartupModule()
{
	Datasmith::RegisterTranslator<FDatasmithNativeTranslator>();
}

void FDatasmithNativeTranslatorModule::ShutdownModule()
{
	Datasmith::UnregisterTranslator<FDatasmithNativeTranslator>();
}
