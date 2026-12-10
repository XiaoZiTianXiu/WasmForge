// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Interface/Asset/UnrealAssetEditScope.h"

#include "LogAssetProvenance.h"
#include "Provenance/Data/Options/EProvenanceSaveFlags.h"
#include "Provenance/Embed/UnrealAssetProvenanceEmbedder.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Sensitive/SensitiveSigningSession.h"
#include "Provenance/Sensitive/SensitiveSigningSessionUtils.h"
#include "Provenance/Settings/ProvenanceSettings.h"
#include "Provenance/Signing/SigningSetupWorkflow.h"
#include "Provenance/Storage/UAssetProvenanceStorage.h"
#include "Provenance/Thumbnail/AssetThumbnailImage.h"
#include "Provenance/Utils/ErrorCodeUtils.h"
#include "Sensitivity/Data/UnrealAssetStorageArgs.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

namespace UE::AssetProvenance::EditScopeDetail
{
/** Writes what was recorded back onto the asset, saying so plainly when it could not be. */
static void WriteBack(UObject& InAsset, IDataProvenance& InProvenance, FName InStandardIdentifier, EProvenanceSaveFlags InFlags)
{
	if (UAssetProvenanceStorage::SaveProvenanceToAsset(InAsset, InStandardIdentifier, InProvenance, InFlags))
	{
		return;
	}

	// Said plainly because it is the failure the scope exists to prevent, and because a destructor has no other way to
	// report it. The record is not gone yet - it is still on the instance everyone shares, so a later edit that saves
	// successfully carries it - but nothing will have written it if the editor closes first.
	UE_LOGF(LogAssetProvenance, Error, "What was recorded into '%ls' could not be attached to it, and is lost unless a later edit of it saves successfully. See the log above for the reason.",
		*InAsset.GetPathName());
}

/** What writing back needs to do: the package is saved only if it was asked for and a sign has not already saved it. */
static EProvenanceSaveFlags GetWriteBackSaveFlags(EProvenanceEditScopeFlags InRequestedFlags, bool bSaveWouldOverwriteSignature)
{
	const bool bSavePackage = EnumHasAnyFlags(InRequestedFlags, EProvenanceEditScopeFlags::SavePackageOnClose) && !bSaveWouldOverwriteSignature;
	return bSavePackage ? EProvenanceSaveFlags::SavePackage : EProvenanceSaveFlags::None;
}

/**
 * @return Why InAsset cannot be signed for local reasons, or unset. Sets up signing for InStandardIdentifier if needed, and
 * checks out its package, which signing needs anyway. Checks nothing when there is no sensitive data to upload.
 */
static TOptional<ESignUnrealAssetErrorCode> CheckLocalSigningPreconditions(
	UObject& InAsset, const IDataProvenance& InProvenance, FSigningSetupWorkflow& InSigningSetupWorkflow, FName InStandardIdentifier
	)
{
	if (!InProvenance.HasSensitiveInfo())
	{
		return {};
	}

	if (!InSigningSetupWorkflow.PrepareSigning(InStandardIdentifier))
	{
		return ESignUnrealAssetErrorCode::SigningNotConfigured;
	}

	const TOptional<ESignAndEmbedErrorCode> HostError = FUnrealAssetProvenanceEmbedder::PrepareHost(InAsset);
	if (HostError)
	{
		return ErrorCodeUtils::ToSignUnrealAssetErrorCode(*HostError);
	}

	return {};
}
}

namespace UE::AssetProvenance
{
FUnrealAssetEditScope::FUnrealAssetEditScope(
	TAttribute<IDataProvenance*> InProvenance,
	TAttribute<UObject*> InOwner,
	TAttribute<FString> InOwnerPath,
	FName InStandardIdentifier,
	TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow,
	EProvenanceEditScopeFlags InFlags)
	: Provenance(MoveTemp(InProvenance))
	, Owner(MoveTemp(InOwner))
	, OwnerPath(MoveTemp(InOwnerPath))
	, StandardIdentifier(InStandardIdentifier)
	, SigningSetupWorkflow(MoveTemp(InSigningSetupWorkflow))
	, Builder(TAttribute<IManifestBuilder*>::CreateLambda([this]() -> IManifestBuilder*
		{
			IDataProvenance* const ProvenancePtr = Provenance.Get();
			return ProvenancePtr ? &ProvenancePtr->EditWorkingManifest() : nullptr;
		}))
	, RequestedFlags(InFlags)
{}

FUnrealAssetEditScope::~FUnrealAssetEditScope()
{
	// A record already on the builder is the caller's own and supersedes a signature signed before it, so their save is
	// honoured. A record that only turns up in the broadcast below is closing bookkeeping, and is not worth the signature.
	const bool bSupersedesSignature = Builder.HasChanges();

	OnEditScopeClosedDelegate.Broadcast(Builder);

	if (!Builder.HasChanges())
	{
		return;
	}

	UObject* const Asset = Owner.Get();
	if (!Asset)
	{
		UE_LOGF(LogAssetProvenance, Error, "'%ls' went away while its provenance was being edited, so what was recorded into it has been lost.",
			*OwnerPath.Get());
		return;
	}

	const bool bSaveWouldOverwriteSignature = bSigningHasCausedSave && !bSupersedesSignature;
	const EProvenanceSaveFlags SaveFlags = EditScopeDetail::GetWriteBackSaveFlags(RequestedFlags, bSaveWouldOverwriteSignature);
	EditScopeDetail::WriteBack(*Asset, *Provenance.Get(), StandardIdentifier, SaveFlags);
}

TValueOrError<void, FRecordThumbnailError> FUnrealAssetEditScope::RecordThumbnail()
{
	// Before the asset is even looked at: with thumbnails off there is no answer worth reading one for, and a caller
	// that gets Disabled back has been told something different from an asset that simply has none.
	if (!GetDefault<UProvenanceSettings>()->Thumbnails.bAllowThumbnails)
	{
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::Disabled);
	}

