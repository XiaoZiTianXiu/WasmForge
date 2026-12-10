// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/History/HistoryConversionUtils.h"

#include "Misc/DateTime.h"
#include "Provenance/Payload/ActionCustomDataUtils.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::HistoryConversionUtils
{
FRecordedDisclosure ToRecorded(const AssetProvenance::FAIUsageDisclosure& InDisclosure)
{
	FRecordedDisclosure Recorded;
	Recorded.ModelName = InDisclosure.Model.ModelName;
	Recorded.ModelIdentifier = InDisclosure.Model.ModelIdentifier;
	Recorded.Oversight = InDisclosure.Oversight;
	return Recorded;
}

AssetProvenance::FAIUsageDisclosure ToPublic(const FRecordedDisclosure& InDisclosure)
{
	AssetProvenance::FAIModelInfo Model;
	Model.ModelName = InDisclosure.ModelName;
	Model.ModelIdentifier = InDisclosure.ModelIdentifier;
	return AssetProvenance::FAIUsageDisclosure(MoveTemp(Model), InDisclosure.Oversight);
}

FRecordedActionData ToRecorded(const AssetProvenance::FUnrealActionData& InActionData, const TSet<FString>& InSensitiveCustomDataIds)
{
	FRecordedActionData Recorded;
	Recorded.Description = InActionData.Description;

	// Zero ticks is how the history says the caller stated no time. @see FRecordedActionData::TimeUtc
	Recorded.TimeUtc = InActionData.TimeUtc ? *InActionData.TimeUtc : FDateTime(0);
	Recorded.Tags = InActionData.Tags;
	Recorded.CustomData = ActionCustomData::ToPayloadTexts(InActionData.CustomData);
	Recorded.SensitiveCustomDataIds = InSensitiveCustomDataIds;
	return Recorded;
}

AssetProvenance::FUnrealActionData ToPublic(const FRecordedActionData& InActionData)
{
	AssetProvenance::FUnrealActionData ActionData;
	ActionData.Description = InActionData.Description;
	ActionData.TimeUtc = InActionData.GetTimeUtc();
	ActionData.Tags = InActionData.Tags;
	ActionData.CustomData = ActionCustomData::FromPayloadTexts(InActionData.CustomData);
	return ActionData;
}

FArchivedIngredient ToRecorded(
	const AssetProvenance::FUnrealIngredientData& InIngredientData, const TSet<FString>& InSensitiveCustomDataIds, TArray<uint8>&& InArchive
	)
{
	FArchivedIngredient Recorded;
	Recorded.ID = InIngredientData.ID;
	Recorded.Label = InIngredientData.Label;
	Recorded.Description = InIngredientData.Description;
	Recorded.Tags = InIngredientData.Tags;
	Recorded.CustomData = ActionCustomData::ToPayloadTexts(InIngredientData.CustomData);
	Recorded.SensitiveCustomDataIds = InSensitiveCustomDataIds;
	Recorded.Archive = MoveTemp(InArchive);
	return Recorded;
}

AssetProvenance::FUnrealIngredientData ToPublic(const FArchivedIngredient& InIngredient)
{
	AssetProvenance::FUnrealIngredientData IngredientData;
	IngredientData.ID = InIngredient.ID;
	IngredientData.Label = InIngredient.Label;
	IngredientData.Description = InIngredient.Description;
	IngredientData.Tags = InIngredient.Tags;
	IngredientData.CustomData = ActionCustomData::FromPayloadTexts(InIngredient.CustomData);
	return IngredientData;
}
}
