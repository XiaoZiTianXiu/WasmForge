// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveItemUtilsC2PA.h"

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/StringView.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/History/RecordedPromptUtils.h"
#include "Provenance/Data/Sensitive/RawInstancedStruct.h"
#include "Provenance/Interface/Sensitive/ISensitiveDataCollector.h"
#include "Provenance/Interface/Sensitive/ISensitivityAnalyzer.h"
#include "Provenance/Payload/ActionCustomDataUtils.h"
#include "Provenance/Sensitive/SensitiveHashUtilsC2PA.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/SoftObjectPath.h"

namespace UE::ProvenanceC2PA::SensitiveItemUtilsDetail
{
/** @return Whether the struct InPayloadText names is one the settings make sensitive. Compares paths, so the struct need not be loaded. */
static bool IsSensitiveStruct(const FString& InPayloadText, const AssetProvenance::FSensitiveDataSettings& InSettings)
{
	// The text starts with the struct's path, followed by its properties in parentheses. @see ActionCustomData::ToPayloadText
	int32 PropertiesStart = INDEX_NONE;
	const FStringView StructPath = InPayloadText.FindChar(TEXT('('), PropertiesStart)
		? FStringView(InPayloadText).Left(PropertiesStart)
		: FStringView(InPayloadText);

	return InSettings.SensitiveCustomDataStructs.ContainsByPredicate([StructPath](const FSoftObjectPath& InPath)
	{
		return StructPath.Equals(InPath.ToString(), ESearchCase::IgnoreCase);
	});
}

static void AddPrompt(
	const FRecordedAction& InAction,
	FActionIndexC2PA InActionIndex,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	int32& InOutNextHandle,
	TArray<FSensitiveItem_PromptC2PA>& OutPrompts
	)
{
	const TOptional<FRecordedPrompt> Prompt = RecordedPromptUtils::FindPrompt(InAction);
	if (!Prompt)
	{
		return;
	}

	OutPrompts.Add(FSensitiveItem_PromptC2PA
	{
		.ActionIndex = InActionIndex,
		.Text = Prompt->Text,
		.bIsSensitive = Prompt->bIsMarkedSensitive || InSettings.bTreatPromptsAsSensitive,
		.Handle = { .Value = InOutNextHandle++ }
	});
}

static TArray<FString> GetSortedIds(const TMap<FString, FString>& InCustomData)
{
	TArray<FString> Ids;
	InCustomData.GetKeys(Ids);
	Ids.Sort();
	return Ids;
}

/** Adds one item per entry of the action's custom data, in key order. */
static void AddActionCustomData(
	const FRecordedAction& InAction,
	FActionIndexC2PA InActionIndex,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	int32& InOutNextHandle,
	TArray<FSensitiveItem_ActionCustomDataC2PA>& OutCustomData
	)
{
	const TMap<FString, FString>& CustomData = InAction.Common.CustomData;
	for (const FString& Id : GetSortedIds(CustomData))
	{
		const FString& Text = CustomData.FindChecked(Id);
		OutCustomData.Add(FSensitiveItem_ActionCustomDataC2PA
		{
			.ActionIndex = InActionIndex,
			.CustomDataId = Id,
			.Text = Text,
			.bIsSensitive = InAction.Common.SensitiveCustomDataIds.Contains(Id) || IsSensitiveStruct(Text, InSettings),
			.Handle = { .Value = InOutNextHandle++ }
		});
	}
}

/** Adds one item per entry of the ingredient's custom data, in key order. */
static void AddIngredientCustomData(
	const FArchivedIngredient& InIngredient,
	FIngredientIndexC2PA InIngredientIndex,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	int32& InOutNextHandle,
	TArray<FSensitiveItem_IngredientCustomDataC2PA>& OutCustomData
	)
{
	for (const FString& Id : GetSortedIds(InIngredient.CustomData))
	{
		const FString& Text = InIngredient.CustomData.FindChecked(Id);
		OutCustomData.Add(FSensitiveItem_IngredientCustomDataC2PA
		{
			.IngredientIndex = InIngredientIndex,
			.CustomDataId = Id,
			.Text = Text,
			.bIsSensitive = InIngredient.SensitiveCustomDataIds.Contains(Id) || IsSensitiveStruct(Text, InSettings),
			.Handle = { .Value = InOutNextHandle++ }
		});
	}
}

static bool IsSensitiveToAnalyzer(const FSensitiveItem_PromptC2PA& InItem, const AssetProvenance::ISensitivityAnalyzer& InAnalyzer)
{
	return InAnalyzer.IsSensitivePrompt(AssetProvenance::FPrompt(InItem.Text));
}

/** @return False for data this build cannot read, which the analyzer cannot judge. */
template<typename CustomDataItemType>
static bool IsSensitiveToAnalyzer(const CustomDataItemType& InItem, const AssetProvenance::ISensitivityAnalyzer& InAnalyzer)
{
	const TOptional<FInstancedStruct> Data = ActionCustomData::FromPayloadText(InItem.Text, InItem.CustomDataId);
	return Data && InAnalyzer.IsSensitiveCustomData(InItem.CustomDataId, *Data);
}

static void HandToCollector(const FSensitiveItem_PromptC2PA& InItem, AssetProvenance::ISensitiveDataCollector& InCollector)
{
	InCollector.CollectPrompt(AssetProvenance::FPrompt(InItem.Text), InItem.Handle);
}

template<typename CustomDataItemType>
static void HandToCollector(const CustomDataItemType& InItem, AssetProvenance::ISensitiveDataCollector& InCollector)
{
	const AssetProvenance::FRawInstancedStruct Data{ .Payload = SensitiveHashUtils::MakePayload(InItem.Text) };
	InCollector.CollectCustomData(Data, InItem.Handle);
}

/** Hands InItem to InCollector if it is sensitive, and adds its handle to InOutCollection. */
template<typename ItemType>
static void CollectIfSensitive(
	const ItemType& InItem,
	AssetProvenance::ISensitiveDataCollector& InCollector,
	const AssetProvenance::ISensitivityAnalyzer* InAnalyzer,
	AssetProvenance::FSensitiveDataCollection& InOutCollection
	)
{
	const bool bIsSensitive = InItem.bIsSensitive || (InAnalyzer && IsSensitiveToAnalyzer(InItem, *InAnalyzer));
	if (!bIsSensitive)
	{
		return;
	}

	HandToCollector(InItem, InCollector);
	InOutCollection.Handles.Add(InItem.Handle);
}
}