	UObject* const Asset = Owner.Get();
	if (!Asset)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' went away, so what it looks like cannot be recorded.", *OwnerPath.Get());
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::GenericError);
	}

	// Through this scope's builder rather than the standard's, so that the record counts as something to write back.
	return RecordThumbnailInto(*Asset, Builder);
}

TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> FUnrealAssetEditScope::SignAsset(const FSignUnrealAssetOptions& InOptions)
{
	UObject* const Asset = Owner.Get();
	if (!Asset)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' went away, so there is no package left to sign its provenance into.", *OwnerPath.Get());
		return MakeError<FSignUnrealAssetError>(ESignUnrealAssetErrorCode::Stale);
	}

	// One last chance for a subscriber to record something into Builder before it becomes part of what gets signed.
	OnPreSignDelegate.Broadcast(Builder);

	// Signing records the path too, and a move recorded after collecting would make the collection stale.
	IDataProvenance& ProvenanceRef = *Provenance.Get();
	UAssetProvenanceStorage::RecordAssetPath(*Asset, ProvenanceRef);

	// Checked before the session uploads the sensitive data, so a local failure costs no upload.
	const TOptional<ESignUnrealAssetErrorCode> LocalError = EditScopeDetail::CheckLocalSigningPreconditions(
		*Asset, ProvenanceRef, *SigningSetupWorkflow, StandardIdentifier
		);
	if (LocalError)
	{
		return MakeError<FSignUnrealAssetError>(*LocalError);
	}

	const Sensitivity::FUnrealAssetStorageArgs StorageArgs{ .Asset = FSoftObjectPath(Asset) };
	const TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> Session =
		SensitiveSigningSessionUtils::BeginWithProjectSettings(ProvenanceRef, StorageArgs);
	if (Session.HasError())
	{
		if (const TOptional<EUnstorableSensitiveDataOutcome> Outcome = ErrorCodeUtils::ToUnstorableSensitiveDataOutcome(Session.GetError()))
		{
			UE_LOGF(LogAssetProvenance, Warning, "'%ls' was not signed. See the log above.", *OwnerPath.Get());
			OnSensitiveDataUnstorableDelegate.Broadcast(FUnstorableSensitiveData{ .Asset = FSoftObjectPath(OwnerPath.Get()), .Outcome = *Outcome });
		}

		return MakeError<FSignUnrealAssetError>(ErrorCodeUtils::ToSignUnrealAssetErrorCode(Session.GetError()));
	}

	FSensitiveSigningSession& SensitiveData = *Session.GetValue();
	const FSignAndEmbedCustomOptions Options
	{
		.bVerifyAfterSigning = InOptions.bVerifyAfterSigning,
		.Flags = InOptions.Flags
	};
	const TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> Result = UAssetProvenanceStorage::SignProvenanceIntoAsset(
		*Asset, StandardIdentifier, ProvenanceRef, SensitiveData.GetPolicy(), Options, [&SensitiveData]() { return SensitiveData.Commit(); }
		);
	if (Result.HasError())
	{
		return MakeError(Result.GetError());
	}

	// Signing stored the provenance data in the package itself, successor manifest included, and saved it. Writing it
	// again on close would rewrite the region the signature was computed over and leave the manifest describing a package
	// that no longer exists, so closing has nothing left to do and must not save even if the caller asked it to.
	Builder.MarkPersisted();
	bSigningHasCausedSave = true;

	if (SensitiveData.HasDroppedData())
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' was signed without its sensitive provenance data. See the log above.", *OwnerPath.Get());
		OnSensitiveDataUnstorableDelegate.Broadcast(FUnstorableSensitiveData{
			.Asset = FSoftObjectPath(OwnerPath.Get()),
			.Outcome = EUnstorableSensitiveDataOutcome::Dropped
		});
	}

	return MakeValue(Result.GetValue());
}

bool FUnrealAssetEditScope::IsStale() const
{
	return Owner.Get() == nullptr;
}
}
