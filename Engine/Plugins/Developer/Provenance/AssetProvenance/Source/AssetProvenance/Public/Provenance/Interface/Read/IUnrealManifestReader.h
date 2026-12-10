// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/EngineVersion.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"
#include "Provenance/Data/Unreal/Actions/CreationByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/CreationByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/PlacementActionData.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"

namespace UE::AssetProvenance
{
class ISensitiveManifestDataExchange;

/**
 * Reads one version of a content file that Unreal wrote, knowing what Unreal meant by it.
 *
 * Only ever handed out for a manifest Unreal generated, because most of what it answers rests on conventions no other
 * tool follows: a prompt recorded as an ingredient of a particular shape, a disclosure tied to its action by a key of
 * ours, tags and custom data under our own namespace. Asking those of a manifest from anywhere else would always answer
 * nothing, and an interface that invites the question is an interface that misleads.
 * @see IGenericManifestReader for what can be asked of any manifest, this one included.
 *
 * The five typed accessors below are the point of it. Each hands back everything about one action - what it says of
 * itself, how the work was performed, what was disclosed, and what it named - so nothing is left to look up separately.
 * Ask GetActionType first to know which one to call.
 *
 * No action sections. A manifest may hold more than one record of actions and the split carries no meaning, so they are
 * counted and indexed as one list. Unreal writes a single record in any case.
 *
 * A snapshot of the manifest as it was read. Whoever handed this out replaces it once the asset's provenance data is
 * written again, so hold the index rather than the pointer.
 */
class IUnrealManifestReader
{
public:

	/**
	 * @return What the manifest calls the content it describes, or unset if it names none.
	 *
	 * Display text that identifies nothing. What the manifest is *about* is GetUnrealAssetInfo.
	 */
	virtual TOptional<FString> GetTitle() const = 0;

	/**
	 * @return The engine build that created the manifest, or unset if it names none or one that cannot be parsed.
	 *
	 * Names the branch the build came from only where the project discloses one.
	 * @see FEngineIdentitySettings::bIncludeBranchName.
	 */
	virtual TOptional<FEngineVersion> GetEngineVersion() const = 0;

	/**
	 * @return What the manifest says the asset is, or unset if it says nothing or could not be read.
	 * @see IManifestBuilder::UpdateUnrealAssetInfo
	 */
	virtual TOptional<FUnrealAssetInfo> GetUnrealAssetInfo() const = 0;

	/** @return How many actions the manifest records. */
	virtual int32 NumActions() const = 0;

	/**
	 * @return What the action says was done, or Unknown for an action this build does not model.
	 *
	 * Ask this before the typed accessors below, so that one of them answers rather than four of them declining.
	 */
	virtual EProvenanceActionType GetActionType(int32 InIndex) const = 0;

	/**
	 * @return What the action carries whichever action it is.
	 *
	 * For the actions the typed accessors below do not cover - an asset being opened, a format conversion, a path
	 * change. Those the typed accessors do cover carry all of this already, so there is no need to ask twice.
	 */
	virtual FUnrealActionData GetActionData(int32 InIndex) const = 0;

	/**
	 * @return Which engine build recorded the action at InIndex, or unset where the manifest does not say.
	 *
	 * A manifest states one build and records each change of build as an action of its own, so the answer is the build
	 * named by the nearest of those after this action, or the manifest's own build where none follows it.
	 *
	 * Names the stream the build came from only where the project discloses one, the same as everything else that says
	 * which build did something. @see FEngineIdentitySettings::bIncludeBranchName.
	 */
	virtual TOptional<FEngineVersion> GetEngineVersionThatRecordedAction(int32 InIndex) const = 0;

	/** @return Everything about a creation performed without a generative model, or unset if the action is not one. */
	virtual TOptional<FCreationByHumanActionData> GetCreationByHuman(int32 InIndex) const = 0;

	/** @return Everything about a creation a generative model performed, or unset if the action is not one. */
	virtual TOptional<FCreationByAIActionData> GetCreationByAI(int32 InIndex) const = 0;

	/** @return Everything about an edit performed without a generative model, or unset if the action is not one. */
	virtual TOptional<FEditByHumanActionData> GetEditByHuman(int32 InIndex) const = 0;

	/** @return Everything about an edit a generative model performed, or unset if the action is not one. */
	virtual TOptional<FEditByAIActionData> GetEditByAI(int32 InIndex) const = 0;

	/** @return Everything about ingredients being placed into the content, or unset if the action is not a placement. */
	virtual TOptional<FPlacementActionData> GetPlacement(int32 InIndex) const = 0;

	/** Owned by this reader; do not keep the reference past its lifetime. */
	virtual const ISensitiveManifestDataExchange& GetSensitiveDataExchange() const = 0;

	virtual ~IUnrealManifestReader() = default;
};
}
