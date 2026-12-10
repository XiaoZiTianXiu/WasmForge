// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveSigningSessionUtils.h"

#include "IAssetProvenanceModule.h"
#include "LogAssetProvenance.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Settings/ProvenanceSettings.h"
#include "Provenance/Settings/SensitiveDataSettingsUtils.h"
#include "Sensitivity/Data/SensitiveDataServiceRef.h"
#include "Sensitivity/Data/UnrealAssetStorageArgs.h"
#include "Sensitivity/Interface/ISensitiveDataStorageService.h"

namespace UE::AssetProvenance::SensitiveSigningSessionUtilsDetail
{
static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginStoringWithService(
	const IDataProvenance& InProvenance,
	const Sensitivity::FSensitiveDataServiceRef& InService,
	const Sensitivity::FUnrealAssetStorageArgs& InStorageArgs
	)
{
	const auto MakeWriter = [&InService, &InStorageArgs]()
	{
		return InService.Service->CreateSensitiveDataWriter(InStorageArgs);
	};
	return FSensitiveSigningSession::BeginStoring(InProvenance, InService.Identifier, MakeWriter);
}

static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginDroppingWithoutService(const IDataProvenance& InProvenance)
{
	TUniquePtr<FSensitiveSigningSession> Session = FSensitiveSigningSession::BeginDropping(InProvenance);
	if (Session->HasDroppedData())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The working manifest holds sensitive provenance data and no storage service is set up for it, so the data is left out of the signature.");
	}

	return MakeValue(MoveTemp(Session));
}

static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginRefusingWithoutService(const IDataProvenance& InProvenance)
{
	TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> Session = FSensitiveSigningSession::BeginRefusing(InProvenance);
	if (Session.HasError())
	{
		UE_LOGF(LogAssetProvenance, Error, "The working manifest holds sensitive provenance data and no storage service is set up for it, so it was not signed.");
		UE_LOGF(LogAssetProvenance, Log, "Choose a storage service in the Provenance project settings, or set them to drop sensitive data.");
	}

	return Session;
}

/** The settings name no storage service, so they decide whether sensitive data is dropped or signing is refused. */
static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginWithoutService(const IDataProvenance& InProvenance)
{
	return SensitiveDataSettingsUtils::ShouldDropUnstorableSensitiveData()
		? BeginDroppingWithoutService(InProvenance)
		: BeginRefusingWithoutService(InProvenance);
}

/** Refuses whatever the drop setting says: dropping would lose data that the missing service was meant to keep. */
static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginRefusingUnregistered(const IDataProvenance& InProvenance)
{
	TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> Session = FSensitiveSigningSession::BeginRefusing(InProvenance);
	if (Session.HasValue())
	{
		return Session;
	}

	const FString Configured = GetDefault<UProvenanceSettings>()->SensitiveData.StorageService.ToString();
	UE_LOGF(LogAssetProvenance, Error,
		"The working manifest holds sensitive provenance data, and the storage service '%ls' named in the Provenance settings is not registered, so it was not signed.",
		*Configured
		);
	UE_LOGF(LogAssetProvenance, Log, "Enable the plugin that provides '%ls', or choose another storage service in the Provenance settings.",
		*Configured
		);
	return MakeError(ESensitiveSigningError::ServiceNotRegistered);
}

static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginWithoutUsableService(
	const IDataProvenance& InProvenance, Sensitivity::ESensitiveDataServiceLookupError InError
	)
{
	using Sensitivity::ESensitiveDataServiceLookupError;

	static_assert(static_cast<int32>(ESensitiveDataServiceLookupError::Count) == 2, "ESensitiveDataServiceLookupError gained a value.");
	switch (InError)
	{
	case ESensitiveDataServiceLookupError::NotConfigured:
		return BeginWithoutService(InProvenance);
	case ESensitiveDataServiceLookupError::NotRegistered:
		return BeginRefusingUnregistered(InProvenance);
	default:
		checkNoEntry();
		return BeginRefusingUnregistered(InProvenance);
	}
}
}

namespace UE::AssetProvenance::SensitiveSigningSessionUtils
{
TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginWithProjectSettings(
	const IDataProvenance& InProvenance, const Sensitivity::FUnrealAssetStorageArgs& InStorageArgs
	)
{
	using namespace Sensitivity;
	using namespace SensitiveSigningSessionUtilsDetail;

	const TValueOrError<FSensitiveDataServiceRef, ESensitiveDataServiceLookupError> Service =
		IAssetProvenanceModule::Get().GetConfiguredSensitiveDataService();
	if (Service.HasError())
	{
		return BeginWithoutUsableService(InProvenance, Service.GetError());
	}

	return BeginStoringWithService(InProvenance, Service.GetValue(), InStorageArgs);
}
}
