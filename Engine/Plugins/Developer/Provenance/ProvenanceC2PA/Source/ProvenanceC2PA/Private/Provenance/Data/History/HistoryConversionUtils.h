// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/Actions/RecordedActionData.h"
#include "Provenance/Data/History/RecordedDisclosure.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"

/**
 * The one boundary between what a caller says and what the history holds.
 *
 * Three of the public structs cannot be serialized as they stand - they hold TOptionals, which are not UPROPERTY types -
 * so the history mirrors them and converts here. The *vocabularies* need no conversion at all: the public enums are
 * reflected in place, so a recorded action carries the very same value a caller passed in.
 *
 * ToRecorded goes in, ToPublic comes back out. Overloaded on the type rather than named per struct: which direction a
 * call goes is the thing worth reading, and the types say the rest.
 */
namespace UE::ProvenanceC2PA::HistoryConversionUtils
{
FRecordedDisclosure ToRecorded(const AssetProvenance::FAIUsageDisclosure& InDisclosure);
AssetProvenance::FAIUsageDisclosure ToPublic(const FRecordedDisclosure& InDisclosure);

/** @param InSensitiveCustomDataIds Keys of InActionData.CustomData the caller marked sensitive. */
FRecordedActionData ToRecorded(const AssetProvenance::FUnrealActionData& InActionData, const TSet<FString>& InSensitiveCustomDataIds);

/** The recording marks are not handed back: the project settings and the analyzer may still add to them at signing. */
AssetProvenance::FUnrealActionData ToPublic(const FRecordedActionData& InActionData);

/**
 * @param InSensitiveCustomDataIds Keys of InIngredientData.CustomData the caller marked sensitive.
 * @param InArchive What c2pa_builder_write_ingredient_archive produced for this ingredient. Moved from.
 *
 * The bytes are not part of what a caller said, which is why they arrive separately rather than being looked up: the
 * caller describes the ingredient, and capturing it is what produces the archive.
 */
FArchivedIngredient ToRecorded(
	const AssetProvenance::FUnrealIngredientData& InIngredientData, const TSet<FString>& InSensitiveCustomDataIds, TArray<uint8>&& InArchive
	);
AssetProvenance::FUnrealIngredientData ToPublic(const FArchivedIngredient& InIngredient);
}
