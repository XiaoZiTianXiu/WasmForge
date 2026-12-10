// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/History/Actions/ERecordedActionType.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"

struct FInstancedStruct;

namespace UE::AssetProvenance
{
struct FAIUsageDisclosure;
struct FUnrealActionData;
}

/**
 * Appending to a history, shared by the two things that record into one.
 *
 * A manifest builder records edits into an asset that already has a history, and the standard records a creation into one
 * that is being started. Both amount to the same operations, so they live here rather than once in each.
 */
namespace UE::ProvenanceC2PA::HistoryRecordUtils
{
/**
 * @return Whether everything a caller attached to InActionData can reach a manifest, reporting the first thing that
 * cannot.
 *
 * Checked when the action is recorded rather than when the manifest is built, and that timing is the point. Building
 * used to happen inside the recording call, so a key a manifest could not carry failed the record as a side effect;
 * now it would not be noticed until the signature, by which time the action has been recorded and the caller has been
 * told it succeeded.
 *
 * The key completes a namespaced parameter in a signed manifest and the library validates none of it, so a malformed
 * one would be signed exactly as it stands.
 */
bool CanRecordActionData(const AssetProvenance::FUnrealActionData& InActionData);

/**
 * Appends one entry, which is all recording an action amounts to.
 * @param InSensitiveCustomDataIds Keys of InActionData.CustomData the caller marked sensitive. Empty for an action
 * recorded on the caller's behalf.
 */
void AppendAction(
	FManifestHistory& InOutHistory,
	ERecordedActionType InType,
	const AssetProvenance::FUnrealActionData& InActionData,
	const TSet<FString>& InSensitiveCustomDataIds,
	FInstancedStruct&& InDetails
	);

/** Appends InIngredients, which is all recording captured ingredients amounts to. Changes nothing for none. */
void AppendIngredients(FManifestHistory& InOutHistory, TArray<FArchivedIngredient>&& InIngredients);

/**
 * @return Where InDisclosure sits in the history, adding it if it is not already there.
 *
 * Two disclosures that compare equal are one record, because the specification makes a disclosure a statement about the
 * content rather than part of any one action. This is what used to require reading the store back to find out which
 * `__N` label was free; a position in an array answers it now, and cannot be wrong about it.
 */
int32 FindOrAddDisclosure(FManifestHistory& InOutHistory, const AssetProvenance::FAIUsageDisclosure& InDisclosure);
}
