// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Write/HistoryRecordUtils.h"

#include "C2pa/Format/NamespacedKeyUtilsC2PA.h"
#include "Containers/Map.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/History/RecordedDisclosure.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Payload/UnrealProvenanceFormatVersionC2PA.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::HistoryRecordUtils
{
bool CanRecordActionData(const AssetProvenance::FUnrealActionData& InActionData)
{
	for (const TPair<FString, FInstancedStruct>& Entry : InActionData.CustomData)
	{
		if (!NamespacedKeyUtils::IsValidLabel(Entry.Key))
		{
			// Refused rather than dropped. Quietly losing data a caller asked to record is the worse of the two failures,
			// and the whole action goes with it so that nothing is recorded half-described.
			UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' cannot identify data recorded into a manifest. It has to read as one or more names separated by periods, each starting with a letter and made up of letters, digits, underscores and dashes.",
				*Entry.Key);
			return false;
		}

		if (!Entry.Value.IsValid())
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "The data identified as '%ls' holds no struct, so there is nothing to record.", *Entry.Key);
			return false;
		}
	}

	return true;
}

void AppendAction(
	FManifestHistory& InOutHistory,
	ERecordedActionType InType,
	const AssetProvenance::FUnrealActionData& InActionData,
	const TSet<FString>& InSensitiveCustomDataIds,
	FInstancedStruct&& InDetails)
{
	FRecordedAction Action;
	Action.Type = InType;
	Action.Common = HistoryConversionUtils::ToRecorded(InActionData, InSensitiveCustomDataIds);
	Action.Details = MoveTemp(InDetails);
	InOutHistory.Actions.Add(MoveTemp(Action));
	InOutHistory.Version = FGuid::NewGuid();

	// Stamped on every append, so the history always names the build that wrote its newest entry. Recording is the only
	// thing that can change the answer, which is why it is set here rather than anywhere a build could be asked for.
	InOutHistory.MetaData.Engine = EngineIdentityUtils::MakeFromRunningEngine();
	InOutHistory.MetaData.FormatVersion = CurrentUnrealProvenanceFormatVersionC2PA;
}

void AppendIngredients(FManifestHistory& InOutHistory, TArray<FArchivedIngredient>&& InIngredients)
{
	if (InIngredients.IsEmpty())
	{
		return;
	}

	InOutHistory.Ingredients.Append(MoveTemp(InIngredients));
	InOutHistory.Version = FGuid::NewGuid();
}

int32 FindOrAddDisclosure(FManifestHistory& InOutHistory, const AssetProvenance::FAIUsageDisclosure& InDisclosure)
{
	const FRecordedDisclosure Recorded = HistoryConversionUtils::ToRecorded(InDisclosure);

	const int32 Existing = InOutHistory.Disclosures.IndexOfByKey(Recorded);
	return Existing != INDEX_NONE ? Existing : InOutHistory.Disclosures.Add(Recorded);
}
}
