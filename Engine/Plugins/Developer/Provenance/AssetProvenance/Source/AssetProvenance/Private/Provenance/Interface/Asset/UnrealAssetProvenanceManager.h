// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Provenance/Interface/Asset/UnstorableSensitiveData.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/GCObject.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"

enum class EPackageReloadPhase : uint8;
class FPackageReloadedEvent;

namespace UE::AssetProvenance
{
class FSigningSetupWorkflow;
class FUnrealAssetProvenance;

/**
 * Keeps one provenance instance per .uasset for as long as the asset is loaded.
 *
 * @see IUnrealAssetProvenanceManager for what this is for.
 *
 * Keyed on the package rather than on the asset, which is what makes "one object per package owns its provenance"
 * structural instead of a rule to be checked: there is nowhere for a second owner's entry to go. A lookup with nothing
 * cached asks the package which of its objects carries the data, so the answer never depends on what was read earlier
 * in the session.
 */
class FUnrealAssetProvenanceManager : public IUnrealAssetProvenanceManager, public FGCObject, public FNoncopyable
{
public:

	explicit FUnrealAssetProvenanceManager(TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow);
	virtual ~FUnrealAssetProvenanceManager() override;

	//~ Begin IUnrealAssetProvenanceManager Interface
	virtual FOnUnstorableSensitiveData& OnSensitiveDataUnstorable() override { return OnSensitiveDataUnstorableDelegate; }
	virtual TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError> FindProvenance(UObject& InAsset) override;
	virtual TValueOrError<TSharedRef<IUnrealAssetProvenance>, FAttachProvenanceError> AttachToUObject(
		UObject& InAsset,
		const FProvenanceStandardRef& InStandard,
		TUniquePtr<IDataProvenance> InProvenance,
		EProvenanceSaveFlags InFlags
		) override;
	virtual TValueOrError<void, FRemoveProvenanceError> RemoveProvenance(UObject& InAsset, EProvenanceSaveFlags InFlags) override;
	//~ End IUnrealAssetProvenanceManager Interface

	//~ Begin FGCObject Interface
	virtual void AddReferencedObjects(FReferenceCollector& InCollector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject Interface

private:

	/** Handed to every entry, which uses it to set up signing before storing sensitive data. */
	const TSharedRef<FSigningSetupWorkflow> SigningSetupWorkflow;

	/** One entry per package that has had its provenance asked for, for as long as the asset it belongs to lives. */
	TMap<FObjectKey, TSharedRef<FUnrealAssetProvenance>> ProvenanceByPackage;

	/** Forwards what every entry of ProvenanceByPackage broadcasts. Entries are unbound when they leave the map. */
	FOnUnstorableSensitiveData OnSensitiveDataUnstorableDelegate;

	/** Follows an asset that was renamed or moved to another package, so that its provenance follows it. */
	void OnObjectRenamed(UObject* InObject, UObject* InOldOuter, FName InOldName);

	/** Drops an entry whose objects are about to be replaced by the reloaded package's own. */
	void OnPackageReloaded(EPackageReloadPhase InPhase, FPackageReloadedEvent* InEvent);

	/** Drops the entries whose assets have been collected. */
	void OnPostGarbageCollect();

	/** Drops all entries before the exit purge frees the native structs their histories point to. */
	void OnPreExit();

	/** Forwards what an entry broadcasts to OnSensitiveDataUnstorableDelegate. */
	void HandleSensitiveDataUnstorable(const FUnstorableSensitiveData& InUnstorable);
};
}
