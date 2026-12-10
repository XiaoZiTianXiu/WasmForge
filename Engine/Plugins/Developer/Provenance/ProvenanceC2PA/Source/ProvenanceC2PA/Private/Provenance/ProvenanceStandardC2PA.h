// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Attribute.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Provenance/Settings/SensitiveDataSettings.h"
#include "Settings/SigningSettingsC2PA.h"

namespace UE::ProvenanceC2PA
{
/** Entry point for the C2PA implementation of provenance; registered with IAssetProvenanceModule under the "C2PA" identifier. */
class FProvenanceStandardC2PA : public AssetProvenance::IProvenanceStandard
{
public:

	/**
	 * @param InSigningSettings Read whenever something is signed, so that changing the settings takes effect straight away. Passed on to every
	 * provenance object this creates, which is how they get at the credentials without knowing where the settings live.
	 * @param InEngineIdentitySettings Read whenever a manifest is started, and passed on the same way.
	 * @param InThumbnailSettings Read whenever a thumbnail would be recorded or built into a manifest, and passed on the same way.
	 * @param InSensitiveDataSettings Read when sensitive data is collected or signed, and passed on the same way.
	 */
	FProvenanceStandardC2PA(
		TAttribute<FSigningSettingsC2PA> InSigningSettings,
		TAttribute<FEngineIdentitySettings> InEngineIdentitySettings,
		TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings,
		TAttribute<AssetProvenance::FSensitiveDataSettings> InSensitiveDataSettings);

	//~ Begin IProvenanceStandard Interface
	virtual TUniquePtr<AssetProvenance::IDataProvenance> CreateNew(
		TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild,
		AssetProvenance::ECreationSourceType InSourceType) override;
	virtual TUniquePtr<AssetProvenance::IDataProvenance> CreateNewByAI(
		TFunctionRef<void(AssetProvenance::IActionBuilder&)> InBuild,
		TOptional<AssetProvenance::FAIUsageDisclosure> InDisclosure,
		TOptional<AssetProvenance::FPromptArgs> InPrompt) override;
	virtual TArray<AssetProvenance::FFileFormat> GetFormatsSupportedForReading() const override;
	virtual TUniquePtr<AssetProvenance::IContentFileProvenance> ReadEmbedded(IFileHandle& InContentFile, FStringView InFormat) override;
	virtual TUniquePtr<AssetProvenance::IDataProvenance> ImportEmbedded(IFileHandle& InContentFile, FStringView InFormat) override;
	virtual TArray<AssetProvenance::FFileFormat> GetFormatsSupportedForEmbedding() const override;
	virtual AssetProvenance::FSidecarFileInfo GetSidecarInfo() const override;
	virtual TUniquePtr<AssetProvenance::IContentFileProvenance> ReadSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) override;
	virtual TUniquePtr<AssetProvenance::IDataProvenance> ImportSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) override;
	virtual TUniquePtr<AssetProvenance::IDataProvenance> LoadProvenanceData(FArchive& InProvenanceArchive) override;
	//~ End IProvenanceStandard Interface

private:

	TAttribute<FSigningSettingsC2PA> SigningSettings;
	TAttribute<FEngineIdentitySettings> EngineIdentitySettings;
	TAttribute<FProvenanceThumbnailSettings> ThumbnailSettings;
	TAttribute<AssetProvenance::FSensitiveDataSettings> SensitiveDataSettings;
};
}
