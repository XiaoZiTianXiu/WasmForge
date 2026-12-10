// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "ArchivedIngredient.generated.h"

/**
 * An ingredient captured when its bytes existed, waiting for a manifest to be built around it.
 *
 * This is the half of a deferred history that cannot itself be deferred. Nothing about an ingredient is hashed when it
 * is added, but everything the library *learns* about it is read from the stream at that moment - its format, its
 * instance id, whatever manifest it carries, its thumbnail, its certificate status - and none of that can be redone once
 * Unreal has converted the bytes into its own format or the file has moved. So the bytes become an archive at record
 * time, and the archive is what waits.
 *
 * An archive made this way is self-contained: writing it builds a claim, which resolves any resource the ingredient
 * pointed at and materialises those bytes inside it. Measured - @see the DeferTest spike's README.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_ArchivedIngredient
{
	GENERATED_BODY()

	/**
	 * The identifier the caller gave this ingredient, and how actions name it.
	 *
	 * Unique within one history. Filled in with something generated where the caller wanted a one-off, in which case
	 * nothing outside can name it. This is also the label written into the ingredient JSON, so it is one identity end to
	 * end rather than an index that means nothing in the resulting manifest.
	 */
	UPROPERTY()
	FString ID;

	/** What a viewer shows. A different job from the ID above: one is read by people, the other by the claim builder. */
	UPROPERTY()
	FString Label;

	/** Free text the caller attached. Empty where they attached none. */
	UPROPERTY()
	FString Description;

	UPROPERTY()
	TArray<FName> Tags;

	/** What the caller attached, exported when they attached it. @see FProvenanceC2PA_RecordedActionData::CustomData. */
	UPROPERTY()
	TMap<FString, FString> CustomData;

	/** @see FProvenanceC2PA_RecordedActionData::SensitiveCustomDataIds */
	UPROPERTY()
	TSet<FString> SensitiveCustomDataIds;

	/** What c2pa_builder_write_ingredient_archive produced. Empty means the capture failed and nothing may use this. */
	UPROPERTY()
	TArray<uint8> Archive;
};

namespace UE::ProvenanceC2PA
{
using FArchivedIngredient = FProvenanceC2PA_ArchivedIngredient;
}
