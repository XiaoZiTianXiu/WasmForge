// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/BaseActionData.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"
#include "Provenance/Data/Generic/GenericIngredientData.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"

namespace UE::AssetProvenance
{
/**
 * Reads one version of a content file, asking only what the specification defines.
 *
 * Works on any manifest, whoever wrote it - a camera, another editor, a hosted model service. What it can answer is
 * therefore limited to what a manifest is obliged to carry, and it deliberately offers nothing that depends on a
 * convention of Unreal's. @see IUnrealManifestReader, which answers far more but only about manifests Unreal wrote.
 *
 * Available for an Unreal manifest too, and correct there - it simply sees less of it.
 *
 * A snapshot of the manifest as it was read. Whoever handed this out replaces it once the asset's provenance data is
 * written again, so hold the index rather than the pointer.
 */
class IGenericManifestReader
{
public:

	/**
	 * @return What the manifest calls the content it describes, or unset if it names none.
	 *
	 * A label meant for a person rather than an identifier: nothing guarantees it is unique, that it names a file that
	 * exists, or that it was set at all.
	 */
	virtual TOptional<FString> GetTitle() const = 0;

	/**
	 * @return How many actions the manifest records.
	 *
	 * Every action, however the manifest groups them. The specification lets a manifest hold more than one record of
	 * actions, and which record an action was found in carries no meaning, so they are counted and indexed as one list.
	 */
	virtual int32 NumActions() const = 0;

	/**
	 * @return What the action says was done, or Unknown for an action this build does not model.
	 *
	 * An index naming no action also reads as Unknown, so bound a walk with NumActions rather than by looking for a
	 * terminator here.
	 */
	virtual EProvenanceActionType GetActionType(int32 InIndex) const = 0;

	/**
	 * @return What the action carries that any manifest's action can carry.
	 *
	 * Fields the action says nothing about come back unset or empty, which is also what an index naming no action gives
	 * back.
	 */
	virtual FBaseActionData GetActionData(int32 InIndex) const = 0;

	/**
	 * @return Whether the action says a generative model performed it.
	 *
	 * Read from what the manifest states about the work, so it holds however the manifest was written, and stays true
	 * where a model was used and nothing was disclosed about it.
	 */
	virtual bool IsActionByAI(int32 InIndex) const = 0;

	/**
	 * @return The ingredients the action names, or empty if it names none.
	 *
	 * Each says how it relates to the asset, which is what separates what was placed into the content from what merely
	 * went into producing it.
	 */
	virtual TArray<FGenericIngredientData> GetIngredients(int32 InIndex) const = 0;

	/**
	 * @return How the asset the action records the creation of came to be, or unset if the action is not a creation or
	 * describes one this vocabulary has no value for.
	 *
	 * **A creation by a generative model reads as unset**: ECreationSourceType has no value for it, that claim being
	 * reachable only through the call that carries a disclosure. @see IsActionByAI.
	 */
	virtual TOptional<ECreationSourceType> GetCreationType(int32 InIndex) const = 0;

	/** @return How an edit performed without a generative model was performed, or unset if the action is not that. */
	virtual TOptional<EHumanEditType> GetHumanEditType(int32 InIndex) const = 0;

	/** @return What a generative model produced when it edited the asset, or unset if the action is not that. */
	virtual TOptional<EGenerativeEditType> GetGenerativeEditType(int32 InIndex) const = 0;

	/**
	 * @return Who or what placed the ingredients the action names, or unset if the action is not a placement.
	 *
	 * A placement that says nothing about how the work was performed reads as Human, which is the inverse of how one is
	 * recorded: the field states that a model was involved, so its absence states that one was not.
	 */
	virtual TOptional<EPlacedSourceType> GetPlacedSourceType(int32 InIndex) const = 0;

	/**
	 * @return Everything the manifest discloses about the models used to produce it, or empty if it discloses none.
	 *
	 * **Not per action, and cannot be.** The specification defines no way an action can reference one of these that can
	 * actually be written, so Unreal ties the two together with a key of its own that no other tool uses. A generic
	 * reader can therefore only say which models a manifest names, not which action used which.
	 * @see IUnrealManifestReader, where the tie survives.
	 */
	virtual TArray<FAIUsageDisclosure> GetAIUsageDisclosures() const = 0;

	virtual ~IGenericManifestReader() = default;
};
}
