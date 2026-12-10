// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithMVRTranslatorModule.h"
#include "DatasmithMVRImportOptions.h" // IWYU pragma: keep
#include "DatasmithMVRNativeTranslator.h"


#define LOCTEXT_NAMESPACE "DatasmithMVRTranslatorModule"

void FDatasmithMVRTranslatorModule::StartupModule()
{
	FModuleManager::Get().LoadModule(TEXT("DatasmithTranslator"));

	// Override the default native translator (the translator for .udatasmith files) and register the translator implemented in this module
	SetDatasmithMVRNativeTanslatorEnabled(true);
}

void FDatasmithMVRTranslatorModule::ShutdownModule()
{
	Datasmith::UnregisterTranslator<FDatasmithMVRNativeTranslator>();
}

void FDatasmithMVRTranslatorModule::SetDatasmithMVRNativeTanslatorEnabled(bool bEnabled)
{
	if (bEnabled)
	{
		Datasmith::UnregisterTranslator<FDatasmithNativeTranslator>();
		Datasmith::RegisterTranslator<FDatasmithMVRNativeTranslator>();
	}
	else
	{
		Datasmith::UnregisterTranslator<FDatasmithMVRNativeTranslator>();
		Datasmith::RegisterTranslator<FDatasmithNativeTranslator>();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FDatasmithMVRTranslatorModule, DatasmithMVRTranslator)
