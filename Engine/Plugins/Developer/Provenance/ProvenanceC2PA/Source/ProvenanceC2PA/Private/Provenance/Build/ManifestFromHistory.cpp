// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Build/ManifestFromHistory.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "C2pa/Stream/C2paMemoryStream.h"
#include "Containers/Map.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EngineVersionUtils.h"
#include "LogProvenanceC2PA.h"
#include "Memory/MemoryView.h"
#include "Misc/AssertionMacros.h"
#include "Misc/EngineVersion.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Actions/BuiltInActionsC2PA.h"
#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"
#include "Provenance/Actions/EngineVersionChangedActionC2PA.h"
#include "Provenance/Assertions/AiDisclosureAssertionC2PA.h"
#include "Provenance/Assertions/EngineIdentityAssertionC2PA.h"
#include "Provenance/Assertions/UnrealAssetInfoUtils.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/PerActionType/AssetPathChangedDetails.h"
#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Data/History/PerActionType/CreationByHumanDetails.h"
#include "Provenance/Data/History/PerActionType/EditByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByHumanDetails.h"
#include "Provenance/Data/History/PerActionType/EngineVersionChangedDetails.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Build/ParentArchiveUtils.h"
#include "Provenance/Data/History/PerActionType/PlacementDetails.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Provenance/Payload/AssetPathChangeInfoC2PA.h"
#include "Provenance/Sensitive/Publishing/SensitivePublishingC2PA.h"
#include "Provenance/Sensitive/SensitiveDataPlanC2PA.h"
#include "Provenance/Sensitive/SensitiveReferenceJsonUtilsC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::ProvenanceC2PA::ManifestFromHistoryDetail
{
/** Everything on the builder API reports success as 0 and every failure as -1. */
constexpr int32 SuccessCode = 0;

static FString SerializeJson(const TSharedRef<FJsonObject>& InObject)
{
	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(InObject, Writer);
	return Json;
}

static bool IsCreation(ERecordedActionType InType)
{
	return InType == ERecordedActionType::CreatedByHuman || InType == ERecordedActionType::CreatedByAI;
}

/**
 * @return Which ingredient each action names, and how that action relates it to the asset.
 *
 * The relationship follows from the action rather than from the ingredient, which is why it is derived here rather than
 * stored: a placement composes the asset out of what it names, and a generative pass feeds what it names to a model.
 */
static TMap<FString, EIngredientRelationshipC2PA> CollectNamedIngredients(const FManifestHistory& InHistory)
{
	static_assert(static_cast<int32>(ERecordedActionType::Count) == 8,
		"ERecordedActionType gained a value; say whether it names ingredients below.");

	TMap<FString, EIngredientRelationshipC2PA> Named;
	for (const FRecordedAction& Action : InHistory.Actions)
	{
		if (Action.Type == ERecordedActionType::Placed)
		{
			if (const FPlacementDetails* const Details = Action.Details.GetPtr<FPlacementDetails>())
			{
				for (const FString& Id : Details->IngredientIds)
				{
					Named.Add(Id, EIngredientRelationshipC2PA::ComponentOf);
				}
			}
			continue;
		}

		const TArray<FString>* Inputs = nullptr;
		if (const FCreationByAIDetails* const Creation = Action.Details.GetPtr<FCreationByAIDetails>())
		{
			Inputs = &Creation->InputIngredientIds;
		}
		else if (const FEditByAIDetails* const Edit = Action.Details.GetPtr<FEditByAIDetails>())
		{
			Inputs = &Edit->InputIngredientIds;
		}

		if (!Inputs)
		{
			continue;
		}

		for (const FString& Id : *Inputs)
		{
			Named.Add(Id, EIngredientRelationshipC2PA::InputTo);
		}
	}

	return Named;
}

/** @return Every disclosure index the actions refer to, skipping the actions that disclose nothing. */
static TArray<int32> CollectDisclosureIndices(const FManifestHistory& InHistory)
{
	TArray<int32> Indices;
	for (const FRecordedAction& Action : InHistory.Actions)
	{
		const FCreationByAIDetails* const Creation = Action.Details.GetPtr<FCreationByAIDetails>();
		const FEditByAIDetails* const Edit = Action.Details.GetPtr<FEditByAIDetails>();

		const int32 Index = Creation ? Creation->DisclosureIndex : (Edit ? Edit->DisclosureIndex : INDEX_NONE);
		if (Index != INDEX_NONE)
		{
			Indices.Add(Index);
		}
	}

	return Indices;
}

/**
 * Names the prompt ingredient for the action at InActionIndex, and the resource holding its text.
 *
 * Derived from the position rather than generated, so building the same history twice produces the same manifest. It can
 * stay that predictable because a caller cannot reach it: their own identifiers are labelled under
 * Keys::Unreal::Ingredients::CallerLabelPrefix, and these are not.
 *
 * The index is the action's position in the recorded history. The reader's index space is the presented list, which
 * hoists a creation to the front, so a prompt id must never be rebuilt from one of those. @see MakePresentedActions.
 */
static FString MakePromptIngredientId(int32 InActionIndex)
{
	return FString::Printf(TEXT("prompt-%d"), InActionIndex);
}

static FString MakePromptResourceId(int32 InActionIndex)
{
	return FString::Printf(TEXT("%s%d"), Keys::Unreal::Ingredients::PromptResourceIdPrefix, InActionIndex);
}

/**
 * @return How an action refers to the disclosure at InIndex - the specification's joined spelling.
 *
 * A repeat is `c2pa.ai-disclosure__N` where anything refers to it, and the *definition* states the same identity as the
 * base label beside `"instance": N`. The two are not interchangeable: writing the joined form into a definition makes
 * claim build append its index a second time, and the hashed URI it recorded then points nowhere.
 */
static FString MakeDisclosureLabel(int32 InIndex)
{
	return InIndex == 0
		? FString(Keys::Standard::Assertions::AiDisclosureLabel)
		: FString::Printf(TEXT("%s__%d"), Keys::Standard::Assertions::AiDisclosureLabel, InIndex);
}

/**
 * @return One entry of the definition's assertions array, as the InInstance'th of its kind.
 *
 * `created` because these are things Unreal is stating rather than carrying forward from somewhere else. It survives to
 * the signature without being re-asserted, because nothing restores this definition from an archive - which is what used
 * to demote every assertion to gathered. Both labels here are named in the signing context's
 * builder.created_assertion_labels, which matches base labels, so a repeat is covered by its base.
 *
 * No `kind`, so the data encodes as CBOR.
 */
static TSharedRef<FJsonValue> MakeCreatedAssertion(FStringView InLabel, int32 InInstance, const TSharedRef<FJsonObject>& InData)
{
	const TSharedRef<FJsonObject> Assertion = MakeShared<FJsonObject>();
	Assertion->SetStringField(TEXT("label"), FString(InLabel));
	Assertion->SetObjectField(TEXT("data"), InData);

	// Instance zero is the first of its kind, which the specification leaves unsuffixed and unnumbered.
	if (InInstance > 0)
	{
		Assertion->SetNumberField(TEXT("instance"), InInstance);
	}

	Assertion->SetBoolField(TEXT("created"), true);
	return MakeShared<FJsonValueObject>(Assertion);
}

/** Adds one external reference per value InSensitiveData references, numbered by position, and the context data beside them. */
static void AddSensitiveDataAssertions(TArray<TSharedPtr<FJsonValue>>& InOutAssertions, const FSensitiveDataPlanC2PA& InSensitiveData)
{
	if (InSensitiveData.References.IsEmpty())
	{
		return;
	}

	for (int32 Index = 0; Index < InSensitiveData.References.Num(); ++Index)
	{
		const TSharedRef<FJsonObject> ReferenceData = SensitiveReferenceJsonUtils::MakeReferenceData(InSensitiveData.References[Index]);
		InOutAssertions.Add(MakeCreatedAssertion(Keys::Standard::Assertions::ExternalReferenceLabel, Index, ReferenceData));
	}

	const TSharedRef<FJsonObject> ContextDataJson = SensitiveReferenceJsonUtils::MakeContextDataJson(InSensitiveData.ContextData);
	InOutAssertions.Add(MakeCreatedAssertion(Keys::Unreal::Assertions::SensitiveDataLabel, /*InInstance*/ 0, ContextDataJson));
}

/**
 * @return One ingredient per prompt the manifest states. A sensitive one names its external reference instead of a
 * resource holding its text.
 */
static TArray<TSharedPtr<FJsonValue>> MakePromptIngredients(TConstArrayView<FPublishedActionC2PA> InPublishedActions)
{
	TArray<TSharedPtr<FJsonValue>> Ingredients;
	for (int32 Index = 0; Index < InPublishedActions.Num(); ++Index)
	{
		const TOptional<FPublishedPromptC2PA>& Prompt = InPublishedActions[Index].Prompt;
		if (!Prompt)
		{
			continue;
		}

		const FString Id = MakePromptIngredientId(Index);
		const TSharedRef<FJsonObject> Ingredient = Prompt->ReferenceLabel.IsEmpty()
			? IngredientMetaData::MakePromptIngredientObject(Id, MakePromptResourceId(Index))
			: IngredientMetaData::MakeSensitivePromptIngredientObject(Id, Prompt->ReferenceLabel);
		Ingredients.Add(MakeShared<FJsonValueObject>(Ingredient));
	}

	return Ingredients;
}

/**
 * @return The definition every manifest built from a history starts from.
 *
 * Everything unreachable by a direct builder call is here, because the definition is the only way in: the C FFI exports
 * nothing that adds an assertion, sets a title, or points at a thumbnail.
 *
 * @param bInIncludeThumbnail Decided by the caller rather than here, because AddDefinitionResources has to reach the
 * same answer: a definition pointing at a resource nobody registered fails claim build naming neither.
 */
static FString MakeDefinitionJson(
	const FManifestHistory& InHistory,
	const FEngineIdentitySettings& InEngineIdentity,
	bool bInIncludeThumbnail,
	const FSensitiveDataPlanC2PA& InSensitiveData,
	TConstArrayView<FPublishedActionC2PA> InPublishedActions
	)
{
	// Down to the changelist at least, because a version alone cannot tell two builds of the same release apart. The
	// branch is what makes a changelist unambiguous, and also puts an internal name in a signed manifest, so whether it
	// is disclosed is the project's decision rather than this code's.
	const EVersionComponent LastComponent = InEngineIdentity.bIncludeBranchName ? EVersionComponent::Branch : EVersionComponent::Changelist;

	const TSharedRef<FJsonObject> Generator = MakeShared<FJsonObject>();
	Generator->SetStringField(TEXT("name"), Keys::Unreal::ClaimGeneratorName);
	Generator->SetStringField(TEXT("version"), EngineVersionUtils::GetEngineVersion().ToString(LastComponent));

	const TSharedRef<FJsonObject> Definition = MakeShared<FJsonObject>();
	Definition->SetArrayField(TEXT("claim_generator_info"), { MakeShared<FJsonValueObject>(Generator) });

	TArray<TSharedPtr<FJsonValue>> Assertions;

	// The title and the assertion are re-derived from the same information rather than one being copied from whatever a
	// previous manifest happened to hold, so the two cannot end up saying different things.
	const FString Title = UnrealAssetInfoUtils::MakeTitle(InHistory.MetaData.AssetInfo);
	if (!Title.IsEmpty())
	{
		Definition->SetStringField(TEXT("title"), Title);
	}

	if (InHistory.MetaData.bHasAssetInfo)
	{
		const TSharedRef<FJsonObject> AssetInfoData = UnrealAssetInfoUtils::MakeAssertionData(InHistory.MetaData.AssetInfo);
		Assertions.Add(MakeCreatedAssertion(Keys::Unreal::Assertions::AssetInfoLabel, /*InInstance*/ 0, AssetInfoData));
	}

	// The build that recorded last, which is the one this manifest's Unreal data is in the shape of. Absent only where
	// nothing has ever been recorded, which is a history that cannot be built into a manifest anyway.
	if (InHistory.MetaData.Engine.IsSet())
	{
		const TSharedRef<FJsonObject> EngineData = EngineIdentityAssertion::MakeAssertionData(
			InHistory.MetaData.Engine, InHistory.MetaData.FormatVersion, InEngineIdentity
			);
		Assertions.Add(MakeCreatedAssertion(Keys::Unreal::Assertions::EngineLabel, /*InInstance*/ 0, EngineData));
	}

	// One assertion per distinct disclosure, numbered by position. Position is the identity: it decides both the instance
	// written here and the label the actions refer to.
	for (int32 Index = 0; Index < InHistory.Disclosures.Num(); ++Index)
	{
		const AssetProvenance::FAIUsageDisclosure Disclosure = HistoryConversionUtils::ToPublic(InHistory.Disclosures[Index]);
		Assertions.Add(MakeCreatedAssertion(Keys::Standard::Assertions::AiDisclosureLabel, Index, AiDisclosureAssertion::MakeAiDisclosureObject(Disclosure)));
	}

	AddSensitiveDataAssertions(Assertions, InSensitiveData);

	if (!Assertions.IsEmpty())
	{
		Definition->SetArrayField(TEXT("assertions"), MoveTemp(Assertions));
	}

	// The prompts, and only the prompts. Everything else describes bytes, and bytes reach a builder through a stream
	// rather than through a definition - a prompt is its own text, so it needs no stream and can simply be stated here.
	TArray<TSharedPtr<FJsonValue>> Ingredients = MakePromptIngredients(InPublishedActions);
	if (!Ingredients.IsEmpty())
	{
		Definition->SetArrayField(TEXT("ingredients"), MoveTemp(Ingredients));
	}

	if (bInIncludeThumbnail)
	{
		WorkingStoreJsonUtils::SetThumbnailRef(*Definition, InHistory.MetaData.ThumbnailMimeType, Keys::Unreal::ThumbnailResourceId);
	}

	return SerializeJson(Definition);
}

/**
 * Registers bytes under a name the definition can point at, which is how anything binary reaches a manifest.
 *
 * @param InBytes Must outlive the call.
 * @param InWhat Completes "Could not register ... as a builder resource" for the log.
 */
static bool AddResource(C2paFFI::FC2paBuilder& InBuilder, FStringView InResourceId, FMemoryView InBytes, FStringView InWhat)
{
	const TUniquePtr<FC2paMemoryStream> ResourceStream = FC2paMemoryStream::CreateForRead(InBytes);
	if (!ResourceStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over %ls. %ls", *FString(InWhat), *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const FString ResourceId(InResourceId);
	const auto ResourceIdUtf8 = StringCast<UTF8CHAR>(*ResourceId);
	if (C2paFFI::c2pa_builder_add_resource(&InBuilder, reinterpret_cast<const char*>(ResourceIdUtf8.Get()), ResourceStream->GetStream()) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not register %ls as a builder resource. %ls", *FString(InWhat), *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/**
 * Hands an ingredient archive to the builder, restating what this manifest says about it.
 *
 * Added through the stream call rather than c2pa_builder_add_ingredient_from_archive because only that form takes JSON,
 * and the relationship has to be restated: an archive captured from another asset says parentOf, which is what that
 * asset's own next manifest meant, and not what this one means by it. Adding from an archive merges the supplied JSON
 * over what the archive carries with the caller winning, which is what makes the override legal rather than lucky.
 */
static bool AddIngredientArchive(
	C2paFFI::FC2paBuilder& InBuilder,
	FMemoryView InArchive,
	const FString& InIngredientJson,
	const FString& InIngredientId)
{
	const TUniquePtr<FC2paMemoryStream> ArchiveStream = FC2paMemoryStream::CreateForRead(InArchive);
	if (!ArchiveStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over ingredient '%ls'. %ls",
			*InIngredientId, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const auto IngredientJsonUtf8 = StringCast<UTF8CHAR>(*InIngredientJson);
	const auto ArchiveMimeTypeUtf8 = StringCast<UTF8CHAR>(Keys::Standard::ManifestStoreMimeType);
	if (C2paFFI::c2pa_builder_add_ingredient_from_stream(
		&InBuilder,
		reinterpret_cast<const char*>(IngredientJsonUtf8.Get()),
		reinterpret_cast<const char*>(ArchiveMimeTypeUtf8.Get()),
		ArchiveStream->GetStream()) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not add ingredient '%ls' from its archive. %ls",
			*InIngredientId, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/** Everything about the parent ingredient - its label, its JSON, and how it was captured - belongs to ParentArchiveUtils. */

/**
 * Registers the thumbnail and the text of every prompt written as recorded, which the definition already points at by name.
 *
 * @param bInIncludeThumbnail Must be whatever MakeDefinitionJson was given. Registering bytes the definition does not
 * point at merely wastes them; the other way round fails the whole claim build.
 */
static bool AddDefinitionResources(
	C2paFFI::FC2paBuilder& InBuilder,
	const FManifestHistory& InHistory,
	bool bInIncludeThumbnail,
	TConstArrayView<FPublishedActionC2PA> InPublishedActions
	)
{
	if (bInIncludeThumbnail
		&& !AddResource(InBuilder, Keys::Unreal::ThumbnailResourceId, MakeMemoryView(InHistory.MetaData.Thumbnail), TEXT("the asset's thumbnail")))
	{
		return false;
	}

	for (int32 Index = 0; Index < InPublishedActions.Num(); ++Index)
	{
		const TOptional<FPublishedPromptC2PA>& Prompt = InPublishedActions[Index].Prompt;
		if (!Prompt || Prompt->Text.IsEmpty())
		{
			continue;
		}

		// UTF-8 rather than the engine's own encoding: these bytes are what a reader of the manifest gets, and text/plain
		// is read as UTF-8 by everything that will look at it. The conversion has to outlive the call that reads it.
		const auto PromptUtf8 = StringCast<UTF8CHAR>(*Prompt->Text);
		if (!AddResource(InBuilder, MakePromptResourceId(Index), MakeMemoryView(PromptUtf8.Get(), PromptUtf8.Length()), TEXT("a prompt's text")))
		{
			return false;
		}
	}

	return true;
}

/** Hands over the parent, then every ingredient an action names, in the order the history holds them. */
static bool AddIngredients(
	C2paFFI::FC2paBuilder& InBuilder,
	const FManifestHistory& InHistory,
	TConstArrayView<uint8> InParentIngredientArchive,
	const TMap<FString, EIngredientRelationshipC2PA>& InNamedIngredients,
	TConstArrayView<FPublishedIngredientC2PA> InPublishedIngredients)
{
	if (!InParentIngredientArchive.IsEmpty()
		&& !AddIngredientArchive(
				InBuilder,
				MakeMemoryView(InParentIngredientArchive.GetData(), InParentIngredientArchive.Num()),
				ParentArchiveUtils::MakeParentIngredientJson(),
				Keys::Unreal::Ingredients::ParentLabel))
	{
		return false;
	}

	for (int32 Index = 0; Index < InHistory.Ingredients.Num(); ++Index)
	{
		const FArchivedIngredient& Ingredient = InHistory.Ingredients[Index];
		const EIngredientRelationshipC2PA* const Relationship = InNamedIngredients.Find(Ingredient.ID);
		if (!Relationship)
		{
			// Already reported by ValidateHistory. Skipped rather than added, because an ingredient no action references
			// is a manifest the specification forbids and no validator catches.
			continue;
		}

		// The relationship is restated from the action that names it, so whatever the archive baked in when the bytes were
		// captured does not decide what this manifest means by the ingredient. The same goes for the metadata, which
		// replaces the archive's whole and so drops sensitive custom data the archive may still carry.
		const FPublishedIngredientC2PA& Published = InPublishedIngredients[Index];
		const TSharedPtr<FJsonObject> IngredientObject = IngredientMetaData::MakeIngredientObject(
			Ingredient.ID,
			Ingredient.Label,
			Ingredient.Description,
			Ingredient.Tags,
			Published.CustomData,
			*Relationship,
			Published.SensitiveDataLabels
			);
		if (!IngredientObject)
		{
			return false;
		}

		if (!AddIngredientArchive(
				InBuilder, MakeMemoryView(Ingredient.Archive), SerializeJson(IngredientObject.ToSharedRef()), Ingredient.ID))
		{
			return false;
		}
	}

	return true;
}

/**
 * @return What an action names InRecordedIds by, which is their labels rather than the identifiers the history holds.
 *
 * The history keeps a caller's identifier as they wrote it. An action resolves against the ingredient's label, and a
 * caller's label is prefixed, so every id crossing from one to the other passes through here.
 */
static TArray<FString> MakeCallerIngredientLabels(TConstArrayView<FString> InRecordedIds)
{
	TArray<FString> Labels;
	Labels.Reserve(InRecordedIds.Num());
	for (const FString& Id : InRecordedIds)
	{
		Labels.Add(IngredientMetaData::MakeCallerIngredientLabel(Id));
	}

	return Labels;
}

/** @return Every ingredient the generative action at InActionIndex fed to a model, its prompt included, named as it is labelled. */
static TArray<FString> CollectGenerativeInputIds(
	int32 InActionIndex, const FPublishedActionC2PA& InPublished, TConstArrayView<FString> InRecordedInputs
	)
{
	TArray<FString> Ids;
	Ids.Reserve(InRecordedInputs.Num() + 1);

	// Bare, where the caller's are prefixed: this one is ours, and the prefix is what keeps the two apart.
	if (InPublished.Prompt)
	{
		Ids.Add(MakePromptIngredientId(InActionIndex));
	}

	Ids.Append(MakeCallerIngredientLabels(InRecordedInputs));
	return Ids;
}

static bool AddCreationByHuman(C2paFFI::FC2paBuilder& InBuilder, const FInstancedStruct& InDetails, const FPublishedActionC2PA& InPublished)
{
	const FCreationByHumanDetails* const Details = InDetails.GetPtr<FCreationByHumanDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded creation carries no details, so nothing could be written for it.");
		return false;
	}

	const EDigitalSourceTypeC2PA SourceType = DigitalSourceTypeUtils::ToDigitalSourceType(Details->SourceType);
	return BuiltInActions::AddCreatedAction(InBuilder, InPublished.Common, SourceType, { .SensitiveDataLabels = InPublished.SensitiveDataLabels });
}

static bool AddCreationByAI(
	C2paFFI::FC2paBuilder& InBuilder, int32 InActionIndex, const FInstancedStruct& InDetails, const FPublishedActionC2PA& InPublished
	)
{
	const FCreationByAIDetails* const Details = InDetails.GetPtr<FCreationByAIDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded generative creation carries no details, so nothing could be written for it.");
		return false;
	}

	const TArray<FString> IngredientIds = CollectGenerativeInputIds(InActionIndex, InPublished, Details->InputIngredientIds);
	const FString DisclosureLabel = Details->DisclosureIndex == INDEX_NONE ? FString() : MakeDisclosureLabel(Details->DisclosureIndex);
	constexpr EDigitalSourceTypeC2PA AiCreationSourceType = EDigitalSourceTypeC2PA::TrainedAlgorithmicMedia;
	return BuiltInActions::AddCreatedAction(InBuilder, InPublished.Common, AiCreationSourceType, {
		.IngredientIds = IngredientIds,
		.AiDisclosureLabel = DisclosureLabel,
		.SensitiveDataLabels = InPublished.SensitiveDataLabels
	});
}

static bool AddEditByHuman(C2paFFI::FC2paBuilder& InBuilder, const FInstancedStruct& InDetails, const FPublishedActionC2PA& InPublished)
{
	const FEditByHumanDetails* const Details = InDetails.GetPtr<FEditByHumanDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded edit carries no details, so nothing could be written for it.");
		return false;
	}

	const EDigitalSourceTypeC2PA SourceType = DigitalSourceTypeUtils::ToDigitalSourceType(Details->EditType);
	return BuiltInActions::AddEditedAction(InBuilder, InPublished.Common, SourceType, { .SensitiveDataLabels = InPublished.SensitiveDataLabels });
}

static bool AddEditByAI(
	C2paFFI::FC2paBuilder& InBuilder, int32 InActionIndex, const FInstancedStruct& InDetails, const FPublishedActionC2PA& InPublished
	)
{
	const FEditByAIDetails* const Details = InDetails.GetPtr<FEditByAIDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded generative edit carries no details, so nothing could be written for it.");
		return false;
	}

	const TArray<FString> IngredientIds = CollectGenerativeInputIds(InActionIndex, InPublished, Details->InputIngredientIds);
	const FString DisclosureLabel = Details->DisclosureIndex == INDEX_NONE ? FString() : MakeDisclosureLabel(Details->DisclosureIndex);
	const EDigitalSourceTypeC2PA SourceType = DigitalSourceTypeUtils::ToDigitalSourceType(Details->EditType);
	return BuiltInActions::AddEditedAction(InBuilder, InPublished.Common, SourceType, {
		.IngredientIds = IngredientIds,
		.AiDisclosureLabel = DisclosureLabel,
		.SensitiveDataLabels = InPublished.SensitiveDataLabels
	});
}

static bool AddPlacement(C2paFFI::FC2paBuilder& InBuilder, const FInstancedStruct& InDetails, const FPublishedActionC2PA& InPublished)
{
	const FPlacementDetails* const Details = InDetails.GetPtr<FPlacementDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded placement carries no details, so nothing could be written for it.");
		return false;
	}

	const TArray<FString> IngredientIds = MakeCallerIngredientLabels(Details->IngredientIds);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = DigitalSourceTypeUtils::ToDigitalSourceType(Details->SourceType);
	return BuiltInActions::AddPlacedAction(InBuilder, InPublished.Common, SourceType, {
		.IngredientIds = IngredientIds,
		.SensitiveDataLabels = InPublished.SensitiveDataLabels
	});
}

static bool AddAssetPathChange(C2paFFI::FC2paBuilder& InBuilder, const FInstancedStruct& InDetails)
{
	const FAssetPathChangedDetails* const Details = InDetails.GetPtr<FAssetPathChangedDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded path change carries no details, so nothing could be written for it.");
		return false;
	}

	return AssetPathChange::AddAssetPathChangedAction(InBuilder, Details->NewAssetPath);
}

static bool AddEngineVersionChange(
	C2paFFI::FC2paBuilder& InBuilder, const FInstancedStruct& InDetails, const FEngineIdentitySettings& InEngineIdentity
	)
{
	const FEngineVersionChangedDetails* const Details = InDetails.GetPtr<FEngineVersionChangedDetails>();
	if (!Details)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A recorded engine change carries no details, so nothing could be written for it.");
		return false;
	}

	return EngineVersionChangedAction::AddEngineVersionChangedAction(InBuilder, Details->PreviousEngine, InEngineIdentity);
}

