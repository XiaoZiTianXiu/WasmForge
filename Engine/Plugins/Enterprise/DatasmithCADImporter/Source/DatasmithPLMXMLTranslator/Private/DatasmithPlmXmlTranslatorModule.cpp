// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithPlmXmlTranslatorModule.h"
#include "DatasmithPlmXmlTranslator.h"

#include "DatasmithTranslator.h"
#include "CoreMinimal.h"

const TCHAR* IDatasmithPlmXmlTranslatorModule::ModuleName = TEXT("DatasmithPlmXmlTranslator");

class FPlmXmlTranslatorModule : public IDatasmithPlmXmlTranslatorModule
{
public:
	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModule(TEXT("DatasmithImporter"));
		Datasmith::RegisterTranslator<FDatasmithPlmXmlTranslator>();
	}

	virtual void ShutdownModule() override
	{
		Datasmith::UnregisterTranslator<FDatasmithPlmXmlTranslator>();
	}
};

IMPLEMENT_MODULE(FPlmXmlTranslatorModule, DatasmithPLMXMLTranslator);
