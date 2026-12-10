// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/BuiltInActionsC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Actions/ActionMetaDataC2PA.h"
#include "Provenance/Actions/ActionUtilsC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"

namespace UE::ProvenanceC2PA::BuiltInActionsDetail
{
static FString SerializeAction(const TSharedRef<FJsonObject>& InAction)
{
	FString ActionJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ActionJson);
	FJsonSerializer::Serialize(InAction, Writer);
	return ActionJson;
}

/**
 * Builds and records one action.
 *
 * @param InWhatFailed Completes "Could not record ..." for the log, so it reads as what the manifest now fails to say
 * rather than as which function returned false.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
static bool AddAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const ActionMetaData::FActionContent& InContent,
	const FRecordedActionData& InActionData,
	FStringView InWhatFailed)
{
	const TSharedPtr<FJsonObject> Action = ActionMetaData::MakeActionObject(InContent, InActionData);
	if (!Action)
	{
		return false;
	}

	const FString ActionJson = SerializeAction(Action.ToSharedRef());
	return ActionUtils::AddAction(InBuilder, ActionJson, InWhatFailed);
}
}

namespace UE::ProvenanceC2PA::BuiltInActions
{
bool AddCreatedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	EDigitalSourceTypeC2PA InSourceType,
	const FBuiltInActionArgs& InArgs
	)
{
	const ActionMetaData::FActionContent Content
	{
		.ActionName = Keys::Standard::Actions::CreatedActionName,
		.SourceType = InSourceType,
		.IngredientIds = InArgs.IngredientIds,
		.AiDisclosureLabel = InArgs.AiDisclosureLabel,
		.SensitiveDataLabels = InArgs.SensitiveDataLabels
	};

	return BuiltInActionsDetail::AddAction(InBuilder, Content, InActionData, TEXT("that the asset was created"));
}

bool AddOpenedAction(C2paFFI::FC2paBuilder& InBuilder, FStringView InParentIngredientId)
{
	// No source type: opening a version says nothing about how any work was performed. The reference is the whole
	// content of the action, and it is what section 18.16.3 asks for.
	const FString ParentIngredientId(InParentIngredientId);
	const ActionMetaData::FActionContent Content
	{
		.ActionName = Keys::Standard::Actions::OpenedActionName,
		.IngredientIds = MakeArrayView(&ParentIngredientId, 1)
	};

	const FRecordedActionData ActionData;
	return BuiltInActionsDetail::AddAction(InBuilder, Content, ActionData, TEXT("that the asset continues an earlier version"));
}

bool AddEditedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	EDigitalSourceTypeC2PA InSourceType,
	const FBuiltInActionArgs& InArgs
	)
{
	const ActionMetaData::FActionContent Content
	{
		.ActionName = Keys::Standard::Actions::EditedActionName,
		.SourceType = InSourceType,
		.IngredientIds = InArgs.IngredientIds,
		.AiDisclosureLabel = InArgs.AiDisclosureLabel,
		.SensitiveDataLabels = InArgs.SensitiveDataLabels
	};

	return BuiltInActionsDetail::AddAction(InBuilder, Content, InActionData, TEXT("that the asset was edited"));
}

bool AddConvertedAction(C2paFFI::FC2paBuilder& InBuilder)
{
	// Nothing accompanies the action: the manifest's own format field already names what the asset became, and a format
	// change is neither generative nor authorship, so there is nothing to state about how it was performed.
	const ActionMetaData::FActionContent Content{ .ActionName = Keys::Standard::Actions::ConvertedActionName };
	const FRecordedActionData ActionData;

	return BuiltInActionsDetail::AddAction(InBuilder, Content, ActionData, TEXT("that the asset was converted to another format"));
}

bool AddPlacedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	TOptional<EDigitalSourceTypeC2PA> InSourceType,
	const FBuiltInActionArgs& InArgs
	)
{
	const ActionMetaData::FActionContent Content
	{
		.ActionName = Keys::Standard::Actions::PlacedActionName,
		.SourceType = InSourceType,
		.IngredientIds = InArgs.IngredientIds,
		.AiDisclosureLabel = InArgs.AiDisclosureLabel,
		.SensitiveDataLabels = InArgs.SensitiveDataLabels
	};

	return BuiltInActionsDetail::AddAction(InBuilder, Content, InActionData, TEXT("that the ingredients were placed into the asset"));
}
}

#endif // WITH_C2PA
