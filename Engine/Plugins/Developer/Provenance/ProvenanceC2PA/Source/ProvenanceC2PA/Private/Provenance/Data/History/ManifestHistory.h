// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Misc/Guid.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/ManifestMetaData.h"
#include "Provenance/Data/History/RecordedDisclosure.h"
#include "UObject/ObjectMacros.h"

#include "ManifestHistory.generated.h"

/**
 * Everything recorded about an asset that no signature covers yet.
 *
 * The whole point of the design this belongs to: nothing here has been handed to the C2PA library, so nothing here has
 * been through an archive round trip. A round trip is what relabels ingredients after the assertions they came from,
 * demotes a created assertion to gathered, and accrues an archive-metadata assertion per pass - so a store mutated as
 * edits happen has to repair itself on every write, in the same call that writes. Recorded data has nothing to repair.
 *
 * A signature **clears this** and replaces the parent ingredient archive beside it with a successor describing what was
 * just signed. So "is anything unsigned" is a question about Actions being non-empty, rather than something inferred
 * from the shape of a store - which is the single largest correctness win of the change.
 *
 * MetaData is not cleared by a signature. @see FProvenanceC2PA_ManifestMetaData and CopyRetainedSuccessorInfo.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_ManifestHistory
{
	GENERATED_BODY()

	/** What was recorded, in the order it was recorded. @see FRecordedAction for how that order relates to a manifest's. */
	UPROPERTY()
	TArray<FProvenanceC2PA_RecordedAction> Actions;

	/**
	 * Every ingredient any action names, captured when its bytes existed.
	 *
	 * Actions refer to these by ID rather than by position, so this can be appended to without renumbering anything.
	 */
	UPROPERTY()
	TArray<FProvenanceC2PA_ArchivedIngredient> Ingredients;

	/**
	 * The distinct disclosures the recorded actions point at, by position.
	 *
	 * Deduplicated on record: two disclosures that compare equal are one record, and its position decides both the
	 * assertion's instance number and the label an action names it by.
	 */
	UPROPERTY()
	TArray<FProvenanceC2PA_RecordedDisclosure> Disclosures;

	/** Which asset this is and what it looks like. Survives a signature; @see FProvenanceC2PA_ManifestMetaData. */
	UPROPERTY()
	FProvenanceC2PA_ManifestMetaData MetaData;

	/**
	 * Renewed whenever an action or an ingredient is recorded. Record only through HistoryRecordUtils, which renews it.
	 * Not saved, so a loaded history gets a new one. Copies share it. @see AssetProvenance::FSensitiveDataCollection::HistoryVersion
	 */
	FGuid Version = FGuid::NewGuid();

	/** Copies only what a signature carries forward from a predecessor's history into its successor's. */
	static void CopyRetainedSuccessorInfo(FProvenanceC2PA_ManifestHistory& OutSuccessor, const FProvenanceC2PA_ManifestHistory& InPredecessor);
};

namespace UE::ProvenanceC2PA
{
using FManifestHistory = FProvenanceC2PA_ManifestHistory;
}
