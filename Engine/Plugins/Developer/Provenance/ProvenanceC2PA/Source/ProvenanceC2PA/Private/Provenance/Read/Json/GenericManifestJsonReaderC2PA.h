// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Read/Json/ActionCache.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

namespace UE::ProvenanceC2PA
{
/**
 * Answers everything IGenericManifestReader asks of one manifest read back as JSON.
 *
 * One class for every version of an asset and for every tool that wrote one, because they are all the same shape once
 * read back: the library reports the manifest being built, the signed ones behind it, and those a camera or a hosted
 * service produced through the same JSON.
 *
 * Holds only the manifest. Nothing it answers needs the store the manifest came out of, which is the practical
 * difference between it and FUnrealManifestJsonReaderC2PA - reading a prompt's text means resolving a resource, and
 * that is a question only the Unreal reader asks.
 *
 * A snapshot. It answers for the manifest it was given rather than going back for a newer one, so whoever hands these
 * out is responsible for replacing them once the store they came from has been written. @see FWorkingStoreReaderC2PA.
 */
class FGenericManifestJsonReaderC2PA : public AssetProvenance::IGenericManifestReader
{
public:

	/** @param InManifest The manifest to answer for. Owned from here on, so the store it came out of may go. */
	explicit FGenericManifestJsonReaderC2PA(TSharedRef<FJsonObject> InManifest);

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

	TSharedRef<FJsonObject> Manifest;

	/**
	 * The manifest's actions, computed once and remembered.
	 *
	 * Safe to hold for as long as this object lives: this is a snapshot of one manifest, discarded and rebuilt
	 * whenever the store is written, so a remembered cache cannot outlive the manifest it was true of.
	 */
	mutable TOptional<FActionCache> CachedActions;

	/** @return The manifest's actions, computing and remembering them the first time this is called. */
	const FActionCache& GetActionCache() const;
};
}
