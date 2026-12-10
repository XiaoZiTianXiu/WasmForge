// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Storage/UAssetProvenanceStorage.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Array.h"
#include "FileHelpers.h"
#include "IAssetProvenanceModule.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "LogAssetProvenance.h"
#include "Provenance/AssetUserData/ProvenanceAssetUserData.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Embed/UnrealAssetProvenanceEmbedder.h"
#include "Provenance/Errors/SignAndEmbedError.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Provenance/ProvenanceUserDataUtils.h"
#include "Provenance/Utils/ErrorCodeUtils.h"
#include "Provenance/Utils/GenerativeAIAssetTagUtils.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Templates/Casts.h"
#include "Templates/SubclassOf.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"

namespace UE::AssetProvenance::StorageDetail
{
/** @return Whether InAsset's package was written to disk. */
static bool SavePackageOf(UObject& InAsset)
{
	UPackage* const Package = InAsset.GetPackage();
	if (!Package)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' has no package, so the provenance data attached to it cannot be saved.", *InAsset.GetPathName());
		return false;
	}

	const TArray<UPackage*> PackagesToSave = { Package };
	return UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, /*bOnlyDirty*/ false);
}

/**
 * Brings the asset registry's entry for InAsset up to date with the provenance just written to it or removed from it.
 *
 * Until then the registry keeps the tags InAsset had when it was registered or last saved, the generative AI tag among
 * them, so the content browser goes on showing the asset as it was. An import is the usual case: the importer registers
 * the asset before announcing that it is done, and the announcement is what attaches provenance. Done whether or not a
 * save follows, so that a save that fails does not leave the entry behind.
 */
static void UpdateAssetRegistryTags(UObject& InAsset)
{
	// An object that is not an asset has no entry, and updating its tags would add one.
	if (!InAsset.IsAsset())
	{
		return;
	}

	// A full update, because the registry drops every tag the update does not report, and a fast one may skip some.
	IAssetRegistry::GetChecked().AssetUpdateTags(&InAsset, EAssetRegistryTagsCaller::FullUpdate);
}
}

namespace UE::AssetProvenance::UAssetProvenanceStorage
{
TValueOrError<FLoadedProvenance, FFindProvenanceError> LoadProvenanceFromAsset(UObject& InAsset)
{
	const UProvenanceAssetUserData* const UserData = ProvenanceUserDataUtils::FindProvenanceUserData(InAsset);
	if (!UserData)
	{
		return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::NoProvenance);
	}

	// Walking the registered standards rather than the stored payloads, because a payload written by a standard that is
	// no longer registered has nothing able to read it and is indistinguishable from having none at all.
	for (const FProvenanceStandardRef& Standard : IAssetProvenanceModule::Get().GetStandards())
	{
		const FProvenanceDataPayload* const Payload = UserData->ProvenanceDataByStandard.Find(Standard.Identifier);
		if (!Payload)
		{
			continue;
		}

		FMemoryReader PayloadReader(Payload->Bytes);
		TUniquePtr<IDataProvenance> Provenance = Standard.Standard->LoadProvenanceData(PayloadReader);
		if (!Provenance)
		{
			// The standard owns these bytes and could not read them, so no other standard is going to do better.
			UE_LOGF(LogAssetProvenance, Warning, "The %ls provenance data attached to '%ls' could not be read.",
				*Standard.Identifier.ToString(), *InAsset.GetPathName()
				);
			return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::GenericError);
		}

		return MakeValue(FLoadedProvenance{ Standard.Identifier, MoveTemp(Provenance) });
	}

	return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::NoProvenance);
}

void RecordAssetPath(UObject& InAsset, IDataProvenance& InProvenance)
{
	FUnrealAssetInfo AssetInfo;
	AssetInfo.AssetPath = FSoftObjectPath(&InAsset);
	InProvenance.EditWorkingManifest().UpdateUnrealAssetInfo(AssetInfo);
}

bool SaveProvenanceToAsset(
	UObject& InAsset,
	FName InStandardIdentifier,
	IDataProvenance& InProvenance,
	EProvenanceSaveFlags InFlags)
{
	IInterface_AssetUserData* const UserDataOwner = Cast<IInterface_AssetUserData>(&InAsset);
	if (!UserDataOwner)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' is a %ls, which does not support asset user data, so provenance data cannot be attached to it.",
			*InAsset.GetPathName(), *InAsset.GetClass()->GetName()
			);
		return false;
	}

	// Before serializing, because what gets attached has to be the data including this.
	RecordAssetPath(InAsset, InProvenance);

	// Serialize before touching the asset, so that a failure here leaves it as it was.
	TArray<uint8> Payload;
	FMemoryWriter PayloadWriter(Payload);
	InProvenance.Save(PayloadWriter);

	// No Modify() on either the asset or the user data, deliberately. Undoing a provenance write would revert the payload
	// while the access layer went on holding the instance that produced it, leaving the two disagreeing about the asset's
	// history with nothing to notice; and a record of what the user did is not something to take back anyway.
	UProvenanceAssetUserData& UserData = ProvenanceUserDataUtils::FindOrAddProvenanceUserData(*UserDataOwner);
	FProvenanceDataPayload& StoredPayload = UserData.ProvenanceDataByStandard.FindOrAdd(InStandardIdentifier);
	StoredPayload.Bytes = MoveTemp(Payload);
	GenerativeAIAssetTagUtils::RecordOn(StoredPayload, InProvenance);

	InAsset.MarkPackageDirty();
	StorageDetail::UpdateAssetRegistryTags(InAsset);

	return !EnumHasAnyFlags(InFlags, EProvenanceSaveFlags::SavePackage) || StorageDetail::SavePackageOf(InAsset);
}

