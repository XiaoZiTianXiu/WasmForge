// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/History/HistoryGenericReaderC2PA.h"

#include "Provenance/Assertions/UnrealAssetInfoUtils.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/EIngredientRelationship.h"
#include "Provenance/Data/Generic/GenericIngredientData.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Data/History/PerActionType/CreationByHumanDetails.h"
#include "Provenance/Data/History/PerActionType/EditByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByHumanDetails.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/History/PerActionType/PlacementDetails.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"

namespace UE::ProvenanceC2PA::HistoryGenericReaderDetail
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

/** @return What the ingredient InId names, as much of it as the specification defines. */
static AssetProvenance::FGenericIngredientData MakeGenericIngredient(
	const FManifestHistory& InHistory,
	const FString& InId,
	AssetProvenance::EIngredientRelationship InRelationship)
{
	AssetProvenance::FGenericIngredientData Data;
	Data.Relationship = InRelationship;

	const FArchivedIngredient* const Ingredient = InHistory.Ingredients.FindByPredicate(
		[&InId](const FArchivedIngredient& InCandidate)
		{
			return InCandidate.ID.Equals(InId, ESearchCase::CaseSensitive);
		});
	if (Ingredient)
	{
		Data.Label = Ingredient->Label;
		Data.Description = Ingredient->Description;
	}

	return Data;
}
}

