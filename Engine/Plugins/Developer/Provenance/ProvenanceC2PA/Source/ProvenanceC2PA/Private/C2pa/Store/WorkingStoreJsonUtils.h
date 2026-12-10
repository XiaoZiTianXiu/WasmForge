// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/**
 * Navigates and edits the JSON a manifest store reads back as.
 *
 * Shared rather than parsed at each site so that the parts of the code answering different questions about a store
 * cannot end up disagreeing about which manifest they are answering for.
 */
namespace UE::ProvenanceC2PA::WorkingStoreJsonUtils
{
/**
 * @return The store parsed, or null with the reason already logged.
 *
 * Separate from the navigation below because a store is parsed once and asked many things. @see
 * WorkingStoreUtils::ReadStore, which is what most callers should reach for.
 */
TSharedPtr<FJsonObject> ParseStore(const FString& InStoreJson);

/**
 * @return The label the store names as its active manifest, or empty if it names none.
 *
 * That is the version being built: the one that describes the asset as it is now and that every unsigned edit goes
 * into. Every version behind it is a sibling in the same store, linked to by this one's ingredients.
 */
FString FindActiveManifestLabel(const FJsonObject& InStore);

/** @return The manifest the store names as active, or null if it names none or does not hold it, with the reason logged. */
TSharedPtr<FJsonObject> FindActiveManifest(const FJsonObject& InStore);

/** One manifest out of a store, with the label the store files it under. Ingredients name a manifest by that label. */
struct FStoreManifestC2PA
{
	FString Label;

	TSharedRef<FJsonObject> Manifest;
};

/**
 * @return Every manifest the store holds, ordered by label, and empty if it holds none.
 *
 * These are the versions of the asset. All but one were signed by whoever produced them; the exception is the one the
 * store names as active, which is still being built. Telling them apart means matching against FindActiveManifestLabel.
 *
 * Ordered by label for presentation and nothing else. A store is really a graph - each manifest's ingredients name the
 * version it came from - so provenance order would mean walking that from the active manifest. Sorting by label instead
 * keeps every manifest in the list, including any the active one cannot reach, and keeps the order the same between
 * runs. Indexing into it needs that: `manifests` is read into a map, whose own order is a hash order.
 */
TArray<FStoreManifestC2PA> FindAllManifests(const FJsonObject& InStore);


/**
 * @return The assertion labelled InLabel, or null if the manifest holds none.
 *
 * InLabel is the label as the specification writes it, __N suffix and all, whichever way the manifest in hand happens to
 * spell an instance number. That is the form an action references an assertion by, so it is the form to ask with.
 */
TSharedPtr<FJsonObject> FindAssertion(const FJsonObject& InManifest, FStringView InLabel);

/**
 * @return The body of every assertion whose label starts with InLabelPrefix, in the order the manifest holds them.
 *
 * For the kinds a manifest may hold several of, where each repeat takes an __N suffix and a caller wants all of them
 * rather than one it can name. Assertions carrying no body are skipped rather than reported as empty ones.
 */
TArray<TSharedPtr<FJsonObject>> FindAssertionBodies(const FJsonObject& InManifest, FStringView InLabelPrefix);

/**
 * @return The actions each of the manifest's action assertions holds, in the order the manifest holds them, and empty
 * if it records no actions at all.
 *
 * One entry per assertion rather than one flat list, because that is the shape the standard permits and flattening would
 * throw away a distinction a caller might want. Which assertion an action was found in carries no meaning of its own.
 */
TArray<TArray<TSharedPtr<FJsonObject>>> FindActionSections(const FJsonObject& InManifest);

/**
 * Points the definition at the image a viewer should show for the asset, replacing whatever it pointed at before.
 *
 * A reference rather than the bytes: the definition can only name a resource, and the bytes have to be registered on the
 * builder separately. @see ManifestFromHistory, which does both.
 *
 * @param InIdentifier Names the builder resource holding the image. Signing resolves it into the assertion's JUMBF URI,
 * so it never reaches the signed manifest.
 */
void SetThumbnailRef(FJsonObject& InOutDefinition, FStringView InMimeType, FStringView InIdentifier);

/**
 * @return The claim generator entry named InName, or null if the manifest names no such generator.
 *
 * Matched by name because the library adds an entry of its own for every manifest it builds, so the array holds more
 * than whoever built the manifest put there.
 */
TSharedPtr<FJsonObject> FindClaimGeneratorInfo(const FJsonObject& InManifest, FStringView InName);
}
