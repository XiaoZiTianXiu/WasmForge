// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Asset/ActiveEditScopeData.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/Token.h"
#include "Provenance/Interface/Asset/UnstorableSensitiveData.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Sensitive/SensitiveDataRetriever.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UObject;

namespace UE::AssetProvenance
{
class FSigningSetupWorkflow;
class IManifestBuilder;

/**
 * The one instance of an asset's provenance data, and the bookkeeping that keeps it the only one.
 *
 * Held by FUnrealAssetProvenanceManager for as long as the asset is loaded, and shared with everyone who asks for it. Owns
 * the standard's IDataProvenance outright: nothing else may hold one for this asset, or the divergent-edit
 * problem this exists to solve comes straight back.
 *
 * Kept alive by shared ownership rather than by the map alone, because an edit scope holds its parent - a builder
 * captured from a dead IDataProvenance would dangle, and the strong reference makes that impossible rather than
 * merely checked for.
 */
class FUnrealAssetProvenance
	: public IUnrealAssetProvenance
	, public FNoncopyable
{
public:

	/**
	 * @param InOwner The asset the data was read from or is about to be written to.
	 * @param InStandardIdentifier Which standard produced InProvenance, which is the key its payload is stored under.
	 * @param InProvenance The data. Must not be null.
	 * @param InSigningSetupWorkflow Sets up signing before sensitive data is stored.
	 */
	FUnrealAssetProvenance(
		UObject& InOwner,
		FName InStandardIdentifier,
		TUniquePtr<IDataProvenance> InProvenance,
		TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow
		);
	~FUnrealAssetProvenance();

	//~ Begin IUnrealAssetProvenance Interface
	virtual FName GetStandardIdentifier() const override { return StandardIdentifier; }
	virtual const IProvenanceReader& GetReader() const override;
	virtual const IUnrealManifestReader* ReadWorkingManifest() const override;
	virtual bool HasUnsignedChanges() const override;
	virtual TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientUnrealAssetError> CaptureAsIngredient(ECaptureAsIngredientFlags InFlags) override;
	virtual TValueOrError<void, FSignAndEmbedUnrealAssetError> SignAndEmbedTo(IFileHandle& InSourceFile, IFileHandle& InDestinationFile, FStringView InFormat) override;
	virtual TValueOrError<void, FSignToSidecarUnrealAssetError> SignToSidecar(IFileHandle& InContentFile, IFileHandle& OutSidecarFile, FStringView InFormat, const FUnrealAssetSignToSidecarOptions& InOptions) override;
	virtual FUnrealAssetEditScopePtr TryBeginEdit(EProvenanceEditScopeFlags InFlags) override;
	virtual bool HasActiveEditScope() const override { return ActiveEditScopeData.IsSet(); }
	virtual bool IsStale() const override { return !Owner.IsValid(); }
	virtual ISensitiveDataRetriever& GetSensitiveDataRetriever(int32 InManifestIndex) override;
	//~ End IUnrealAssetProvenance Interface

	/** Tells this data which asset it now belongs to, after a rename or a move. @see FUnrealAssetProvenanceManager. */
	void SetOwner(UObject& InOwner);

	/** Tells this data the asset it described is gone, so that nothing tries to write back to it. @see FUnrealAssetProvenanceManager. */
	void MarkStale() { Owner.Reset(); }

	/** @return The asset this data belongs to, or null once it is gone. */
	UObject* GetOwner() const { return Owner.Get(); }

	/**
	 * Reconciles what the manifest says this asset is, e.g. after a rename.
	 *
	 * Recorded straight into the standard's own manifest when no edit is open, the same as a first read - so this
	 * never dirties the package on its own. Queued instead while an edit is open, and replayed into that edit's
	 * tracked manifest just before it signs or closes, so a rename mid-edit is neither lost nor recorded outside
	 * the tracking that decides whether the edit has anything to write back.
	 */
	void RequestUpdateAssetPath(const FUnrealAssetInfo& InAssetInfo);

	/** Broadcast when the sensitive data has nowhere to be stored, and a signing call or edit scope of this object failed or signed without it. */
	FOnUnstorableSensitiveData& OnSensitiveDataUnstorable() { return OnSensitiveDataUnstorableDelegate; }

private:

	/** The standard's view of the data. Never null: the constructor requires one and nothing clears it. */
	TUniquePtr<IDataProvenance> Provenance;

	/** The asset the data belongs to. Weak, so that holding provenance never keeps an asset loaded; null means stale. */
	TWeakObjectPtr<UObject> Owner;

	/**
	 * Where Owner was last seen.
	 *
	 * Kept because the messages that matter most are the ones about an asset that has gone away, and a null weak pointer
	 * cannot say which asset it used to be.
	 */
	FString OwnerPath;

	FName StandardIdentifier;

	/** Sets up signing, and says whether it works, before sensitive data is stored. Also handed to every edit scope. */
	const TSharedRef<FSigningSetupWorkflow> SigningSetupWorkflow;

	/** Weakly referenced by every edit scope opened on this object, so a lambda holding this can check the object is still alive before using it. */
	const TSharedRef<UAssetProvenanceDetail::FToken> LivenessToken;

	FOnUnstorableSensitiveData OnSensitiveDataUnstorableDelegate;

	/** Set for as long as an edit scope is open. @see TryBeginEdit. */
	TOptional<UAssetProvenanceDetail::FActiveEditScopeData> ActiveEditScopeData;

	/** One per manifest index asked for. Declared after Provenance, so destroyed before the readers they look into. */
	TMap<int32, TUniquePtr<FSensitiveDataRetriever>> Retrievers;

	/** How many manifests there were when Retrievers was filled. A different count means the indices moved, e.g. after signing. */
	int32 RetrieversManifestCount = INDEX_NONE;

	/** Replays and clears PendingMoves into InBuilder, in order. Safe to call with nothing pending. */
	void FlushPendingMoves(IManifestBuilder& InBuilder);

	/** Ends the one open edit: flushes anything still pending into it and forgets it was open. @see TryBeginEdit. */
	void HandleEditScopeClosed(IManifestBuilder& InBuilder);
};
}
