// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/Publishing/SensitivePublishingC2PA.h"

#if WITH_C2PA

#include "Provenance/Data/History/Actions/RecordedAction.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/RecordedPromptUtils.h"
#include "Provenance/Sensitive/SensitiveDataPlanC2PA.h"
#include "Provenance/Sensitive/SensitiveOwnerPlanC2PA.h"
#include "Provenance/Sensitive/SensitiveReferenceJsonUtilsC2PA.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::SensitivePublishingDetail
{
/** @return InAction's prompt as the manifest states it, or unset if it states none. */
static TOptional<FPublishedPromptC2PA> PublishPrompt(const FRecordedAction& InAction, const FSensitiveOwnerPlanC2PA* InOwnerPlan)
{
	TOptional<FRecordedPrompt> Prompt = RecordedPromptUtils::FindPrompt(InAction);
	if (!Prompt || (InOwnerPlan && InOwnerPlan->bDropPrompt))
	{
		return {};
	}

	if (InOwnerPlan && InOwnerPlan->PromptReference)
	{
		return FPublishedPromptC2PA{ .ReferenceLabel = SensitiveReferenceJsonUtils::MakeReferenceLabel(*InOwnerPlan->PromptReference) };
	}

	return FPublishedPromptC2PA{ .Text = MoveTemp(Prompt->Text) };
}

/**
 * Removes the entries InOwnerPlan references or leaves out from InOutCustomData.
 * @return The labels of the external references holding the removed entries.
 */
static TArray<FString> RemoveSensitiveCustomData(TMap<FString, FString>& InOutCustomData, const FSensitiveOwnerPlanC2PA* InOwnerPlan)
{
	TArray<FString> Labels;
	if (!InOwnerPlan)
	{
		return Labels;
	}

	for (const FString& Id : InOwnerPlan->DroppedCustomDataIds)
	{
		InOutCustomData.Remove(Id);
	}

	for (const TPair<FString, FSensitiveReferenceIndexC2PA>& Entry : InOwnerPlan->CustomDataReferences)
	{
		InOutCustomData.Remove(Entry.Key);
		Labels.Add(SensitiveReferenceJsonUtils::MakeReferenceLabel(Entry.Value));
	}

	return Labels;
}

static FPublishedActionC2PA PublishAction(const FRecordedAction& InAction, const FSensitiveOwnerPlanC2PA* InOwnerPlan)
{
	FRecordedActionData Common = InAction.Common;
	TArray<FString> Labels = RemoveSensitiveCustomData(Common.CustomData, InOwnerPlan);
	TOptional<FPublishedPromptC2PA> Prompt = PublishPrompt(InAction, InOwnerPlan);
	return FPublishedActionC2PA{ .Common = MoveTemp(Common), .SensitiveDataLabels = MoveTemp(Labels), .Prompt = MoveTemp(Prompt) };
}

static FPublishedIngredientC2PA PublishIngredient(const FArchivedIngredient& InIngredient, const FSensitiveOwnerPlanC2PA* InOwnerPlan)
{
	TMap<FString, FString> CustomData = InIngredient.CustomData;
	TArray<FString> Labels = RemoveSensitiveCustomData(CustomData, InOwnerPlan);
	return FPublishedIngredientC2PA{ .CustomData = MoveTemp(CustomData), .SensitiveDataLabels = MoveTemp(Labels) };
}
}

namespace UE::ProvenanceC2PA::SensitivePublishing
{
TArray<FPublishedActionC2PA> PublishActions(const FManifestHistory& InHistory, const FSensitiveDataPlanC2PA& InPlan)
{
	TArray<FPublishedActionC2PA> Published;
	Published.Reserve(InHistory.Actions.Num());
	for (int32 Index = 0; Index < InHistory.Actions.Num(); ++Index)
	{
		const FActionIndexC2PA ActionIndex{ Index };
		Published.Add(SensitivePublishingDetail::PublishAction(InHistory.Actions[Index], InPlan.Actions.Find(ActionIndex)));
	}

	return Published;
}

TArray<FPublishedIngredientC2PA> PublishIngredients(const FManifestHistory& InHistory, const FSensitiveDataPlanC2PA& InPlan)
{
	TArray<FPublishedIngredientC2PA> Published;
	Published.Reserve(InHistory.Ingredients.Num());
	for (int32 Index = 0; Index < InHistory.Ingredients.Num(); ++Index)
	{
		const FIngredientIndexC2PA IngredientIndex{ Index };
		Published.Add(SensitivePublishingDetail::PublishIngredient(InHistory.Ingredients[Index], InPlan.Ingredients.Find(IngredientIndex)));
	}

	return Published;
}
}

#endif // WITH_C2PA
