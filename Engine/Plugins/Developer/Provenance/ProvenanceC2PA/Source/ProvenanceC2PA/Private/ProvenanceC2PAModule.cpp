// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProvenanceC2PAModule.h"

#include "HAL/PlatformProcess.h"
#include "IAssetProvenanceModule.h"
#include "IProvenanceC2PAModule.h"
#include "Interfaces/IPluginManager.h"
#include "LogProvenanceC2PA.h"
#include "Misc/Attribute.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Provenance/ProvenanceStandardC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Settings/ProvenanceSettings.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Provenance/Signing/StandardSigningSetupC2PA.h"
#include "Settings/ProvenanceSettingsPerUserC2PA.h"
#include "UObject/UObjectGlobals.h"

namespace UE::ProvenanceC2PA
{
namespace ModuleDetail
{
#if WITH_C2PA
static FString GetLibraryPath()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ProvenanceC2PA"));
	if (!Plugin)
	{
		return FString();
	}

	return FPaths::Combine(Plugin->GetBaseDir(), TEXT(C2PA_DLL_RELATIVE_PATH));
}
#endif
}

void FProvenanceC2PAModule::StartupModule()
{
#if WITH_C2PA
	const FString LibraryPath = ModuleDetail::GetLibraryPath();
	if (LibraryPath.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Error, "Could not locate the ProvenanceC2PA plugin directory; content credentials are unavailable.");
		return;
	}

	LibraryHandle = FPlatformProcess::GetDllHandle(*LibraryPath);
	if (!LibraryHandle)
	{
		UE_LOGF(LogProvenanceC2PA, Error, "Failed to load '%ls'; content credentials are unavailable.", *LibraryPath);
		return;
	}

	ProvenanceStandard = MakeShared<FProvenanceStandardC2PA>(
		TAttribute<FSigningSettingsC2PA>::CreateLambda([] { return GetDefault<UProvenanceSettingsPerUserC2PA>()->SigningSettings; }),
		TAttribute<FEngineIdentitySettings>::CreateLambda([] { return GetDefault<UProvenanceSettings>()->EngineIdentity; }),
		TAttribute<FProvenanceThumbnailSettings>::CreateLambda([] { return GetDefault<UProvenanceSettings>()->Thumbnails; }),
		TAttribute<AssetProvenance::FSensitiveDataSettings>::CreateLambda([] { return GetDefault<UProvenanceSettings>()->SensitiveData; })
		);
	const AssetProvenance::FProvenanceStandardRegistration Registration{
		.Standard = ProvenanceStandard.ToSharedRef(),
		.SigningSetup = MakeShared<FStandardSigningSetupC2PA>()
	};
	AssetProvenance::IAssetProvenanceModule::Get().RegisterProvenanceStandard(StandardIdentifier, Registration);
#endif
}

void FProvenanceC2PAModule::ShutdownModule()
{
	// StartupModule registers the standard only once the library loads, so there is nothing to unregister if it did not.
	if (ProvenanceStandard)
	{
		if (AssetProvenance::IAssetProvenanceModule* AssetProvenanceModule = AssetProvenance::IAssetProvenanceModule::GetPtr())
		{
			AssetProvenanceModule->UnregisterProvenanceStandard(StandardIdentifier);
		}
		ProvenanceStandard.Reset();
	}

	if (LibraryHandle)
	{
		FPlatformProcess::FreeDllHandle(LibraryHandle);
		LibraryHandle = nullptr;
	}
}

IMPLEMENT_MODULE(FProvenanceC2PAModule, ProvenanceC2PA);
}
