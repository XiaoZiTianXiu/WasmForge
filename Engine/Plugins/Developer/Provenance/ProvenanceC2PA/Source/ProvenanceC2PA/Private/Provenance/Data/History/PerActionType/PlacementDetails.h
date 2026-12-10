// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"
#include "UObject/ObjectMacros.h"

#include "PlacementDetails.generated.h"

/**
 * What bringing something into the asset recorded beyond the common action data.
 *
 * One record per group of ingredients that arrived together rather than one per ingredient, which is what the public
 * API's single callback expresses.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_PlacementDetails
{
	GENERATED_BODY()

	/**
	 * Whether a model did the placing.
	 *
	 * Human reaches a manifest as no field at all, which is the inverse of how it is recorded here - and is why a
	 * placement read back off a manifest that states nothing reads as Human.
	 */
	UPROPERTY()
	EAssetProvenance_PlacedSourceType SourceType = EAssetProvenance_PlacedSourceType::Human;

	/**
	 * IDs of what was placed, indexing FManifestHistory::Ingredients by name.
	 *
	 * Never empty: an action saying something was placed has to say what. An ID naming no ingredient fails the whole
	 * claim build rather than being dropped, which is why building checks these before it starts.
	 */
	UPROPERTY()
	TArray<FString> IngredientIds;
};

namespace UE::ProvenanceC2PA
{
using FPlacementDetails = FProvenanceC2PA_PlacementDetails;
}
