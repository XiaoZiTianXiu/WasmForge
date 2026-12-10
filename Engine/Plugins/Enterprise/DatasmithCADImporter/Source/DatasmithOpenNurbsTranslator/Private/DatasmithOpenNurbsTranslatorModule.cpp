// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithOpenNurbsTranslatorModule.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "DatasmithOpenNurbsTranslator.h"

IMPLEMENT_MODULE(FDatasmithOpenNurbsTranslatorModule, DatasmithOpenNurbsTranslator);

void FDatasmithOpenNurbsTranslatorModule::StartupModule()
{
	// Create temporary directory which will be used by CoreTech to store tessellation data
	TempDir = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("OpenNurbsImportTemp"));
	IFileManager::Get().MakeDirectory(*TempDir);

	Datasmith::RegisterTranslator<FDatasmithOpenNurbsTranslator>();
}

void FDatasmithOpenNurbsTranslatorModule::ShutdownModule()
{
	Datasmith::UnregisterTranslator<FDatasmithOpenNurbsTranslator>();
}

FString FDatasmithOpenNurbsTranslatorModule::GetTempDir() const
{
	return TempDir;
}
