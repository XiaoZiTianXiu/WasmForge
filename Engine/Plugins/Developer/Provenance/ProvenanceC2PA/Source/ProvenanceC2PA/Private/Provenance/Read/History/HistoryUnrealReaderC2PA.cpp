// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/History/HistoryUnrealReaderC2PA.h"

#include "Misc/EngineVersion.h"
#include "Provenance/Assertions/UnrealAssetInfoUtils.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Unreal/Actions/CreationByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/CreationByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/PlacementActionData.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Data/History/PerActionType/CreationByHumanDetails.h"
#include "Provenance/Data/History/PerActionType/EditByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByHumanDetails.h"
#include "Provenance/Data/History/PerActionType/EngineVersionChangedDetails.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/History/PerActionType/PlacementDetails.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::HistoryUnrealReaderDetail
{
/** @return The recorded action InPresented refers to, or null for the derived c2pa.opened and for an index nobody holds. */
static const FRecordedAction* FindRecordedAction(
	const FManifestHistory& InHistory,
	const TArray<FPresentedActionC2PA>& InPresented,
	int32 InIndex)
{
	if (!InPresented.IsValidIndex(InIndex))
	{
		return nullptr;
	}

	const int32 RecordedIndex = InPresented[InIndex].RecordedIndex;
	return InHistory.Actions.IsValidIndex(RecordedIndex) ? &InHistory.Actions[RecordedIndex] : nullptr;
}

/**
 * @return InVersion as this reader may state it, without the stream where the project does not disclose it.
 */
static FEngineVersion WithDisclosedBranch(const FEngineVersion& InVersion, const FEngineIdentitySettings& InEngineIdentitySettings)
{
	if (InEngineIdentitySettings.bIncludeBranchName)
	{
		return InVersion;
	}

	return FEngineVersion(InVersion.GetMajor(), InVersion.GetMinor(), InVersion.GetPatch(), InVersion.GetChangelist(), FString());
}

/**
 * @return The build recording at InIndex, or unset where no build has recorded anything.
 *
 * @param InIndex Where to start searching. Zero asks which build the manifest started under, every change of build
 * being somewhere after that; one past an action asks which build recorded that action.
 */
static TOptional<FEngineVersion> FindEngineRecordingFrom(
	const FManifestHistory& InHistory, const TArray<FPresentedActionC2PA>& InPresented, int32 InIndex
	)
{
	// Forward over the presented order rather than the recorded one, because a creation is hoisted to the front and the
	// two orders are not the same.
	for (int32 Index = InIndex; Index < InPresented.Num(); ++Index)
	{
		const FRecordedAction* const Action = FindRecordedAction(InHistory, InPresented, Index);
		const FEngineVersionChangedDetails* const Details = Action ? Action->Details.GetPtr<FEngineVersionChangedDetails>() : nullptr;
		if (Details)
		{
			return EngineIdentityUtils::ToEngineVersion(Details->PreviousEngine);
		}
	}

	if (!InHistory.MetaData.Engine.IsSet())
	{
		return {};
	}

	return EngineIdentityUtils::ToEngineVersion(InHistory.MetaData.Engine);
}

/** @return Everything Unreal recorded about the ingredients InIds names, in the order they were named. */
static TArray<AssetProvenance::FUnrealIngredientData> CollectIngredients(
	const FManifestHistory& InHistory,
	const TArray<FString>& InIds)
{
	TArray<AssetProvenance::FUnrealIngredientData> Ingredients;
	Ingredients.Reserve(InIds.Num());
	for (const FString& Id : InIds)
	{
		const FArchivedIngredient* const Ingredient = InHistory.Ingredients.FindByPredicate(
			[&Id](const FArchivedIngredient& InCandidate)
			{
				return InCandidate.ID.Equals(Id, ESearchCase::CaseSensitive);
			});
		if (Ingredient)
		{
			Ingredients.Add(HistoryConversionUtils::ToPublic(*Ingredient));
		}
	}

	return Ingredients;
}

/** @return What was disclosed about the model at InIndex, or unset where nothing was. */
static TOptional<AssetProvenance::FAIUsageDisclosure> FindDisclosure(const FManifestHistory& InHistory, int32 InIndex)
{
	if (!InHistory.Disclosures.IsValidIndex(InIndex))
	{
		return {};
	}

	return HistoryConversionUtils::ToPublic(InHistory.Disclosures[InIndex]);
}

/** @return The prompt, or unset where none was recorded. An empty one records nothing rather than recording emptiness. */
static TOptional<AssetProvenance::FPrompt> FindPrompt(const FString& InPromptText)
{
	if (InPromptText.IsEmpty())
	{
		return {};
	}

	return AssetProvenance::FPrompt(InPromptText);
}
}