bool RemoveProvenanceFromAsset(UObject& InAsset, EProvenanceSaveFlags InFlags)
{
	IInterface_AssetUserData* const UserDataOwner = Cast<IInterface_AssetUserData>(&InAsset);
	const UProvenanceAssetUserData* const UserData = UserDataOwner ? UserDataOwner->GetAssetUserData<UProvenanceAssetUserData>() : nullptr;
	if (!UserData)
	{
		return true;
	}

	// No Modify(), for the same reason SaveProvenanceToAsset gives.
	UserDataOwner->RemoveUserDataOfClass(UProvenanceAssetUserData::StaticClass());
	InAsset.MarkPackageDirty();
	StorageDetail::UpdateAssetRegistryTags(InAsset);

	UE_LOGF(LogAssetProvenance, Log, "Removed the provenance data attached to '%ls'.", *InAsset.GetPathName());

	return !EnumHasAnyFlags(InFlags, EProvenanceSaveFlags::SavePackage) || StorageDetail::SavePackageOf(InAsset);
}

TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> SignProvenanceIntoAsset(
	UObject& InAsset,
	FName InStandardIdentifier,
	IDataProvenance& InProvenance,
	const FSensitiveDataPolicy& InSensitiveData,
	const FSignAndEmbedCustomOptions& InOptions,
	TFunction<bool()> InBeforeCommit)
{
	// Before signing, so that the manifest about to become immutable names the asset as it is now rather than as it was
	// when it was last saved. Recording it does not itself make the asset worth signing, so an asset with nothing else
	// outstanding still comes back as NothingToSign.
	RecordAssetPath(InAsset, InProvenance);

	// Before signing too, because the save the embedder makes is what writes the asset registry tag, and it sees only a
	// placeholder payload. A standard with nothing stored on the asset yet gets it from its next write.
	UProvenanceAssetUserData* const UserData = ProvenanceUserDataUtils::FindProvenanceUserData(InAsset);
	FProvenanceDataPayload* const StoredPayload = UserData ? UserData->ProvenanceDataByStandard.Find(InStandardIdentifier) : nullptr;
	const bool bPreviouslyRecordedGenerativeAI = StoredPayload && StoredPayload->bRecordsGenerativeAI;
	if (StoredPayload)
	{
		GenerativeAIAssetTagUtils::RecordOn(*StoredPayload, InProvenance);
	}

	// Nothing is recorded about what the asset looks like. A manifest says what the tool doing the work chose to say, and
	// a thumbnail is a choice like any other - so it is IUnrealAssetEditScope::RecordThumbnail's to make, and an
	// asset signed without one shows as a blank tile rather than being filled in from here.
	FUnrealAssetProvenanceEmbedder Embedder(InAsset, InStandardIdentifier, MoveTemp(InBeforeCommit));
	const TValueOrError<FSignAndEmbedReport, FSignAndEmbedError> Signed = InProvenance.SignAndEmbedCustom(Embedder, InSensitiveData, InOptions);
	if (Signed.HasError())
	{
		// The embedder puts the previous bytes back, so the flag describing them goes back too. Looked up again because the
		// embedder may have changed the map since.
		if (FProvenanceDataPayload* const RestoredPayload = UserData ? UserData->ProvenanceDataByStandard.Find(InStandardIdentifier) : nullptr)
		{
			RestoredPayload->bRecordsGenerativeAI = bPreviouslyRecordedGenerativeAI;
		}

		// Signing only sees a refused commit as a patch that did not land, which it reports as an I/O error.
		const ESignUnrealAssetErrorCode ErrorCode = Embedder.WasCommitRefused()
			? ESignUnrealAssetErrorCode::SensitiveDataStoreFailed
			: ErrorCodeUtils::ToSignUnrealAssetErrorCode(Signed.GetError().ErrorCode);
		return MakeError<FSignUnrealAssetError>(ErrorCode);
	}

	return MakeValue(Signed.GetValue());
}
}
