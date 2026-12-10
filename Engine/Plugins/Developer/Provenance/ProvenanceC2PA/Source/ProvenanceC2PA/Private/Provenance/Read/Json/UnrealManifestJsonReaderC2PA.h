// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Read/Json/ActionCache.h"
#include "Provenance/Sensitive/SensitiveManifestDataExchangeC2PA.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

namespace UE::ProvenanceC2PA
{
/**
 * Answers everything IUnrealManifestReader asks of one manifest Unreal wrote, read back as JSON.
 *
 * One class for every version of an asset, because they are all the same shape once read back: the library reports the
 * manifest being built and the signed ones behind it through the same reader. Which of them this is makes no difference
 * to anything asked of it.
 *
 * Only ever handed out for a manifest Unreal generated. Nothing here checks that - deciding it is the business of
 * whoever builds these - so pointing one at another tool's manifest would answer nothing rather than answer wrongly.
 * @see ReadManifests::BuildManifests, which is where the decision is made.
 *
 * A snapshot. It answers for the manifest it was given rather than going back for a newer one, so whoever hands these
 * out is responsible for replacing them once the store they came from has been written.
 */
class FUnrealManifestJsonReaderC2PA : public AssetProvenance::IUnrealManifestReader
{
public:

	/**
	 * @param InManifest The manifest to answer for. Owned from here on, so the store it came out of may go.
	 * @param InSource Where the manifest was read from, for the one question the JSON cannot answer: what a prompt
	 * actually says. Its bytes must outlive this object, which they do - they belong to the asset or to the file being
	 * read, and these are rebuilt whenever either changes.
	 */
	FUnrealManifestJsonReaderC2PA(TSharedRef<FJsonObject> InManifest, FManifestStoreSourceC2PA InSource);

	//~ Begin IUnrealManifestReader Interface
	virtual TOptional<FString> GetTitle() const override;
	virtual TOptional<FEngineVersion> GetEngineVersion() const override;
	virtual TOptional<AssetProvenance::FUnrealAssetInfo> GetUnrealAssetInfo() const override;
	virtual int32 NumActions() const override;
	virtual AssetProvenance::EProvenanceActionType GetActionType(int32 InIndex) const override;
	virtual AssetProvenance::FUnrealActionData GetActionData(int32 InIndex) const override;
	virtual TOptional<FEngineVersion> GetEngineVersionThatRecordedAction(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::FCreationByHumanActionData> GetCreationByHuman(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::FCreationByAIActionData> GetCreationByAI(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::FEditByHumanActionData> GetEditByHuman(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::FEditByAIActionData> GetEditByAI(int32 InIndex) const override;
	virtual TOptional<AssetProvenance::FPlacementActionData> GetPlacement(int32 InIndex) const override;
	virtual const AssetProvenance::ISensitiveManifestDataExchange& GetSensitiveDataExchange() const override;
	//~ End IUnrealManifestReader Interface

private:

	TSharedRef<FJsonObject> Manifest;

	const FManifestStoreSourceC2PA Source;

	/**
	 * The manifest's actions, computed once and remembered.
	 *
	 * Safe to hold for as long as this object lives: this is a snapshot of one manifest, discarded and rebuilt
	 * whenever the store is written, so a remembered cache cannot outlive the manifest it was true of.
	 */
	mutable TOptional<FActionCache> CachedActions;

	/**
	 * What each resource asked for so far turned out to hold, keyed by the URI naming it.
	 *
	 * Reading one costs a whole store read, and the same prompt is asked for once per line of a log. An unset value
	 * remembers a read that failed, so a resource the store cannot produce is not attempted again either.
	 *
	 * Safe to hold for as long as this object lives: these are discarded and rebuilt whenever the store is written, so a
	 * remembered answer cannot outlive the manifest it was true of.
	 */
	mutable TMap<FString, TOptional<FString>> ResourceTextCache;

	/** What the manifest recorded about its sensitive data, read the first time it is asked for. */
	mutable TOptional<FSensitiveManifestDataExchangeC2PA> SensitiveDataExchange;

	/** @return The manifest's actions, computing and remembering them the first time this is called. */
	const FActionCache& GetActionCache() const;

	/**
	 * @return What the model was asked for, or unset if the action names no prompt.
	 *
	 * The prompt is one of the inputs the action names, told apart from the rest by what the ingredient says it is, and
	 * its text lives in an assertion of its own rather than in the ingredient - so answering costs a store read. A member
	 * rather than a free function for that reason alone: it is the one read that needs the store source and the cache.
	 */
	TOptional<AssetProvenance::FPrompt> ReadPrompt(const TSharedPtr<FJsonObject>& InAction) const;
};
}
