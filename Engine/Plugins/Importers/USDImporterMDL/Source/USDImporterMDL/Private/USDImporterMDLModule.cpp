// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MDLUSDLog.h"
#include "MDLUSDShadeMaterialTranslator.h"
#include "Objects/USDSchemaTranslator.h"
#include "USDMaterialUtils.h"
#include "USDMemory.h"

#include "MDLImporterModule.h"

DEFINE_LOG_CATEGORY(LogUsdMdl);

class FUsdImporterMdlModule : public IModuleInterface
{
private:
	virtual void StartupModule() override
	{
#if USE_USD_SDK && WITH_EDITOR
#ifdef USE_MDLSDK
		if (GIsEditor)
		{
			if (IMDLImporterModule* MDLImporterModule = FModuleManager::Get().LoadModulePtr<IMDLImporterModule>(TEXT("MDLImporter")))
			{
				UsdUnreal::MaterialUtils::RegisterRenderContext(UnrealIdentifiers::MdlRenderContext);

				FUsdSchemaTranslatorRegistry& Registry = FUsdSchemaTranslatorRegistry::Get();
				TranslatorHandle = Registry.Register<FMdlUsdShadeMaterialTranslator>(TEXT("UsdShadeMaterial"));
			}
		}
#else
		UE_LOGF(LogUsdMdl, Log, "Not registering the MDL schema translator as the MDL SDK is not available");
#endif	  // USE_MDL_SDK
#endif	  // WITH_EDITOR
	}

	virtual void ShutdownModule() override
	{
		FUsdSchemaTranslatorRegistry& Registry = FUsdSchemaTranslatorRegistry::Get();
		Registry.Unregister(TranslatorHandle);
	}

private:
	FRegisteredSchemaTranslatorHandle TranslatorHandle;
};

IMPLEMENT_MODULE_USD(FUsdImporterMdlModule, USDImporterMDL);
