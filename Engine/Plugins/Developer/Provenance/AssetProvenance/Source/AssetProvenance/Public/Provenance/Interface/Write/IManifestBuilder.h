// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Memory/MemoryView.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Generic/AI/PromptArgs.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"
#include "Provenance/Data/Options/UpdateAssetInfoFlags.h"
#include "Provenance/Data/Options/UpdateAssetInfoResult.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Templates/Function.h"

namespace UE::AssetProvenance
{
class IActionBuilder;
class IActionMetaDataBuilder;

/** Used to append user actions to a manifest. */
class IManifestBuilder
{
public:

	/**
	 * Records that ingredients were placed into this asset's content - one action for however many arrived together,
	 * since splitting it would claim the user did the same thing several times. **At least one ingredient has to be
	 * named**, through IActionBuilder::AddIngredient, AddIngredientFromFile or AddExistingIngredient; a callback that
	 * names none records nothing.
	 *
	 * @param InBuild Describes the placement, and names what was placed. Runs before anything is recorded, so a failure
	 * inside it leaves the manifest as it was.
	 * @param InSourceType Who or what did the placing, describing **this placement** rather than the thing placed.
	 * @return Whether the action was recorded. The reason for a failure is already logged.
	 */
	virtual bool AddPlacedAction(TFunctionRef<void(IActionBuilder&)> InBuild, EPlacedSourceType InSourceType) = 0;

	/**
	 * Records that a person edited the asset without a generative model, describing what they did.
	 *
	 * For edits that no more specific action covers. Nothing in the metadata is validated against what actually changed,
	 * so all of it is only as trustworthy as whoever signs the manifest it ends up in.
	 *
	 * Names no ingredients, deliberately. An edit that consumed another asset is a placement and an edit, and the
	 * placement is what a reader is entitled to expect - so bringing an asset in goes through AddPlacedAction rather than
	 * being mentioned in passing here.
	 *
	 * @param InBuild Describes the edit. Saying nothing records that the asset was edited and nothing further.
	 * @param InEditType Whether a person did the work or an algorithm they set going did it.
	 * @return Whether the action was recorded. The reason for a failure is already logged.
	 */
	virtual bool AddEditByHuman(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, EHumanEditType InEditType) = 0;

	/**
	 * Records that a generative model edited the asset, along with what is disclosed about it.
	 *
	 * The disclosure and the prompt are arguments rather than something assembled beforehand, so that a generative claim
	 * cannot be made without them being asked for. Both are optional even so: a model we cannot identify is still a model,
	 * and an edit driven by something other than a prompt is still generative.
	 *
	 * @param InBuild Describes the edit. Names no ingredients, for the reason given on AddEditByHuman.
	 * @param InEditType How much of the result the model produced.
	 * @param InDisclosure Which model, and how closely a person watched it. Several actions disclosing the same thing
	 * share one record rather than repeating it.
	 * @param InPrompt What the user asked for, recorded as an input the edit consumed. Whether it is published or stored
	 * in a backend at signing depends on its sensitivity and the project settings.
	 * @return Whether the action was recorded. The reason for a failure is already logged.
	 */
	virtual bool AddEditByAI(
		TFunctionRef<void(IActionMetaDataBuilder&)> InBuild,
		EGenerativeEditType InEditType,
		TOptional<FAIUsageDisclosure> InDisclosure = {},
		TOptional<FPromptArgs> InPrompt = {}
		) = 0;

	/**
	 * Transitional: lets call sites passing an FPrompt compile until they move to FPromptArgs. The prompt is Neutral.
	 * No default on InPrompt, so that AddEditByAI(Build, EditType) still means the overload above.
	 */
	bool AddEditByAI(
		TFunctionRef<void(IActionMetaDataBuilder&)> InBuild,
		EGenerativeEditType InEditType,
		TOptional<FAIUsageDisclosure> InDisclosure,
		TOptional<FPrompt> InPrompt
		)
	{
		const TOptional<FPromptArgs> Args = InPrompt ? TOptional<FPromptArgs>(FPromptArgs(MoveTemp(*InPrompt))) : TOptional<FPromptArgs>();
		return AddEditByAI(InBuild, InEditType, MoveTemp(InDisclosure), Args);
	}

	/**
	 * Brings what the manifest says the asset is in line with what it actually is, e.g. after a rename, so a reader
	 * holding the manifest can say what produced it. Reconciles rather than sets: it works out for itself whether the
	 * value is news. When it is, and TrackPathChangeAsAction is set, an action is recorded too - since a changed path
	 * also rewrote the package and broke the hash binding, that action is an edit, unlike stating the asset's identity
	 * on its own.
	 *
	 * Call it whenever the asset is saved, signed or read rather than once; what a signed manifest carries is whatever
	 * was last recorded before signing.
	 *
	 * @param InAssetInfo What the asset is now. Passing the same value twice in a row is cheap: it comes back as
	 * NoChange rather than being recorded again.
	 * @return NoChange when InAssetInfo already matched what was recorded, Recorded when it did not and now does, or
	 * Failed - with the reason already logged.
	 */
	virtual EUpdateAssetInfoResult UpdateUnrealAssetInfo(
		const FUnrealAssetInfo& InAssetInfo,
		EUpdateAssetInfoFlags InFlags = EUpdateAssetInfoFlags::Default
		) = 0;

	/**
	 * Sets the image a viewer shows for this asset, replacing whatever the manifest carried before.
	 *
	 * Showing what the asset looks like is not a claim about what it contains, so this is not an edit: an asset with
	 * nothing else outstanding still has nothing to sign afterwards. Like the information above, what reaches a signed
	 * manifest is whatever was last set before signing, so an asset that has changed appearance since needs telling again.
	 *
	 * The image is passed as bytes rather than as the asset, because reading a thumbnail out of an asset is Unreal's
	 * business and not something every provenance standard should have to know how to do.
	 *
	 * @param InImage The encoded image. Must outlive the call. Empty is a failure rather than a way to remove one, and so
	 * is an image over FProvenanceThumbnailSettings::MaxSizeInKilobytes - it is refused rather than trimmed.
	 * @param InMimeType What InImage is encoded as, e.g. "image/png" or "image/jpeg".
	 * @return Whether the thumbnail was recorded. The reason for a failure is already logged.
	 */
	virtual bool SetThumbnail(FMemoryView InImage, FStringView InMimeType) = 0;

	virtual ~IManifestBuilder() = default;
};
}
