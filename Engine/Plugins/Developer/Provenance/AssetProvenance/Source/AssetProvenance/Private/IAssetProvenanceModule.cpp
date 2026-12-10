// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IAssetProvenanceModule.h"

#include "Provenance/Settings/ProvenanceSettings.h"
#include "Sensitivity/ISensitiveDataServiceRegistry.h"
#include "Sensitivity/Interface/ISensitiveDataStorageService.h"

namespace UE::AssetProvenance
{
TOptional<FProvenanceStandardRef> IAssetProvenanceModule::GetStandardByName(FName InIdentifier) const
{
	const TArray<FProvenanceStandardRef> Standards = GetStandards();
	const FProvenanceStandardRef* const Found = Standards.FindByPredicate([InIdentifier](const FProvenanceStandardRef& Info)
	{
		return Info.Identifier == InIdentifier;
	});

	return Found ? TOptional<FProvenanceStandardRef>(*Found) : TOptional<FProvenanceStandardRef>();
}

TValueOrError<Sensitivity::FSensitiveDataServiceRef, Sensitivity::ESensitiveDataServiceLookupError>
IAssetProvenanceModule::GetConfiguredSensitiveDataService()
{
	using namespace Sensitivity;

	const FName Configured = GetDefault<UProvenanceSettings>()->SensitiveData.StorageService;
	if (Configured.IsNone())
	{
		return MakeError(ESensitiveDataServiceLookupError::NotConfigured);
	}

	const TSharedPtr<ISensitiveDataStorageService> Service = GetSensitiveDataServiceRegistry().Find(Configured);
	if (!Service)
	{
		return MakeError(ESensitiveDataServiceLookupError::NotRegistered);
	}

	return MakeValue(FSensitiveDataServiceRef(Configured, Service.ToSharedRef()));
}
}
