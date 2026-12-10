// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/ReadManifestsC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "Provenance/Read/Json/GenericManifestJsonReaderC2PA.h"
#include "Provenance/Read/Json/UnrealManifestJsonReaderC2PA.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::ReadManifestsDetail
{
/**
 * @return Whether Unreal produced the manifest, and so whether what it records follows conventions of ours.
 *
 * Decided by the claim generator, which every manifest names and which is the one thing a manifest is obliged to say
 * about what wrote it. Not by looking for a key of ours: a manifest of ours that happens to record nothing but a
 * conversion carries none, and is still ours.
 */
static bool IsUnrealGenerated(const TSharedPtr<FJsonObject>& InManifest)
{
	return InManifest
		&& WorkingStoreJsonUtils::FindClaimGeneratorInfo(*InManifest, Keys::Unreal::ClaimGeneratorName).IsValid();
}

/** @return Which of InLabels the store names as its current version, or INDEX_NONE. */
static int32 FindActiveManifestIndex(const FJsonObject& InStore, const TArray<FString>& InLabels)
{
	const FString ActiveLabel = WorkingStoreJsonUtils::FindActiveManifestLabel(InStore);
	if (ActiveLabel.IsEmpty())
	{
		return INDEX_NONE;
	}

	const int32 Index = ReadManifests::FindManifestIndex(InLabels, ActiveLabel);
	if (Index == INDEX_NONE)
	{
		// The store names a current version it does not itself hold, so it is malformed. Worth reporting: everything it
		// does hold is history with nothing to be history relative to.
		UE_LOGF(LogProvenanceC2PA, Warning, "This provenance names '%ls' as its current version, which it does not hold.", *ActiveLabel);
	}

	return Index;
}
}

namespace UE::ProvenanceC2PA::ReadManifests
{
FReadManifestsC2PA BuildManifests(TSharedPtr<FJsonObject> InStore, const FManifestStoreSourceC2PA& InSource)
{
	FReadManifestsC2PA Built;
	Built.Store = MoveTemp(InStore);
	if (!Built.Store)
	{
		return Built;
	}

	const TArray<WorkingStoreJsonUtils::FStoreManifestC2PA> AllManifests = WorkingStoreJsonUtils::FindAllManifests(*Built.Store);
	Built.GenericReaders.Reserve(AllManifests.Num());
	Built.UnrealReaders.Reserve(AllManifests.Num());
	Built.Labels.Reserve(AllManifests.Num());
	for (const WorkingStoreJsonUtils::FStoreManifestC2PA& StoreManifest : AllManifests)
	{
		Built.GenericReaders.Add(MakeUnique<FGenericManifestJsonReaderC2PA>(StoreManifest.Manifest));

		// Decided once here rather than asked of every call, and decided by the claim generator: a manifest naming Unreal
		// as what produced it is the only one whose conventions the Unreal reader can rely on.
		Built.UnrealReaders.Add(ReadManifestsDetail::IsUnrealGenerated(StoreManifest.Manifest)
			? MakeUnique<FUnrealManifestJsonReaderC2PA>(StoreManifest.Manifest, InSource)
			: nullptr);

		Built.Labels.Add(StoreManifest.Label);
	}

	// After the labels, so that the indices they produce address the list that now exists.
	Built.ParentIndices.Reserve(AllManifests.Num());
	for (const WorkingStoreJsonUtils::FStoreManifestC2PA& StoreManifest : AllManifests)
	{
		const FString ParentLabel = ReadManifests::FindParentManifestLabel(*StoreManifest.Manifest);
		Built.ParentIndices.Add(ReadManifests::FindManifestIndex(Built.Labels, ParentLabel));
	}

	Built.ActiveIndex = ReadManifestsDetail::FindActiveManifestIndex(*Built.Store, Built.Labels);
	return Built;
}

int32 FindManifestIndex(const TArray<FString>& InLabels, const FString& InLabel)
{
	if (InLabel.IsEmpty())
	{
		return INDEX_NONE;
	}

	return InLabels.IndexOfByPredicate([&InLabel](const FString& InCandidate)
	{
		return InCandidate.Equals(InLabel, ESearchCase::CaseSensitive);
	});
}

FString FindParentManifestLabel(const FJsonObject& InManifest)
{
	const TArray<TSharedPtr<FJsonValue>>* Ingredients = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("ingredients"), Ingredients))
	{
		return FString();
	}

	for (const TSharedPtr<FJsonValue>& Ingredient : *Ingredients)
	{
		const TSharedPtr<FJsonObject>* IngredientObject = nullptr;
		FString Relationship;
		if (!Ingredient || !Ingredient->TryGetObject(IngredientObject)
			|| !(*IngredientObject)->TryGetStringField(TEXT("relationship"), Relationship)
			|| !Relationship.Equals(Keys::Standard::Ingredients::ParentRelationship, ESearchCase::CaseSensitive))
		{
			continue;
		}

		// Empty where the parent carried no manifest of its own, which is an ingredient we know of but no version we hold.
		FString ParentLabel;
		(*IngredientObject)->TryGetStringField(TEXT("active_manifest"), ParentLabel);
		return ParentLabel;
	}

	return FString();
}
}

#endif // WITH_C2PA