/** Writes one recorded action, dispatching on what kind it says it is. Gets only what the manifest may state about it. */
static bool AddRecordedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	int32 InActionIndex,
	ERecordedActionType InType,
	const FInstancedStruct& InDetails,
	const FPublishedActionC2PA& InPublished,
	const FEngineIdentitySettings& InEngineIdentity
	)
{
	static_assert(static_cast<int32>(ERecordedActionType::Count) == 8,
		"ERecordedActionType gained a value; give it a way to reach a manifest below.");

	switch (InType)
	{
	case ERecordedActionType::CreatedByHuman: return AddCreationByHuman(InBuilder, InDetails, InPublished);
	case ERecordedActionType::CreatedByAI: return AddCreationByAI(InBuilder, InActionIndex, InDetails, InPublished);
	case ERecordedActionType::Placed: return AddPlacement(InBuilder, InDetails, InPublished);
	case ERecordedActionType::EditedByHuman: return AddEditByHuman(InBuilder, InDetails, InPublished);
	case ERecordedActionType::EditedByAI: return AddEditByAI(InBuilder, InActionIndex, InDetails, InPublished);
	case ERecordedActionType::Converted: return BuiltInActions::AddConvertedAction(InBuilder);
	case ERecordedActionType::AssetPathChanged: return AddAssetPathChange(InBuilder, InDetails);
	case ERecordedActionType::EngineVersionChanged: return AddEngineVersionChange(InBuilder, InDetails, InEngineIdentity);
	default: checkNoEntry(); return false;
	}
}