namespace UE::ProvenanceC2PA::SensitiveItemUtils
{
FSensitiveItemsC2PA Walk(const FManifestHistory& InHistory, const AssetProvenance::FSensitiveDataSettings& InSettings)
{
	using namespace SensitiveItemUtilsDetail;

	FSensitiveItemsC2PA Items;
	int32 NextHandle = 0;
	for (int32 Index = 0; Index < InHistory.Actions.Num(); ++Index)
	{
		const FRecordedAction& Action = InHistory.Actions[Index];
		const FActionIndexC2PA ActionIndex{ Index };
		AddPrompt(Action, ActionIndex, InSettings, NextHandle, Items.Prompts);
		AddActionCustomData(Action, ActionIndex, InSettings, NextHandle, Items.ActionCustomData);
	}

	for (int32 Index = 0; Index < InHistory.Ingredients.Num(); ++Index)
	{
		const FArchivedIngredient& Ingredient = InHistory.Ingredients[Index];
		const FIngredientIndexC2PA IngredientIndex{ Index };
		AddIngredientCustomData(Ingredient, IngredientIndex, InSettings, NextHandle, Items.IngredientCustomData);
	}

	return Items;
}

bool HasSensitive(const FManifestHistory& InHistory, const AssetProvenance::FSensitiveDataSettings& InSettings)
{
	const FSensitiveItemsC2PA Items = Walk(InHistory, InSettings);
	const bool bAllPublic = ForEachItem(Items, [](const auto& InItem) { return !InItem.bIsSensitive; });
	return !bAllPublic;
}

AssetProvenance::FSensitiveDataCollection Collect(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	AssetProvenance::ISensitiveDataCollector& InCollector,
	const AssetProvenance::ISensitivityAnalyzer* InAnalyzer
	)
{
	using namespace SensitiveItemUtilsDetail;

	const FSensitiveItemsC2PA Items = Walk(InHistory, InSettings);

	AssetProvenance::FSensitiveDataCollection Collection;
	Collection.HistoryVersion = InHistory.Version;
	ForEachItem(Items, [&InCollector, InAnalyzer, &Collection](const auto& InItem)
	{
		CollectIfSensitive(InItem, InCollector, InAnalyzer, Collection);
		return true;
	});
	return Collection;
}
}
