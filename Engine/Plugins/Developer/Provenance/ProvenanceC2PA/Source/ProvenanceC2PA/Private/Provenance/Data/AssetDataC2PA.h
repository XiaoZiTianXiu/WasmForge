// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "UObject/ObjectMacros.h"
#include "AssetDataC2PA.generated.h"

/**
 * Holds the state that can be loaded by IProvenanceStandard::LoadProvenanceData.
 *
 * Two fields, split by lifecycle rather than by kind: a signature clears the history and replaces the parent, so
 * folding one into the other would make clearing mean "clear everything except one entry".
 *
 * @see AssetDataSerializationUtils, which owns the envelope these travel in.
 */
USTRUCT()
struct FAssetDataC2PA
{
	GENERATED_BODY()

	/** Everything recorded that has not been signed, yet. Nothing in it has been handed to the C2PA library. */
	UPROPERTY()
	FProvenanceC2PA_ManifestHistory History;

	/**
	 * A single-ingredient archive describing the version this asset's next manifest continues, and empty where there is
	 * none.
	 *
	 * **Empty is a legitimate state**, not a failure: an asset authored in Unreal has no parent until its first
	 * signature. Whether this asset has anything worth signing is a question about History, not about this field.
	 *
	 * Written at two moments and only two. At import, from the imported file's own bytes, because adding them as an
	 * ingredient validates whatever manifest they carried and reads their identifiers and thumbnail, none of which can
	 * be redone once Unreal has converted them. And at each signature, from the host file just signed together with the
	 * manifest bound to it - which cannot be prepared in advance, since neither exists until mid-signature.
	 *
	 * **It means two different things either side of the first signature.** After an import it describes the source
	 * file; only after a signature does it describe this asset. Handing the import's archive to a consumer would tell it
	 * that it is composed of the original file rather than of Unreal's converted version of it, so capture is legal only
	 * while History is empty - which is exactly when this describes this asset.
	 *
	 * **Ingredient input, never builder state.** Handed to c2pa_builder_add_ingredient_from_stream on a builder that
	 * already carries the definition. Restoring it with c2pa_builder_with_archive instead loses it outright: applying a
	 * definition afterwards replaces the definition whole, and the ingredients live inside it.
	 *
	 * To show a user what came before, read these bytes with c2pa_reader_with_stream as "application/c2pa" and with
	 * verification off. It reads as two manifests: the parent's own, carried inside it, and the archive's own
	 * placeholder claim, which is the active one and means nothing.
	 */
	UPROPERTY()
	TArray<uint8> ParentIngredientArchive;
};