/**
 * Replays the history, preceded by the c2pa.opened a parent obliges.
 *
 * The library moves whichever of c2pa.created and c2pa.opened is present to the front whatever order it arrives in, so
 * writing the opened first is what reads well rather than what is enforced.
 */
static bool AddActions(
	C2paFFI::FC2paBuilder& InBuilder,
	const FManifestHistory& InHistory,
	bool bInHasParent,
	const FEngineIdentitySettings& InEngineIdentity,
	TConstArrayView<FPublishedActionC2PA> InPublishedActions
	)
{
	if (bInHasParent && !BuiltInActions::AddOpenedAction(InBuilder, Keys::Unreal::Ingredients::ParentLabel))
	{
		return false;
	}

	for (int32 Index = 0; Index < InHistory.Actions.Num(); ++Index)
	{
		const FRecordedAction& Action = InHistory.Actions[Index];
		if (!AddRecordedAction(InBuilder, Index, Action.Type, Action.Details, InPublishedActions[Index], InEngineIdentity))
		{
			return false;
		}
	}

	return true;
}
}

namespace UE::ProvenanceC2PA::ManifestFromHistory
{
bool ValidateHistory(const FManifestHistory& InHistory, bool bInHasParent)
{
	bool bIsValid = true;

	int32 CreationCount = 0;
	for (const FRecordedAction& Action : InHistory.Actions)
	{
		CreationCount += ManifestFromHistoryDetail::IsCreation(Action.Type) ? 1 : 0;
	}

	if (CreationCount > 1)
	{
		UE_LOGF(LogProvenanceC2PA, Warning,
			"This history records %d creations, and a manifest may state at most one of being created or opened.",
			CreationCount);
		bIsValid = false;
	}

	if (CreationCount > 0 && bInHasParent)
	{
		// The check the Create and Edit intents used to make for us, in both directions, at claim build.
		UE_LOGF(LogProvenanceC2PA, Warning,
			"This history records a creation and also continues an earlier version, and a manifest cannot say both.");
		bIsValid = false;
	}

	const TMap<FString, EIngredientRelationshipC2PA> Named = ManifestFromHistoryDetail::CollectNamedIngredients(InHistory);
	for (const TPair<FString, EIngredientRelationshipC2PA>& Reference : Named)
	{
		const bool bExists = InHistory.Ingredients.ContainsByPredicate(
			[&Reference](const FArchivedIngredient& InIngredient)
			{
				// Case sensitively, since an identifier reaches a manifest as written and two differing only in case are
				// two ingredients rather than one.
				return InIngredient.ID.Equals(Reference.Key, ESearchCase::CaseSensitive);
			});
		if (!bExists)
		{
			UE_LOGF(LogProvenanceC2PA, Warning,
				"An action names the ingredient '%ls', which this history does not hold. Naming one that is missing fails the whole signature.",
				*Reference.Key);
			bIsValid = false;
		}
	}

	for (const FArchivedIngredient& Ingredient : InHistory.Ingredients)
	{
		if (Ingredient.Archive.IsEmpty())
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "The ingredient '%ls' was never captured, so there is nothing to hand over for it.", *Ingredient.ID);
			bIsValid = false;
		}