namespace UE::ProvenanceC2PA
{
FHistoryUnrealReaderC2PA::FHistoryUnrealReaderC2PA(
	const FManifestHistory& InHistory, bool bInHasParent, TAttribute<FEngineIdentitySettings> InEngineIdentitySettings)
	: History(InHistory)
	, EngineIdentitySettings(MoveTemp(InEngineIdentitySettings))
	, PresentedActions(MakePresentedActions(InHistory, bInHasParent))
{
}

TOptional<FString> FHistoryUnrealReaderC2PA::GetTitle() const
{
	const FString Title = UnrealAssetInfoUtils::MakeTitle(History.MetaData.AssetInfo);
	if (Title.IsEmpty())
	{
		return {};
	}

	return Title;
}

TOptional<FEngineVersion> FHistoryUnrealReaderC2PA::GetEngineVersion() const
{
	// Not the build that is running: a history spans editor sessions and syncs, so by the time anyone asks, the build
	// recording may be the second or third to have written into it. What started this version is the earliest build it
	// names, which is the one the first change of build superseded.
	const TOptional<FEngineVersion> Started = HistoryUnrealReaderDetail::FindEngineRecordingFrom(History, PresentedActions, 0);
	if (!Started)
	{
		return {};
	}

	return HistoryUnrealReaderDetail::WithDisclosedBranch(*Started, EngineIdentitySettings.Get());
}

TOptional<AssetProvenance::FUnrealAssetInfo> FHistoryUnrealReaderC2PA::GetUnrealAssetInfo() const
{
	// Whether anything was recorded, not whether the path it recorded names anything: a caller may state a path naming no
	// asset, and a manifest then says the asset has gone there.
	if (!History.MetaData.bHasAssetInfo)
	{
		return {};
	}

	return History.MetaData.AssetInfo;
}

int32 FHistoryUnrealReaderC2PA::NumActions() const
{
	return PresentedActions.Num();
}

AssetProvenance::EProvenanceActionType FHistoryUnrealReaderC2PA::GetActionType(int32 InIndex) const
{
	return PresentedActions.IsValidIndex(InIndex)
		? PresentedActions[InIndex].Type
		: AssetProvenance::EProvenanceActionType::Unknown;
}

AssetProvenance::FUnrealActionData FHistoryUnrealReaderC2PA::GetActionData(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	if (!Action)
	{
		// Also the answer for the derived c2pa.opened, which carries nothing a caller supplied.
		return {};
	}

	return HistoryConversionUtils::ToPublic(Action->Common);
}

TOptional<FEngineVersion> FHistoryUnrealReaderC2PA::GetEngineVersionThatRecordedAction(int32 InIndex) const
{
	if (!PresentedActions.IsValidIndex(InIndex))
	{
		return {};
	}

	// From the action after this one: a change of build is appended by the build it changed to, so the nearest one after
	// this action names whoever was recording here. That holds for a change of build asked about itself, which is why no
	// case needs an exception.
	const TOptional<FEngineVersion> Recorded = HistoryUnrealReaderDetail::FindEngineRecordingFrom(History, PresentedActions, InIndex + 1);
	if (!Recorded)
	{
		return {};
	}

	return HistoryUnrealReaderDetail::WithDisclosedBranch(*Recorded, EngineIdentitySettings.Get());
}

TOptional<AssetProvenance::FCreationByHumanActionData> FHistoryUnrealReaderC2PA::GetCreationByHuman(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FCreationByHumanDetails* const Details = Action ? Action->Details.GetPtr<FCreationByHumanDetails>() : nullptr;
	if (!Details)
	{
		return {};
	}

	AssetProvenance::FCreationByHumanActionData Data;
	static_cast<AssetProvenance::FUnrealActionData&>(Data) = HistoryConversionUtils::ToPublic(Action->Common);
	Data.SourceType = Details->SourceType;
	return Data;
}

TOptional<AssetProvenance::FCreationByAIActionData> FHistoryUnrealReaderC2PA::GetCreationByAI(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FCreationByAIDetails* const Details = Action ? Action->Details.GetPtr<FCreationByAIDetails>() : nullptr;
	if (!Details)
	{
		return {};
	}

	AssetProvenance::FCreationByAIActionData Data;
	static_cast<AssetProvenance::FUnrealActionData&>(Data) = HistoryConversionUtils::ToPublic(Action->Common);
	Data.Prompt = HistoryUnrealReaderDetail::FindPrompt(Details->PromptText);
	Data.Disclosure = HistoryUnrealReaderDetail::FindDisclosure(History, Details->DisclosureIndex);

	// The prompt is not among them, which is the one place this differs from what the generic reader lists.
	Data.Inputs = HistoryUnrealReaderDetail::CollectIngredients(History, Details->InputIngredientIds);
	return Data;
}

TOptional<AssetProvenance::FEditByHumanActionData> FHistoryUnrealReaderC2PA::GetEditByHuman(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FEditByHumanDetails* const Details = Action ? Action->Details.GetPtr<FEditByHumanDetails>() : nullptr;
	if (!Details)
	{
		return {};
	}

	AssetProvenance::FEditByHumanActionData Data;
	static_cast<AssetProvenance::FUnrealActionData&>(Data) = HistoryConversionUtils::ToPublic(Action->Common);
	Data.EditType = Details->EditType;
	return Data;
}

TOptional<AssetProvenance::FEditByAIActionData> FHistoryUnrealReaderC2PA::GetEditByAI(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FEditByAIDetails* const Details = Action ? Action->Details.GetPtr<FEditByAIDetails>() : nullptr;
	if (!Details)
	{
		return {};
	}

	AssetProvenance::FEditByAIActionData Data;
	static_cast<AssetProvenance::FUnrealActionData&>(Data) = HistoryConversionUtils::ToPublic(Action->Common);
	Data.EditType = Details->EditType;
	Data.Prompt = HistoryUnrealReaderDetail::FindPrompt(Details->PromptText);
	Data.Disclosure = HistoryUnrealReaderDetail::FindDisclosure(History, Details->DisclosureIndex);
	Data.Inputs = HistoryUnrealReaderDetail::CollectIngredients(History, Details->InputIngredientIds);
	return Data;
}

TOptional<AssetProvenance::FPlacementActionData> FHistoryUnrealReaderC2PA::GetPlacement(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryUnrealReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FPlacementDetails* const Details = Action ? Action->Details.GetPtr<FPlacementDetails>() : nullptr;
	if (!Details)
	{
		return {};
	}

	AssetProvenance::FPlacementActionData Data;
	static_cast<AssetProvenance::FUnrealActionData&>(Data) = HistoryConversionUtils::ToPublic(Action->Common);
	Data.SourceType = Details->SourceType;
	Data.Placed = HistoryUnrealReaderDetail::CollectIngredients(History, Details->IngredientIds);
	return Data;
}

const AssetProvenance::ISensitiveManifestDataExchange& FHistoryUnrealReaderC2PA::GetSensitiveDataExchange() const
{
	return SensitiveDataExchange;
}
}
