// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/GenericIngredientData.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FJsonObject;

/**
 * Puts what a caller says about an ingredient into a manifest, and reads it back out.
 *
 * The ingredient counterpart to ActionMetaData, and the same shape of problem: everything outside the standard goes under
 * `metadata`, which is the ingredient's equivalent of an action's `parameters` and the only place on an ingredient where
 * a key the library does not recognise survives to a signature. A custom key written beside `relationship` instead is
 * dropped in silence with the call still reporting success.
 *
 * Note that the casing is mixed within one ingredient, and not by our choice: the ingredient's own fields are snake_case
 * while the metadata's standard fields are camelCase.
 */
namespace UE::ProvenanceC2PA::IngredientMetaData
{
/**
 * @return InId as the ingredient's `label`, prefixed so that it cannot name an ingredient this plugin generated.
 *
 * Every caller-supplied identifier goes through this on its way into a manifest - as an ingredient's label, and as an
 * entry of an action's `ingredientIds`. The two have to agree, since that is what the claim builder resolves one
 * against the other. The names generated here, the parent and each prompt, are written bare.
 *
 * @see Keys::Unreal::Ingredients::CallerLabelPrefix for why the caller's side is the side that moves.
 */
FString MakeCallerIngredientLabel(FStringView InId);

/**
 * @return The ingredient, ready to be serialized, or null if it could not be written, with the reason already logged.
 *
 * Fields left empty are omitted rather than written blank.
 *
 * @param InId Becomes the ingredient's `label` by way of MakeCallerIngredientLabel, which is what an action's
 * `ingredientIds` resolves against, and is mirrored unprefixed into the metadata so that the caller's own name survives
 * the store being archived and restored. Note the inversion: the identifier becomes the label, and the label below
 * becomes the title.
 * @param InLabel The `title`, which is what a viewer shows a person. Nothing guarantees it is unique.
 * @param InDescription Free text, displayed rather than parsed.
 * @param InTags Unreal's own labels for the ingredient, written under its namespaced metadata key. They mean nothing
 * to the provenance standard and are read back only by Unreal.
 * @param InCustomDataText What the caller attached, exported when they attached it. Written as it stands, so nothing
 * here resolves a struct. @see ActionCustomData::ToPayloadText.
 * @param InRelationship Follows from the action that will name the ingredient rather than from anything the caller said,
 * which is what keeps an ingredient from claiming one thing while the action naming it means another.
 * @param InSensitiveDataLabels The labels of the external references holding the ingredient's sensitive custom data,
 * which InCustomDataText must no longer carry. @see Keys::Unreal::CustomData::SensitiveDataLinkKey
 */
TSharedPtr<FJsonObject> MakeIngredientObject(
	FStringView InId,
	FStringView InLabel,
	FStringView InDescription,
	TConstArrayView<FName> InTags,
	const TMap<FString, FString>& InCustomDataText,
	EIngredientRelationshipC2PA InRelationship,
	TConstArrayView<FString> InSensitiveDataLabels = {}
	);

/**
 * @return An ingredient whose content *is* a prompt, pointed at the resource holding its text.
 *
 * The prompt's text is not a field of the ingredient. It goes in an embedded data assertion of its own, which the
 * ingredient's `data` names by a hashed URI - and **the library computes that hash for us** at claim build, from the
 * resource this points at. Nothing here supplies one, and the `alg` and `hash` fields a resource reference also has are
 * only ever filled in when reading.
 *
 * The type is stated on the ingredient rather than on the data reference. Both are legal, but on a v2 claim the branch
 * that builds the embedded data assertion has nowhere to put a data reference's types, so that placement is dropped in
 * silence - and the ingredient's own survives redaction of the text, which lets a reader still see that a prompt was used
 * without being shown it.
 *
 * @param InId Becomes the ingredient's label and its recorded identifier, so that the action consuming the prompt can
 * name it and go on resolving after the store has been archived and restored.
 * @param InResourceId Names the builder resource holding the prompt's bytes. Must already be registered, or claim build
 * fails on a resource it cannot find rather than at the point the mistake was made.
 */
TSharedRef<FJsonObject> MakePromptIngredientObject(FStringView InId, FStringView InResourceId);

/**
 * @return A prompt ingredient as above, for a sensitive prompt: no `data`, and the label of the external reference
 * holding the prompt in its metadata. @see Keys::Unreal::CustomData::SensitiveDataLinkKey
 */
TSharedRef<FJsonObject> MakeSensitivePromptIngredientObject(FStringView InId, const FString& InReferenceLabel);

/**
 * @return The identifier the ingredient was recorded under, or empty if it carries none.
 *
 * Falls back to the ingredient's `label`, which means two different things depending on where the ingredient came from.
 * In a definition it is the identifier a caller chose. In a manifest read back out of a store it is the **assertion**
 * label the library filled in, e.g. c2pa.ingredient.v3__1 - which is still an answer, and the only one available for an
 * ingredient recorded by something other than Unreal.
 */
FString ReadIngredientId(const FJsonObject& InIngredient);

/**
 * @return Everything the ingredient records that FUnrealIngredientData can hold.
 *
 * For reading a manifest of ours back. Its identifier, the name a viewer shows, the free text, and the tags and custom
 * data out of its metadata - which is where they were written, and where nothing read them from until now.
 *
 * Says nothing about the relationship, matching what a caller may record. @see ReadGenericIngredientData for the read
 * that does, and EIngredientRelationship for why only one of the two carries it.
 */
AssetProvenance::FUnrealIngredientData ReadUnrealIngredientData(const FJsonObject& InIngredient);

/**
 * @return What the ingredient records that the standard defines, which is all there is to read off another tool's manifest.
 *
 * Includes the relationship, and covers the whole vocabulary rather than the two values that can be written: a manifest
 * read back states parentOf, and one written elsewhere may state something this build has never heard of.
 */
AssetProvenance::FGenericIngredientData ReadGenericIngredientData(const FJsonObject& InIngredient);

/**
 * @return The ingredient whose assertion InLabel names, or null if the manifest holds none.
 *
 * How an action's reference is followed. A read ingredient carries the label of the assertion it came from, so this is
 * an exact match rather than a guess at which position in the list a URI meant.
 *
 * Only meaningful on a manifest read out of a store. In a definition the field holds a caller's identifier instead.
 */
TSharedPtr<FJsonObject> FindIngredientByAssertionLabel(const FJsonObject& InManifest, FStringView InAssertionLabel);

/** @return Whether the ingredient is a prompt rather than one of the other things fed to a model. */
bool IsPromptIngredient(const FJsonObject& InIngredient);

/**
 * @return Whether the ingredient says it relates to the asset the way InRelationship does.
 *
 * What separates what an action *placed* from what it *fed to a model*, and the only thing that can: an action naming an
 * ingredient says nothing about which of the two it was, and one generative action can do both.
 */
bool HasRelationship(const FJsonObject& InIngredient, EIngredientRelationshipC2PA InRelationship);

/**
 * @return The URI naming where the ingredient's own content is held, or empty if it holds none inline.
 *
 * A prompt's text lives in an assertion of its own rather than in the ingredient, so reading it means resolving this
 * against the store the ingredient came from. @see WorkingStoreUtils::ReadStoreResource
 */
FString ReadDataResourceUri(const FJsonObject& InIngredient);
}

#endif // WITH_C2PA
