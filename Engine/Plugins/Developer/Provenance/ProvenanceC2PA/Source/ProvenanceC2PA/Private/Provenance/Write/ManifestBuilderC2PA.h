// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Misc/Attribute.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Templates/SharedPointer.h"

// Declared outside the namespace because a USTRUCT cannot live in one.
struct FAssetDataC2PA;

namespace UE::ProvenanceC2PA
{
/**
 * Records what the user did into the asset's history, for a manifest to be built from later.
 *
 * Touches the C2PA library in exactly one place - capturing an ingredient, which has to read bytes while they still
 * exist. Everything else is data going into an array. Nothing is archived, nothing is restored, and so nothing needs the
 * healing that a store mutated in place demanded on every write.
 *
 * @see ManifestFromHistory, which is where all of this becomes a manifest.
 */
class FManifestBuilderC2PA : public AssetProvenance::IManifestBuilder
{
public:

	/**
	 * @param InAssetData The state of the asset being edited. Must outlive this object.
	 * @param InThumbnailSettings Read on every SetThumbnail, so that turning thumbnails off takes effect straight away.
	 * @param InCaptureFreshnessFlag The owning FUnrealDataProvenanceC2PA's own flag, invalidated here the moment an
	 * action is appended. A reference rather than a copy, so that the owner reallocating it after a re-sign is seen
	 * immediately rather than leaving this class invalidating a flag nothing reads anymore.
	 */
	FManifestBuilderC2PA(
		FAssetDataC2PA& InAssetData, TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings, TSharedPtr<bool>& InCaptureFreshnessFlag
		);

	//~ Begin IManifestBuilder Interface
	virtual bool AddPlacedAction(TFunctionRef<void(AssetProvenance::IActionBuilder&)> InBuild, AssetProvenance::EPlacedSourceType InSourceType) override;
	virtual bool AddEditByHuman(TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild, AssetProvenance::EHumanEditType InEditType) override;
	virtual bool AddEditByAI(TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild, AssetProvenance::EGenerativeEditType InEditType, TOptional<AssetProvenance::FAIUsageDisclosure> InDisclosure, TOptional<AssetProvenance::FPromptArgs> InPrompt) override;
	virtual AssetProvenance::EUpdateAssetInfoResult UpdateUnrealAssetInfo(const AssetProvenance::FUnrealAssetInfo& InAssetInfo, AssetProvenance::EUpdateAssetInfoFlags InFlags) override;
	virtual bool SetThumbnail(FMemoryView InImage, FStringView InMimeType) override;
	//~ End IManifestBuilder Interface

private:

	FAssetDataC2PA& AssetData;

	/** Whether a thumbnail may be recorded at all. */
	TAttribute<FProvenanceThumbnailSettings> ThumbnailSettings;

	/** @see the constructor parameter of the same name. */
	TSharedPtr<bool>& CaptureFreshnessFlag;
};
}
