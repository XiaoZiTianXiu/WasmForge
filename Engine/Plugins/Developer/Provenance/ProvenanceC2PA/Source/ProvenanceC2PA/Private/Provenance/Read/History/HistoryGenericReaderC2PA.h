// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Read/History/HistoryPresentationC2PA.h"

namespace UE::ProvenanceC2PA
{
/**
 * Answers what the specification defines about the manifest an asset is still recording, straight out of the history.
 *
 * There is no manifest to read: nothing here has been through the library, so nothing has to be recovered from a claim.
 * Every question this interface asks turns out to be about something a caller supplied, which is why the answers are a
 * lookup rather than the walk through hashed URIs and assertion labels that reading a store needs.
 *
 * @see FGenericManifestJsonReaderC2PA, which answers the same questions about a manifest that has been signed.
 */
class FHistoryGenericReaderC2PA : public AssetProvenance::IGenericManifestReader
{
public:

	/**
	 * @param InHistory What the asset has recorded. Must outlive this object.
	 * @param bInHasParent Whether the asset continues an earlier version, which decides whether it reports a c2pa.opened.
	 */
	FHistoryGenericReaderC2PA(const FManifestHistory& InHistory, bool bInHasParent);

	//~ Begin IGenericManifestReader Interface
	virtual TOptional<FString> GetTitle() const override;
	virtual int32 NumActions() const override;
	virtual AssetProvenance::EProvenanceActionType GetActionType(int32 InIndex) const override;
	virtual AssetProvenance::FBaseActionData GetActionData(int32 InIndex) const override;
	virtual bool IsActionByAI(int32 InIndex) const override;
	virtual TArray<AssetProvenance::FGenericIngredientData> GetIngredients(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::ECreationSourceType> GetCreationType(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::EHumanEditType> GetHumanEditType(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::EGenerativeEditType> GetGenerativeEditType(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::EPlacedSourceType> GetPlacedSourceType(int32 InIndex) const override;
	virtual TArray<AssetProvenance::FAIUsageDisclosure> GetAIUsageDisclosures() const override;
	//~ End IGenericManifestReader Interface

private:

	const FManifestHistory& History;

	/** The actions in the order a manifest states them, which is not the order they were recorded. */
	TArray<FPresentedActionC2PA> PresentedActions;
};
}
