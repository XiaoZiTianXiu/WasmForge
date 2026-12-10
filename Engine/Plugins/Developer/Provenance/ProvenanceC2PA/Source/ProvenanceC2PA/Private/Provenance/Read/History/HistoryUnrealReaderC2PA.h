// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Attribute.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Read/History/HistoryPresentationC2PA.h"
#include "Provenance/Sensitive/SensitiveManifestDataExchangeC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"

namespace UE::ProvenanceC2PA
{
/**
 * Answers everything Unreal records about the manifest an asset is still building, straight out of the history.
 *
 * The counterpart to FUnrealManifestJsonReaderC2PA, and much shorter than it for one reason: three of the things that
 * reader has to do exist only because a signed manifest hides what a caller said. A prompt's text costs it a whole store
 * read behind a hashed URI; a disclosure has to be followed through a key of ours because the specification's own
 * reference cannot be written; and an action's ingredients have to be told apart by relationship because the action
 * cannot say which is which. Here each of those is a field.
 */
class FHistoryUnrealReaderC2PA : public AssetProvenance::IUnrealManifestReader
{
public:

	/**
	 * @param InHistory What the asset has recorded. Must outlive this object.
	 * @param bInHasParent Whether the asset continues an earlier version, which decides whether it reports a c2pa.opened.
	 * @param InEngineIdentitySettings Read on every call, so that a project changing its mind about what it discloses
	 * takes effect without the readers being rebuilt - which only recording or signing does.
	 */
	FHistoryUnrealReaderC2PA(const FManifestHistory& InHistory, bool bInHasParent, TAttribute<FEngineIdentitySettings> InEngineIdentitySettings);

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

	const FManifestHistory& History;

	/**
	 * How much this may say about the builds the history recorded.
	 * For example this is used by GetEngineVersionThatRecordedAction to determine whether to include the branch name.
	 */
	TAttribute<FEngineIdentitySettings> EngineIdentitySettings;

	/** The actions in the order a manifest states them, which is not the order they were recorded. */
	TArray<FPresentedActionC2PA> PresentedActions;

	/** Always empty: the working manifest keeps its values in plaintext and references nothing. */
	FSensitiveManifestDataExchangeC2PA SensitiveDataExchange;
};
}
