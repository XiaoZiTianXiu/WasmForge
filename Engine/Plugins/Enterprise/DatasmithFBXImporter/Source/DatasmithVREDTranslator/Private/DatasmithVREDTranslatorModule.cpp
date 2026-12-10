// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithVREDTranslatorModule.h"

#include "DatasmithVREDImporterMaterialSelector.h"
#include "DatasmithVREDImportOptions.h" // IWYU pragma: keep
#include "DatasmithVREDTranslator.h"
#include "ReferenceMaterials/DatasmithReferenceMaterialManager.h"


class FVREDTranslatorModule : public IDatasmithVREDTranslatorModule
{
public:
	virtual void StartupModule() override
	{
		// Make sure the DatasmithImporter module exists and has been initialized before adding FDatasmithVREDTranslator's material selector
		FModuleManager::Get().LoadModule(TEXT("DatasmithImporter"));

		FDatasmithReferenceMaterialManager::Get().RegisterSelector(TEXT("VRED"), MakeShared< FDatasmithVREDImporterMaterialSelector >());

		Datasmith::RegisterTranslator<FDatasmithVREDTranslator>();
	}

	virtual void ShutdownModule() override
	{
		Datasmith::UnregisterTranslator<FDatasmithVREDTranslator>();
	}
};

IMPLEMENT_MODULE(FVREDTranslatorModule, DatasmithVREDTranslator);
