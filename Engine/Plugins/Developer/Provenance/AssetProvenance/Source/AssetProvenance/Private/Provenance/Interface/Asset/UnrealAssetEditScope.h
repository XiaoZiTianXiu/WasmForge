// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Attribute.h"
#include "Provenance/Interface/Asset/IUnrealAssetEditScope.h"
#include "Provenance/Data/Options/EProvenanceEditScopeFlags.h"
#include "Provenance/Interface/Asset/UnstorableSensitiveData.h"
#include "Provenance/Write/ChangeTrackingManifestBuilder.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

class UObject;

namespace UE::AssetProvenance
{
class FSigningSetupWorkflow;
class IDataProvenance;

/**
 * The one open edit of an asset's provenance data, and the write back to the asset when it closes.
 *
 * @see IUnrealAssetEditScope for what this is for. FUnrealAssetProvenance::TryBeginEdit is the only thing that makes
 * one, which is what keeps there being only one.
 *
 * Knows nothing about FUnrealAssetProvenance itself: everything it needs is injected as an attribute (read on demand,
 * since the asset can go away mid-edit) or a fixed value. It reports back through OnPreSign, OnEditScopeClosed and
 * OnSensitiveDataUnstorable.
 */
class FUnrealAssetEditScope : public IUnrealAssetEditScope, public FNoncopyable
{
public:

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEditScopeClosed, IManifestBuilder&);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnPreSign, IManifestBuilder&);

	/**
	 * @param InProvenance The standard's own view of the data being edited. Must not evaluate to null.
	 * @param InOwner The asset this data belongs to, or null once it has gone away.
	 * @param InOwnerPath Where InOwner was last seen, for naming it in a message after it has gone.
	 * @param InStandardIdentifier Which standard produced InProvenance, and the key its payload is stored under.
	 * @param InSigningSetupWorkflow Sets up signing, and says whether it works, before SignAsset stores sensitive data.
	 */
	FUnrealAssetEditScope(
		TAttribute<IDataProvenance*> InProvenance,
		TAttribute<UObject*> InOwner,
		TAttribute<FString> InOwnerPath,
		FName InStandardIdentifier,
		TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow,
		EProvenanceEditScopeFlags InFlags
		);

	/** Writes back what was recorded, if anything was, and marks the asset and its package accordingly. */
	virtual ~FUnrealAssetEditScope() override;

	//~ Begin IUnrealAssetEditScope Interface
	virtual IManifestBuilder& EditWorkingManifest() override { return Builder; }
	virtual TValueOrError<void, FRecordThumbnailError> RecordThumbnail() override;
	virtual TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> SignAsset(const FSignUnrealAssetOptions& InOptions) override;
	virtual bool IsStale() const override;
	//~ End IUnrealAssetEditScope Interface

	/** Broadcast just before SignAsset signs, so a subscriber can record one last thing into the manifest being signed. */
	FOnPreSign& OnPreSign() { return OnPreSignDelegate; }
	/** Broadcast from the destructor, before Builder.HasChanges() is checked, for the same reason as OnPreSign. */
	FOnEditScopeClosed& OnEditScopeClosed() { return OnEditScopeClosedDelegate; }
	/** Broadcast when the sensitive data has nowhere to be stored, and SignAsset failed or signed without it. */
	FOnUnstorableSensitiveData& OnSensitiveDataUnstorable() { return OnSensitiveDataUnstorableDelegate; }

private:

	TAttribute<IDataProvenance*> Provenance;
	TAttribute<UObject*> Owner;
	TAttribute<FString> OwnerPath;
	FName StandardIdentifier;

	/** Sets up signing, and says whether it works, before SignAsset stores sensitive data. */
	const TSharedRef<FSigningSetupWorkflow> SigningSetupWorkflow;

	/** What EditWorkingManifest hands out, and what says whether closing has anything to do. */
	FChangeTrackingManifestBuilder Builder;

	/** What the caller asked closing to do. The save is withheld when a sign has already done it. */
	const EProvenanceEditScopeFlags RequestedFlags;

	FOnPreSign OnPreSignDelegate;
	FOnEditScopeClosed OnEditScopeClosedDelegate;
	FOnUnstorableSensitiveData OnSensitiveDataUnstorableDelegate;

	/** Whether a successful sign has already written the package, making a save on close a write over the signature. */
	bool bSigningHasCausedSave = false;
};
}
