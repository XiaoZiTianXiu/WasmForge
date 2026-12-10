// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Attribute.h"
#include "Provenance/Data/AssetDataC2PA.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Read/WorkingStoreReaderC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Provenance/Settings/SensitiveDataSettings.h"
#include "Provenance/Write/ManifestBuilderC2PA.h"
#include "Settings/SigningSettingsC2PA.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA
{
/**
 * Interacts with the C2PA data of a single asset.
 *
 * Noncopyable because the views below hold references into this object's own members, which a copy would leave pointing at the original.
 */
class FUnrealDataProvenanceC2PA : public AssetProvenance::IDataProvenance, public FNoncopyable
{
public:

	/**
	 * @param InSigningSettings Read on every export. Passed in rather than looked up so that this object stays unaware of where the user's
	 * signing credentials are configured.
	 * @param InEngineIdentitySettings Read whenever a manifest is started, for the same reason.
	 * @param InThumbnailSettings Read whenever a thumbnail would be recorded or built into a manifest, for the same reason.
	 * @param InSensitiveDataSettings Read when collecting sensitive data and again when signing.
	 */
	FUnrealDataProvenanceC2PA(
		FAssetDataC2PA InAssetData,
		TAttribute<FSigningSettingsC2PA> InSigningSettings,
		TAttribute<FEngineIdentitySettings> InEngineIdentitySettings,
		TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings,
		TAttribute<AssetProvenance::FSensitiveDataSettings> InSensitiveDataSettings
		);

	virtual ~FUnrealDataProvenanceC2PA() override;

	//~ Begin IDataProvenance Interface
	virtual const AssetProvenance::IProvenanceReader& Read() const override;
	virtual AssetProvenance::IManifestBuilder& EditWorkingManifest() override;
	virtual void Save(FArchive& OutProvenanceArchive) override;
	virtual TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientError> CaptureAsIngredient() override;
	virtual bool HasUnsignedChanges() const override;
	virtual bool HasSensitiveInfo() const override;
	virtual AssetProvenance::FSensitiveDataCollection CollectSensitiveInfo(AssetProvenance::ISensitiveDataCollector& InCollector, const AssetProvenance::ISensitivityAnalyzer* InAnalyzer) const override;
	virtual TValueOrError<void, AssetProvenance::FSignAndEmbedError> SignAndEmbedTo(IFileHandle& InSourceFile, IFileHandle& InDestinationFile, FStringView InFormat, const AssetProvenance::FSensitiveDataPolicy& InSensitiveData, const AssetProvenance::FSignAndEmbedToOptions& InOptions) override;
	virtual TValueOrError<void, AssetProvenance::FSignToSidecarError> SignToSidecar(IFileHandle& InContentFile, IFileHandle& OutSidecarFile, FStringView InFormat, const AssetProvenance::FSensitiveDataPolicy& InSensitiveData, const AssetProvenance::FSignToSidecarOptions& InOptions) override;
	virtual TValueOrError<AssetProvenance::FSignAndEmbedReport, AssetProvenance::FSignAndEmbedError> SignAndEmbedCustom(AssetProvenance::IProvenanceEmbedder& InEmbedder, const AssetProvenance::FSensitiveDataPolicy& InSensitiveData, const AssetProvenance::FSignAndEmbedCustomOptions& InOptions) override;
	//~ End IDataProvenance Interface

private:

	/** The state that is serialized into the asset. Everything below is a view onto it. */
	FAssetDataC2PA AssetData;

	/** Where the credentials to sign an export come from. */
	TAttribute<FSigningSettingsC2PA> SigningSettings;

	/**
	 * How much this asset discloses about the engine build that made it.
	 *
	 * Read when a manifest is built and again when one is read back, so that the answer does not depend on which side of
	 * a signature it is asked from. Declared before the reader below, which is handed it.
	 */
	TAttribute<FEngineIdentitySettings> EngineIdentitySettings;

	/** Whether a manifest this asset produces may say what it looks like. Read both when recording one and when building. */
	TAttribute<FProvenanceThumbnailSettings> ThumbnailSettings;

	/** Which values the project treats as sensitive, besides the ones marked when recording. */
	TAttribute<AssetProvenance::FSensitiveDataSettings> SensitiveDataSettings;

	/**
	 * True while at least one live ICapturedIngredient still describes AssetData.ParentIngredientArchive's current
	 * contents. Null until CaptureAsIngredient allocates it, and reset (after being flipped false) the moment an edit
	 * or this object's own destruction would make existing captures stale. A fresh one is allocated on the next
	 * capture, so captures made before and after that point never share a flag.
	 */
	TSharedPtr<bool> CaptureFreshnessFlag;

	/** Reads every version of the asset, the work-in-progress manifest included. Also what ReadWorkingManifest goes through. */
	FWorkingStoreReaderC2PA ManifestReader;

	/** Appends the user's edits to the work-in-progress manifest. */
	FManifestBuilderC2PA UserActionBuilder;
};
}