		if (!Named.Contains(Ingredient.ID))
		{
			// Section 18.16.3 obliges an action to reference every ingredient. Nothing generates the missing one with the
			// auto-action settings off, and no validator catches its absence, so saying so here is the only warning there is.
			UE_LOGF(LogProvenanceC2PA, Warning,
				"The ingredient '%ls' is not named by any action, so it would sit in the manifest unreferenced.",
				*Ingredient.ID);
			bIsValid = false;
		}
	}

	const TArray<int32> DisclosureIndices = ManifestFromHistoryDetail::CollectDisclosureIndices(InHistory);
	for (const int32 Index : DisclosureIndices)
	{
		if (!InHistory.Disclosures.IsValidIndex(Index))
		{
			UE_LOGF(LogProvenanceC2PA, Warning,
				"An action refers to the disclosure at %d, and this history holds %d. The label it would write names an assertion the manifest never states.",
				Index, InHistory.Disclosures.Num()
				);
			bIsValid = false;
		}
	}

	return bIsValid;
}

C2paFFI::FC2paBuilder* BuildManifest(
	C2paFFI::C2paContext& InContext,
	const FManifestHistory& InHistory,
	TConstArrayView<uint8> InParentIngredientArchive,
	const FEngineIdentitySettings& InEngineIdentity,
	const FProvenanceThumbnailSettings& InThumbnailSettings,
	const FSensitiveDataPlanC2PA& InSensitiveData)
{
	// The plan names values by their position in the History it was made from. A plan from another version would publish
	// the wrong values in plaintext and leave others out.
	const bool bIsPlanForThisHistory = InSensitiveData.HistoryVersion == InHistory.Version;
	if (!ensureMsgf(bIsPlanForThisHistory, TEXT("The sensitive data plan was made from another version of the history.")))
	{
		UE_LOGF(LogProvenanceC2PA, Error, "The sensitive data plan was made from another version of the history, so no manifest was built.");
		return nullptr;
	}

	// Settled once and handed to both halves rather than tested in each: the definition's reference and the resource it
	// names have to agree, and a reference to a resource nobody registered fails claim build naming neither of them.
	const bool bIncludeThumbnail = InThumbnailSettings.bAllowThumbnails && !InHistory.MetaData.Thumbnail.IsEmpty();

	const bool bHasParent = !InParentIngredientArchive.IsEmpty();

	if (!ValidateHistory(InHistory, bHasParent))
	{
		// Refused here rather than left to fail inside claim build, which reports an id it cannot resolve and nothing
		// about where it came from.
		return nullptr;
	}

	// Everything below writes from these, so no step can reach a sensitive value the plan holds back.
	const TArray<FPublishedActionC2PA> PublishedActions = SensitivePublishing::PublishActions(InHistory, InSensitiveData);
	const TArray<FPublishedIngredientC2PA> PublishedIngredients = SensitivePublishing::PublishIngredients(InHistory, InSensitiveData);

	C2paFFI::FC2paBuilder* const UndefinedBuilder = C2paFFI::c2pa_builder_from_context(&InContext);
	if (!UndefinedBuilder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA builder. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	// c2pa_builder_with_definition consumes the builder it is given, releasing it on failure too, so UndefinedBuilder
	// must never be freed here.
	const FString DefinitionJson = ManifestFromHistoryDetail::MakeDefinitionJson(
		InHistory, InEngineIdentity, bIncludeThumbnail, InSensitiveData, PublishedActions
		);
	const auto DefinitionJsonUtf8 = StringCast<UTF8CHAR>(*DefinitionJson);
	C2paFFI::FC2paBuilder* const Builder = C2paFFI::c2pa_builder_with_definition(
		UndefinedBuilder, reinterpret_cast<const char*>(DefinitionJsonUtf8.Get()));
	if (!Builder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not apply the manifest definition. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	// Everything past here can fail, and a half-built builder is not one to hand back.
	bool bBuilt = false;
	ON_SCOPE_EXIT
	{
		if (!bBuilt)
		{
			C2paFFI::c2pa_free(Builder);
		}
	};

	// Resources after the definition rather than before, so that what the definition points at is registered against the
	// builder that holds it. A definition naming a resource nobody registered fails at claim build, naming neither the
	// reference nor the identifier.
	const TMap<FString, EIngredientRelationshipC2PA> Named = ManifestFromHistoryDetail::CollectNamedIngredients(InHistory);
	if (!ManifestFromHistoryDetail::AddDefinitionResources(*Builder, InHistory, bIncludeThumbnail, PublishedActions)
		|| !ManifestFromHistoryDetail::AddIngredients(*Builder, InHistory, InParentIngredientArchive, Named, PublishedIngredients)
		|| !ManifestFromHistoryDetail::AddActions(*Builder, InHistory, bHasParent, InEngineIdentity, PublishedActions))
	{
		return nullptr;
	}

	bBuilt = true;
	return Builder;
}
}

#endif // WITH_C2PA
