// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/History/HistoryPresentationC2PA.h"

#include "Misc/AssertionMacros.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"

namespace UE::ProvenanceC2PA::HistoryPresentationDetail
{
/** @return What a reader calls the kind of action InType records. */
static AssetProvenance::EProvenanceActionType ToActionType(ERecordedActionType InType)
{
	static_assert(static_cast<int32>(ERecordedActionType::Count) == 8,
		"ERecordedActionType gained a value; say what a reader calls it below.");

	switch (InType)
	{
	// Both ways of creating an asset read as the same kind of action. Which of them it was is a question for the Unreal
	// reader, which offers one accessor per kind and expects to be asked the generative one first.
	case ERecordedActionType::CreatedByHuman: [[fallthrough]];
	case ERecordedActionType::CreatedByAI:
		return AssetProvenance::EProvenanceActionType::Created;

	case ERecordedActionType::Placed:
		return AssetProvenance::EProvenanceActionType::Placed;

	case ERecordedActionType::EditedByHuman: [[fallthrough]];
	case ERecordedActionType::EditedByAI:
		return AssetProvenance::EProvenanceActionType::Edited;

	case ERecordedActionType::Converted:
		return AssetProvenance::EProvenanceActionType::Converted;

	case ERecordedActionType::AssetPathChanged:
		return AssetProvenance::EProvenanceActionType::AssetPathChanged;

	case ERecordedActionType::EngineVersionChanged:
		return AssetProvenance::EProvenanceActionType::EngineVersionChanged;

	default:
		checkNoEntry();
		return AssetProvenance::EProvenanceActionType::Unknown;
	}
}

static bool IsCreation(ERecordedActionType InType)
{
	return InType == ERecordedActionType::CreatedByHuman || InType == ERecordedActionType::CreatedByAI;
}
}

namespace UE::ProvenanceC2PA
{
TArray<FPresentedActionC2PA> MakePresentedActions(const FManifestHistory& InHistory, bool bInHasParent)
{
	TArray<FPresentedActionC2PA> Presented;
	Presented.Reserve(InHistory.Actions.Num() + 1);

	// Whichever of the two is present goes first, and only one of them can be: a parent means the asset continues an
	// earlier version, and a creation means it continues nothing. Building this history refuses to hold both.
	if (bInHasParent)
	{
		Presented.Add(FPresentedActionC2PA{ AssetProvenance::EProvenanceActionType::Opened, INDEX_NONE });
	}
	else
	{
		const int32 CreationIndex = InHistory.Actions.IndexOfByPredicate([](const FRecordedAction& InAction)
		{
			return HistoryPresentationDetail::IsCreation(InAction.Type);
		});
		if (CreationIndex != INDEX_NONE)
		{
			Presented.Add(FPresentedActionC2PA{
				HistoryPresentationDetail::ToActionType(InHistory.Actions[CreationIndex].Type), CreationIndex });
		}
	}

	// Everything else in the order it was recorded, which the library does preserve.
	for (int32 Index = 0; Index < InHistory.Actions.Num(); ++Index)
	{
		if (HistoryPresentationDetail::IsCreation(InHistory.Actions[Index].Type))
		{
			continue;
		}

		Presented.Add(FPresentedActionC2PA{ HistoryPresentationDetail::ToActionType(InHistory.Actions[Index].Type), Index });
	}

	return Presented;
}
}
