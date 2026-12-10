// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/Format/EDigitalSourceTypeC2PA.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/History/Actions/RecordedActionData.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

namespace UE::AssetProvenance { struct FBaseActionData; }
namespace UE::AssetProvenance { struct FUnrealActionData; }

/**
 * Puts what a caller says about an action into a manifest, and reads it back out.
 *
 * Anything the standard has no field for goes under `parameters`, which is the only part of an action where arbitrary
 * data survives: the library drops unknown fields at the top level of an action silently, reporting success, whereas
 * parameters it does not recognise are carried through to the signature untouched. @see UnrealCustomData, which is
 * shared with ingredients.
 */
namespace UE::ProvenanceC2PA::ActionMetaData
{
/** Everything about an action that this layer decides rather than the caller, gathered so that one function writes an action. */
struct FActionContent
{
	/** Which action, e.g. c2pa.edited. The only part that is never optional. */
	FStringView ActionName;

	/**
	 * How the work was performed, as the action's digitalSourceType.
	 *
	 * Unset writes no field, which is the right answer wherever there is no generative involvement to disclose rather than
	 * a way of saying there was none.
	 */
	TOptional<EDigitalSourceTypeC2PA> SourceType;

	/**
	 * The ingredients this action acted on, by the label they were added to the builder under.
	 *
	 * Written as the library's own `ingredientIds`, which only exists until signing: claim build swaps it for the
	 * specification's `parameters.ingredients` array of hashed URIs. Nothing here could write those directly - they are
	 * digests over the finished ingredient assertions, and those bytes do not exist until the claim is built. **A label
	 * naming no ingredient fails the signature** rather than being dropped.
	 */
	TConstArrayView<FString> IngredientIds;

	/** The label of the AI disclosure assertion describing this action, or empty when none does. @see Keys::Unreal::CustomData::AiDisclosureKey */
	FStringView AiDisclosureLabel;

	/**
	 * The labels of the external references holding the action's sensitive custom data, which the action data passed
	 * alongside must no longer carry. @see Keys::Unreal::CustomData::SensitiveDataLinkKey
	 */
	TConstArrayView<FString> SensitiveDataLabels;
};

/**
 * @return The action, ready to be serialized, or null if the data could not be written, with the reason already logged.
 *
 * Fields nothing was said about are left out rather than written empty, and an action with no parameters of any kind gets
 * no parameters object at all - an empty one reads as a claim that the action takes parameters.
 */
TSharedPtr<FJsonObject> MakeActionObject(const FActionContent& InContent, const FRecordedActionData& InActionData);

/**
 * @return What InAction says about itself that any manifest's action can say, whoever wrote it.
 *
 * How the work was performed is read separately. @see ReadDigitalSourceType.
 */
AssetProvenance::FBaseActionData ReadBaseFromAction(const FJsonObject& InAction);

/**
 * @return The above, plus the tags and custom data an Unreal manifest additionally carries.
 *
 * Parameters this does not recognise are ignored, which is what keeps the standard's own and those belonging to a
 * particular Unreal action out of a caller's custom data. One unreadable entry is skipped rather than failing the read,
 * because the rest of the action is still worth having.
 *
 * Reading this off a manifest another tool wrote is not wrong, only pointless: the keys it looks under are ours.
 */
AssetProvenance::FUnrealActionData ReadUnrealFromAction(const FJsonObject& InAction);

/**
 * @return How the work InAction records was performed, or unset if the action states nothing at all.
 *
 * An IRI this build does not model comes back as Other rather than as unset, so that "says nothing" stays distinguishable
 * from "says something unfamiliar". Both are ordinary when reading a manifest another tool wrote.
 */
TOptional<EDigitalSourceTypeC2PA> ReadDigitalSourceType(const FJsonObject& InAction);

/**
 * @return The assertion labels of the ingredients InAction names, in the order it names them.
 *
 * Reads `parameters.ingredients`, which is what the `ingredientIds` written above becomes once a claim has been built:
 * an array of hashed URIs into this manifest's assertions, with the identifiers gone. The label is the last segment of
 * each URI, and matching it against an ingredient's own is exact rather than positional - a read ingredient carries the
 * label of the assertion it came from. @see IngredientMetaData::FindIngredientByAssertionLabel
 *
 * Empty for an action that names none, which is every action but a placement and a generative one.
 */
TArray<FString> ReadIngredientAssertionLabels(const FJsonObject& InAction);

/**
 * @return The label of the AI disclosure assertion describing InAction, or empty if it names none.
 *
 * @see Keys::Unreal::CustomData::AiDisclosureKey, which is where it is written and why it is a label rather than the reference
 * the specification defines for the purpose.
 */
FString ReadAiDisclosureLabel(const FJsonObject& InAction);
}

#endif // WITH_C2PA