namespace UE::ProvenanceC2PA
{
FHistoryGenericReaderC2PA::FHistoryGenericReaderC2PA(const FManifestHistory& InHistory, bool bInHasParent)
	: History(InHistory)
	, PresentedActions(MakePresentedActions(InHistory, bInHasParent))
{
}

TOptional<FString> FHistoryGenericReaderC2PA::GetTitle() const
{
	const FString Title = UnrealAssetInfoUtils::MakeTitle(History.MetaData.AssetInfo);
	if (Title.IsEmpty())
	{
		return {};
	}

	return Title;
}

int32 FHistoryGenericReaderC2PA::NumActions() const
{
	return PresentedActions.Num();
}

AssetProvenance::EProvenanceActionType FHistoryGenericReaderC2PA::GetActionType(int32 InIndex) const
{
	return PresentedActions.IsValidIndex(InIndex)
		? PresentedActions[InIndex].Type
		: AssetProvenance::EProvenanceActionType::Unknown;
}

AssetProvenance::FBaseActionData FHistoryGenericReaderC2PA::GetActionData(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	if (!Action)
	{
		// Also the answer for the derived c2pa.opened, which carries nothing a caller supplied.
		return {};
	}

	// Sliced from the Unreal shape, which is what the history holds: everything the specification defines about an action
	// is a subset of what Unreal records about one.
	return HistoryConversionUtils::ToPublic(Action->Common);
}

bool FHistoryGenericReaderC2PA::IsActionByAI(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	if (!Action)
	{
		return false;
	}

	if (Action->Type == ERecordedActionType::CreatedByAI || Action->Type == ERecordedActionType::EditedByAI)
	{
		return true;
	}

	// A placement states a source type only where a model did the placing, so anything but Human says one was involved.
	const FPlacementDetails* const Placement = Action->Details.GetPtr<FPlacementDetails>();
	return Placement && Placement->SourceType != AssetProvenance::EPlacedSourceType::Human;
}

TArray<AssetProvenance::FGenericIngredientData> FHistoryGenericReaderC2PA::GetIngredients(int32 InIndex) const
{
	if (!PresentedActions.IsValidIndex(InIndex))
	{
		return {};
	}

	// The derived c2pa.opened names the version this asset continues. Everything known about that version lives inside its
	// archive rather than in the history, so what can be said about it here is that it is the parent - the label a viewer
	// would show only appears once the manifest has been signed and read back.
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	if (!Action)
	{
		AssetProvenance::FGenericIngredientData Parent;
		Parent.Relationship = AssetProvenance::EIngredientRelationship::ParentOf;
		return { Parent };
	}

	if (const FPlacementDetails* const Placement = Action->Details.GetPtr<FPlacementDetails>())
	{
		TArray<AssetProvenance::FGenericIngredientData> Ingredients;
		Ingredients.Reserve(Placement->IngredientIds.Num());
		for (const FString& Id : Placement->IngredientIds)
		{
			Ingredients.Add(HistoryGenericReaderDetail::MakeGenericIngredient(
				History, Id, AssetProvenance::EIngredientRelationship::ComponentOf));
		}

		return Ingredients;
	}

	// A generative action's inputs, and its prompt among them. The prompt is an ingredient of the manifest like any other,
	// which is what the Unreal reader filters out of Inputs and this one deliberately does not.
	const TArray<FString>* InputIds = nullptr;
	bool bHasPrompt = false;
	if (const FCreationByAIDetails* const Creation = Action->Details.GetPtr<FCreationByAIDetails>())
	{
		InputIds = &Creation->InputIngredientIds;
		bHasPrompt = !Creation->PromptText.IsEmpty();
	}
	else if (const FEditByAIDetails* const Edit = Action->Details.GetPtr<FEditByAIDetails>())
	{
		InputIds = &Edit->InputIngredientIds;
		bHasPrompt = !Edit->PromptText.IsEmpty();
	}

	if (!InputIds)
	{
		return {};
	}

	TArray<AssetProvenance::FGenericIngredientData> Ingredients;
	Ingredients.Reserve(InputIds->Num() + 1);

	// Ahead of the inputs, matching the order the manifest names them in.
	if (bHasPrompt)
	{
		AssetProvenance::FGenericIngredientData Prompt;
		Prompt.Relationship = AssetProvenance::EIngredientRelationship::InputTo;
		Ingredients.Add(Prompt);
	}

	for (const FString& Id : *InputIds)
	{
		Ingredients.Add(HistoryGenericReaderDetail::MakeGenericIngredient(
			History, Id, AssetProvenance::EIngredientRelationship::InputTo));
	}

	return Ingredients;
}

TOptional<AssetProvenance::ECreationSourceType> FHistoryGenericReaderC2PA::GetCreationType(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FCreationByHumanDetails* const Creation = Action ? Action->Details.GetPtr<FCreationByHumanDetails>() : nullptr;
	if (!Creation)
	{
		// A generative creation deliberately answers nothing here: ECreationSourceType has no value for one, and
		// IsActionByAI is what says a model was involved.
		return {};
	}

	return Creation->SourceType;
}

TOptional<AssetProvenance::EHumanEditType> FHistoryGenericReaderC2PA::GetHumanEditType(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FEditByHumanDetails* const Edit = Action ? Action->Details.GetPtr<FEditByHumanDetails>() : nullptr;
	if (!Edit)
	{
		return {};
	}

	return Edit->EditType;
}

TOptional<AssetProvenance::EGenerativeEditType> FHistoryGenericReaderC2PA::GetGenerativeEditType(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FEditByAIDetails* const Edit = Action ? Action->Details.GetPtr<FEditByAIDetails>() : nullptr;
	if (!Edit)
	{
		return {};
	}

	return Edit->EditType;
}

TOptional<AssetProvenance::EPlacedSourceType> FHistoryGenericReaderC2PA::GetPlacedSourceType(int32 InIndex) const
{
	const FRecordedAction* const Action = HistoryGenericReaderDetail::FindRecordedAction(History, PresentedActions, InIndex);
	const FPlacementDetails* const Placement = Action ? Action->Details.GetPtr<FPlacementDetails>() : nullptr;
	if (!Placement)
	{
		return {};
	}

	return Placement->SourceType;
}

TArray<AssetProvenance::FAIUsageDisclosure> FHistoryGenericReaderC2PA::GetAIUsageDisclosures() const
{
	TArray<AssetProvenance::FAIUsageDisclosure> Disclosures;
	Disclosures.Reserve(History.Disclosures.Num());
	for (const FRecordedDisclosure& Disclosure : History.Disclosures)
	{
		Disclosures.Add(HistoryConversionUtils::ToPublic(Disclosure));
	}

	return Disclosures;
}
}
