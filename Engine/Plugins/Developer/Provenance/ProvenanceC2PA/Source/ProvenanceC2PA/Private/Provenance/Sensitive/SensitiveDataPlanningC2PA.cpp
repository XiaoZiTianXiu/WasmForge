// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveDataPlanningC2PA.h"

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Data/Sensitive/SensitiveManifestReference.h"
#include "Provenance/Interface/Sensitive/ISensitiveProvenanceRecords.h"
#include "Provenance/Sensitive/SensitiveHashUtilsC2PA.h"
#include "Provenance/Sensitive/SensitiveItemUtilsC2PA.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::SensitiveDataPlanningDetail
{
using FHandleSet = TSet<AssetProvenance::FSensitiveDataHandle>;

static FHandleSet GetCollectedHandles(const AssetProvenance::FSensitiveDataCollection* InCollection)
{
	return InCollection ? FHandleSet(InCollection->Handles) : FHandleSet();
}

/** @return Whether InItem is marked, made sensitive by the settings, or was collected. */
template<typename ItemType>
static bool IsSensitive(const ItemType& InItem, const FHandleSet& InCollected)
{
	return InItem.bIsSensitive || InCollected.Contains(InItem.Handle);
}

static int32 CountSensitive(const FSensitiveItemsC2PA& InItems, const FHandleSet& InCollected)
{
	int32 Count = 0;
	SensitiveItemUtils::ForEachItem(InItems, [&InCollected, &Count](const auto& InItem)
	{
		Count += IsSensitive(InItem, InCollected) ? 1 : 0;
		return true;
	});
	return Count;
}

static void AssignReference(
	FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_PromptC2PA& InItem, FSensitiveReferenceIndexC2PA InReferenceIndex
	)
{
	check(InReferenceIndex.IsValid());
	InOutPlan.Actions.FindOrAdd(InItem.ActionIndex).PromptReference = InReferenceIndex;
}

static void AssignReference(
	FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_ActionCustomDataC2PA& InItem, FSensitiveReferenceIndexC2PA InReferenceIndex
	)
{
	check(InReferenceIndex.IsValid());
	InOutPlan.Actions.FindOrAdd(InItem.ActionIndex).CustomDataReferences.Add(InItem.CustomDataId, InReferenceIndex);
}

static void AssignReference(
	FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_IngredientCustomDataC2PA& InItem, FSensitiveReferenceIndexC2PA InReferenceIndex
	)
{
	check(InReferenceIndex.IsValid());
	InOutPlan.Ingredients.FindOrAdd(InItem.IngredientIndex).CustomDataReferences.Add(InItem.CustomDataId, InReferenceIndex);
}

static void AssignDropped(FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_PromptC2PA& InItem)
{
	InOutPlan.Actions.FindOrAdd(InItem.ActionIndex).bDropPrompt = true;
}

static void AssignDropped(FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_ActionCustomDataC2PA& InItem)
{
	InOutPlan.Actions.FindOrAdd(InItem.ActionIndex).DroppedCustomDataIds.Add(InItem.CustomDataId);
}

static void AssignDropped(FSensitiveDataPlanC2PA& InOutPlan, const FSensitiveItem_IngredientCustomDataC2PA& InItem)
{
	InOutPlan.Ingredients.FindOrAdd(InItem.IngredientIndex).DroppedCustomDataIds.Add(InItem.CustomDataId);
}

/** @return The external reference to InItem, stored under InUrl and hashed as InHash. */
static FSensitiveReferenceC2PA MakeReference(
	const FSensitiveItem_PromptC2PA& InItem, const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, TArray<uint8> InHash
	)
{
	return FSensitiveReferenceC2PA{ .Kind = ESensitiveItemKindC2PA::Prompt, .Url = InUrl, .Hash = MoveTemp(InHash) };
}

/** @return The external reference to InItem, stored under InUrl and hashed as InHash. */
template<typename CustomDataItemType>
static FSensitiveReferenceC2PA MakeReference(
	const CustomDataItemType& InItem, const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, TArray<uint8> InHash
	)
{
	return FSensitiveReferenceC2PA{
		.Kind = ESensitiveItemKindC2PA::CustomData, .CustomDataId = InItem.CustomDataId, .Url = InUrl, .Hash = MoveTemp(InHash)
	};
}

static FSensitiveDataPlanC2PA MakeDroppingPlan(const FSensitiveItemsC2PA& InItems, const FHandleSet& InCollected)
{
	FSensitiveDataPlanC2PA Plan;
	SensitiveItemUtils::ForEachItem(InItems, [&Plan, &InCollected](const auto& InItem)
	{
		if (IsSensitive(InItem, InCollected))
		{
			AssignDropped(Plan, InItem);
		}
		return true;
	});
	return Plan;
}

static TOptional<AssetProvenance::FSensitiveManifestReference> FindStoredReference(
	const AssetProvenance::FSensitivitySignArgs& InSignArgs, const FHandleSet& InCollected, AssetProvenance::FSensitiveDataHandle InHandle
	)
{
	// Only collected handles were stored. The records may still answer for others, but that answer is not for this value.
	if (!InCollected.Contains(InHandle))
	{
		return {};
	}

	return InSignArgs.Records->GetReference(InHandle);
}

/** Adds an external reference for InItem if it is sensitive. @return Why it could not be added, or unset on success. */
template<typename ItemType>
static TOptional<ESensitiveDataPlanErrorC2PA> AddReference(
	FSensitiveDataPlanC2PA& InOutPlan,
	FEncryptionContext& InCryptoContext,
	const ItemType& InItem,
	const FHandleSet& InCollected,
	const AssetProvenance::FSensitivitySignArgs& InSignArgs
	)
{
	if (!IsSensitive(InItem, InCollected))
	{
		return {};
	}

	const TOptional<AssetProvenance::FSensitiveManifestReference> Stored = FindStoredReference(InSignArgs, InCollected, InItem.Handle);
	if (!Stored)
	{
		// Settings that changed since collecting also end up here: the values they add were never collected.
		UE_LOGF(LogProvenanceC2PA, Warning,
			"A sensitive value of the working manifest was not stored, so it was not signed. Collect and store the sensitive data again."
			);
		return ESensitiveDataPlanErrorC2PA::RecordMissing;
	}

	const bool bIsUrlTaken = InOutPlan.References.ContainsByPredicate([&Stored](const FSensitiveReferenceC2PA& InReference)
	{
		return InReference.Url == Stored->Url;
	});
	if (Stored->Url.Url.IsEmpty() || bIsUrlTaken)
	{
		UE_LOGF(LogProvenanceC2PA, Warning,
			"A sensitive value of the working manifest was stored under an empty URL, or one another value has, so it was not signed."
			);
		return ESensitiveDataPlanErrorC2PA::RecordMissing;
	}

	TOptional<TArray<uint8>> Hash = SensitiveHashUtils::Hash(InCryptoContext, Stored->Salt, SensitiveHashUtils::MakePayload(InItem.Text));
	if (!Hash)
	{
		return ESensitiveDataPlanErrorC2PA::GenericError;
	}

	const FSensitiveReferenceIndexC2PA ReferenceIndex{ InOutPlan.References.Add(MakeReference(InItem, Stored->Url, MoveTemp(*Hash))) };
	AssignReference(InOutPlan, InItem, ReferenceIndex);
	return {};
}

static TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> MakeReferencingPlan(
	const FSensitiveItemsC2PA& InItems, const FHandleSet& InCollected, const AssetProvenance::FSensitivitySignArgs& InSignArgs
	)
{
	const TUniquePtr<FEncryptionContext> CryptoContext = SensitiveHashUtils::CreateContext();
	if (!CryptoContext)
	{
		return MakeError(ESensitiveDataPlanErrorC2PA::GenericError);
	}

	FSensitiveDataPlanC2PA Plan;
	Plan.ContextData = InSignArgs.ContextData;

	TOptional<ESensitiveDataPlanErrorC2PA> Error;
	SensitiveItemUtils::ForEachItem(InItems, [&Plan, &CryptoContext, &InCollected, &InSignArgs, &Error](const auto& InItem)
	{
		Error = AddReference(Plan, *CryptoContext, InItem, InCollected, InSignArgs);
		return !Error.IsSet();
	});
	if (Error)
	{
		return MakeError(*Error);
	}

	return MakeValue(MoveTemp(Plan));
}

/** @see SensitiveDataPlanning::MakePlan, which stamps the plan with the History's version. */
static TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> MakeUnstampedPlan(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	const AssetProvenance::FSensitiveDataPolicy& InPolicy
	)
{
	const AssetProvenance::FSensitiveDataCollection* const Collection = InPolicy.GetCollection();
	if (Collection && Collection->HistoryVersion != InHistory.Version)
	{
		UE_LOGF(LogProvenanceC2PA, Warning,
			"The sensitive data was collected from another version of the working manifest, so it was not signed. Collect and store it again."
			);
		return MakeError(ESensitiveDataPlanErrorC2PA::Stale);
	}

	const FSensitiveItemsC2PA Items = SensitiveItemUtils::Walk(InHistory, InSettings);
	const FHandleSet Collected = GetCollectedHandles(Collection);
	const int32 NumSensitive = CountSensitive(Items, Collected);
	if (NumSensitive == 0)
	{
		return MakeValue(FSensitiveDataPlanC2PA());
	}

	const AssetProvenance::FSensitivitySignArgs* const SignArgs = InPolicy.GetSignArgs();
	if (SignArgs)
	{
		return MakeReferencingPlan(Items, Collected, *SignArgs);
	}

	if (InPolicy.ShouldDrop())
	{
		UE_LOGF(LogProvenanceC2PA, Log, "Left %d sensitive values out of the manifest, as the signing call asked.", NumSensitive);
		return MakeValue(MakeDroppingPlan(Items, Collected));
	}

	UE_LOGF(LogProvenanceC2PA, Error, "The working manifest holds %d sensitive values, and the signing call requires none, so it was not signed.",
		NumSensitive
		);
	return MakeError(ESensitiveDataPlanErrorC2PA::NotStorable);
}
}

namespace UE::ProvenanceC2PA::SensitiveDataPlanning
{
TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> MakePlan(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	const AssetProvenance::FSensitiveDataPolicy& InPolicy
	)
{
	using namespace SensitiveDataPlanningDetail;

	TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> Plan = MakeUnstampedPlan(InHistory, InSettings, InPolicy);
	if (Plan.HasValue())
	{
		Plan.GetValue().HistoryVersion = InHistory.Version;
	}
	return Plan;
}
}
