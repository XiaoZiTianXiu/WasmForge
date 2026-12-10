// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithDeltaGenTranslatorModule.h"
#include "DatasmithDeltaGenImportOptions.h" // IWYU pragma: keep
#include "DatasmithDeltaGenTranslator.h"
#include "ReferenceMaterials/DatasmithReferenceMaterialManager.h"
#include "DatasmithDeltaGenImporterMaterialSelector.h"


class FDeltaGenTranslatorModule : public IDatasmithDeltaGenTranslatorModule
{
public:
	virtual void StartupModule() override
	{
		// Make sure the DatasmithImporter module exists and has been initialized before adding FDatasmithDeltaGenTranslator's material selector
		FModuleManager::Get().LoadModule(TEXT("DatasmithTranslator"));

		FDatasmithReferenceMaterialManager::Get().RegisterSelector(TEXT("Deltagen"), MakeShared< FDatasmithDeltaGenImporterMaterialSelector >());

		Datasmith::RegisterTranslator<FDatasmithDeltaGenTranslator>();
	}

	virtual void ShutdownModule() override
	{
		Datasmith::UnregisterTranslator<FDatasmithDeltaGenTranslator>();
	}
};

IMPLEMENT_MODULE(FDeltaGenTranslatorModule, DatasmithDeltaGenTranslator);
