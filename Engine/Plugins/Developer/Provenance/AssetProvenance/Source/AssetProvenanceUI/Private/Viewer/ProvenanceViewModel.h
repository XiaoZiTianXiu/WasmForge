// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Describe/ProvenanceDescribeUtils.h"
#include "HAL/Platform.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

class FEngineVersion;

namespace UE::AssetProvenance
{
class IProvenanceReader;
}

namespace UE::AssetProvenanceUI
{
/**
 * Which of a store's manifests are versions of the asset itself, in the order they were produced, and which arrived with
 * its ingredients. Index order means nothing on its own (@see IProvenanceReader::GetGenericManifestReader), so this is
 * what the viewer lays its timeline out from.
 */
struct FProvenanceTimeline
{
	/** False when no manifest is named active, or the active index is out of range. */
	bool bHasHistory = false;

	/** Manifest indices of the asset's own versions: active first, then each parent in turn. */
	TArray<int32> VersionsNewestFirst;

	/** Every other manifest index, ascending. */
	TArray<int32> FromIngredients;
};

/** One manifest as the viewer shows it. */
struct FProvenanceManifestView
{
	FText Heading;

	/** False when the manifest could not be read, in which case Heading says so and nothing else is shown. */
	bool bIsReadable = true;

	TArray<ProvenanceDescribeUtils::FActionText> Actions;

	TArray<FString> Disclosures;
};

/** Everything the viewer shows about one asset's provenance, ready to be laid out. */
struct FProvenanceView
{
	FText AssetName;
	FText AssetPath;
	FText Summary;
	bool bRecordsGenerativeAI = false;
	bool bHasManifests = false;

	/** @see FProvenanceTimeline::bHasHistory */
	bool bHasHistory = false;

	/** The asset's own versions, newest first. */
	TArray<FProvenanceManifestView> Versions;

	/** Manifests that arrived with ingredients, which are not versions of this asset. */
	TArray<FProvenanceManifestView> FromIngredients;
};
}

namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils
{
/**
 * Walks the parent chain from the active manifest. Stops at a manifest with no parent, at an out-of-range parent, or at
 * one already visited, so a malformed store still yields a finite timeline.
 */
FProvenanceTimeline BuildProvenanceTimeline(const AssetProvenance::IProvenanceReader& InReader);

/**
 * @param InNumber The version's position in the chain, the oldest being 1.
 * @param InContinuesNumber The position of the version it continues, or INDEX_NONE if it has no parent.
 */
FText MakeVersionHeading(int32 InNumber, bool bInIsWorkInProgress, bool bInIsUnreal, const TOptional<FEngineVersion>& InEngineVersion, int32 InContinuesNumber);

/** @return What the viewer calls an action of InActionType. */
FText GetActionKindText(AssetProvenance::EProvenanceActionType InActionType);

FText MakeIngredientManifestHeading(const FString& InDisplayName, bool bInIsUnreal);

/** @return The standard, the number of versions, and the number of ingredient manifests where there are any. */
FText MakeSummary(FName InStandard, int32 InNumVersions, int32 InNumFromIngredients);

FProvenanceView BuildProvenanceView(const FString& InAssetName, const FString& InAssetPath, FName InStandard, const AssetProvenance::IProvenanceReader& InReader);
}
