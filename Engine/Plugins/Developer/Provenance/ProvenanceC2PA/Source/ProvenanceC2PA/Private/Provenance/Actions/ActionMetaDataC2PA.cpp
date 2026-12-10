// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/ActionMetaDataC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Misc/DateTime.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Payload/UnrealCustomDataC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::ActionMetaDataDetail
{
/**
 * @return The assertion InUri names, or empty if it names none.
 *
 * A JUMBF URI reads as a path, and the assertion's label is the segment after the one saying it is an assertion - so
 * `self#jumbf=c2pa.assertions/c2pa.ingredient.v3__1` names `c2pa.ingredient.v3__1`. Taking the last segment is enough
 * for both the relative form and the absolute one, which differ only in what comes before it.
 */
static FString MakeAssertionLabelFromUri(const FString& InUri)
{
	int32 LastSeparator = INDEX_NONE;
	if (!InUri.FindLastChar(TEXT('/'), LastSeparator))
	{
		return FString();
	}

	return InUri.RightChop(LastSeparator + 1);
}

/** @return Whether the action needs a parameters object at all, which it does not when nothing would go in one. */
static bool NeedsParameters(const ActionMetaData::FActionContent& InContent, const FRecordedActionData& InActionData)
{
	return !InActionData.Tags.IsEmpty()
		|| !InActionData.CustomData.IsEmpty()
		|| !InContent.IngredientIds.IsEmpty()
		|| !InContent.AiDisclosureLabel.IsEmpty()
		|| !InContent.SensitiveDataLabels.IsEmpty();
}

/**
 * Fills in the action's parameters object.
 *
 * @return Whether everything could be written. The reason for a failure is already logged.
 */
static bool WriteParameters(
	FJsonObject& InOutParameters,
	const ActionMetaData::FActionContent& InContent,
	const FRecordedActionData& InActionData)
{
	UnrealCustomData::WriteTags(InOutParameters, InActionData.Tags);
	if (!UnrealCustomData::WriteCustomData(InOutParameters, InActionData.CustomData))
	{
		return false;
	}
	UnrealCustomData::WriteSensitiveDataLink(InOutParameters, InContent.SensitiveDataLabels);

	if (!InContent.IngredientIds.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> IdValues;
		IdValues.Reserve(InContent.IngredientIds.Num());
		for (const FString& Label : InContent.IngredientIds)
		{
			IdValues.Add(MakeShared<FJsonValueString>(Label));
		}

		InOutParameters.SetArrayField(TEXT("ingredientIds"), MoveTemp(IdValues));
	}

	if (!InContent.AiDisclosureLabel.IsEmpty())
	{
		InOutParameters.SetStringField(Keys::Unreal::CustomData::AiDisclosureKey, FString(InContent.AiDisclosureLabel));
	}

	return true;
}

/**
 * @return The tool InAction names, with its version where it gives one. The v2 standard names it with an object holding
 * a name and a version, v1 with a plain string, and a manifest from another tool may use either.
 */
static FString ReadSoftwareAgent(const FJsonObject& InAction)
{
	FString Agent;
	if (InAction.TryGetStringField(TEXT("softwareAgent"), Agent))
	{
		return Agent;
	}

	const TSharedPtr<FJsonObject>* AgentObject = nullptr;
	if (!InAction.TryGetObjectField(TEXT("softwareAgent"), AgentObject))
	{
		return FString();
	}

	FString Name;
	FString Version;
	(*AgentObject)->TryGetStringField(TEXT("name"), Name);
	(*AgentObject)->TryGetStringField(TEXT("version"), Version);
	return Version.IsEmpty() ? Name : FString::Printf(TEXT("%s %s"), *Name, *Version);
}

/** @return InValue as a person would read it: a string as it is, anything else as condensed JSON. */
static FString ReadParameterValueText(const TSharedPtr<FJsonValue>& InValue)
{
	FString Text;
	if (!InValue.IsValid() || InValue->TryGetString(Text))
	{
		return Text;
	}

	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(InValue, FString(), Writer);
	return Text;
}

/**
 * Reads every parameter but the references to ingredients, which a generic read answers as ingredients of their own -
 * "ingredients" in v2, "ingredient" in v1.
 */
static void ReadParameters(const FJsonObject& InAction, TArray<TPair<FString, FString>>& OutParameters)
{
	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	if (!InAction.TryGetObjectField(TEXT("parameters"), Parameters))
	{
		return;
	}

	// FStringType rather than FString: the key type depends on how the Json module was configured.
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Parameter : (*Parameters)->Values)
	{
		const FStringView Key(*Parameter.Key);
		if (Key == TEXTVIEW("ingredients") || Key == TEXTVIEW("ingredient"))
		{
			continue;
		}

		OutParameters.Emplace(FString(Key), ReadParameterValueText(Parameter.Value));
	}
}

/** Reads the fields an action carries whoever wrote it, which is all a generic read gets and where an Unreal one starts. */
static void ReadCommon(const FJsonObject& InAction, AssetProvenance::FBaseActionData& InOutActionData)
{
	InAction.TryGetStringField(TEXT("description"), InOutActionData.Description);
	InOutActionData.SoftwareAgent = ReadSoftwareAgent(InAction);

	FString When;
	if (!InAction.TryGetStringField(TEXT("when"), When))
	{
		return;
	}

	FDateTime TimeUtc;
	if (FDateTime::ParseIso8601(*When, TimeUtc))
	{
		// ParseIso8601 applies whatever offset the value carried, so the result is UTC whichever one was written.
		InOutActionData.TimeUtc = TimeUtc;
	}
	else
	{
		// The standard requires an offset and nothing enforces it, so a value written without one arrives here.
		UE_LOGF(LogProvenanceC2PA, Warning, "This action is stamped '%ls', which is not a time this can read.", *When);
	}
}
}

namespace UE::ProvenanceC2PA::ActionMetaData
{
TSharedPtr<FJsonObject> MakeActionObject(const FActionContent& InContent, const FRecordedActionData& InActionData)
{
	const TSharedRef<FJsonObject> Action = MakeShared<FJsonObject>();
	Action->SetStringField(TEXT("action"), FString(InContent.ActionName));

	if (!InActionData.Description.IsEmpty())
	{
		// The v2 action's own description, rather than the v1 parameters.description the library still accepts.
		Action->SetStringField(TEXT("description"), InActionData.Description);
	}

	const TOptional<FDateTime> TimeUtc = InActionData.GetTimeUtc();
	if (TimeUtc)
	{
		// ToIso8601 appends Z without consulting the value, so this is only true because the field is UTC by contract.
		// A local time reaching here is published as though it were UTC and signed that way. @see IActionMetaDataBuilder.
		Action->SetStringField(TEXT("when"), TimeUtc->ToIso8601());
	}

	if (InContent.SourceType)
	{
		Action->SetStringField(TEXT("digitalSourceType"), FString(DigitalSourceTypeUtils::ToIri(*InContent.SourceType)));
	}

	// No parameters object rather than an empty one, which reads as a claim that the action takes parameters.
	if (!ActionMetaDataDetail::NeedsParameters(InContent, InActionData))
	{
		return Action;
	}

	const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
	if (!ActionMetaDataDetail::WriteParameters(*Parameters, InContent, InActionData))
	{
		return nullptr;
	}

	Action->SetObjectField(TEXT("parameters"), Parameters);
	return Action;
}

AssetProvenance::FBaseActionData ReadBaseFromAction(const FJsonObject& InAction)
{
	AssetProvenance::FBaseActionData ActionData;
	ActionMetaDataDetail::ReadCommon(InAction, ActionData);

	// Only here: an Unreal read takes its parameters apart into tags and custom data instead.
	ActionMetaDataDetail::ReadParameters(InAction, ActionData.Parameters);
	return ActionData;
}

AssetProvenance::FUnrealActionData ReadUnrealFromAction(const FJsonObject& InAction)
{
	AssetProvenance::FUnrealActionData ActionData;
	ActionMetaDataDetail::ReadCommon(InAction, ActionData);

	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	if (InAction.TryGetObjectField(TEXT("parameters"), Parameters))
	{
		UnrealCustomData::ReadTags(**Parameters, ActionData.Tags);
		UnrealCustomData::ReadCustomData(**Parameters, ActionData.CustomData);
	}

	return ActionData;
}

TOptional<EDigitalSourceTypeC2PA> ReadDigitalSourceType(const FJsonObject& InAction)
{
	FString Iri;
	if (!InAction.TryGetStringField(TEXT("digitalSourceType"), Iri) || Iri.IsEmpty())
	{
		return {};
	}

	const EDigitalSourceTypeC2PA SourceType = DigitalSourceTypeUtils::FindDigitalSourceType(Iri);
	if (SourceType == EDigitalSourceTypeC2PA::Other)
	{
		// The vocabulary is IPTC's and grows independently of Unreal, and a manifest may have been written by anything.
		// Worth noting, not worth warning about.
		UE_LOGF(LogProvenanceC2PA, Verbose, "This action says the work was performed by '%ls', which Unreal does not describe.", *Iri);
	}

	return SourceType;
}

TArray<FString> ReadIngredientAssertionLabels(const FJsonObject& InAction)
{
	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* References = nullptr;
	if (!InAction.TryGetObjectField(TEXT("parameters"), Parameters)
		|| !(*Parameters)->TryGetArrayField(TEXT("ingredients"), References))
	{
		return {};
	}

	TArray<FString> Labels;
	Labels.Reserve(References->Num());
	for (const TSharedPtr<FJsonValue>& Reference : *References)
	{
		const TSharedPtr<FJsonObject>* ReferenceObject = nullptr;
		FString Uri;
		if (!Reference || !Reference->TryGetObject(ReferenceObject) || !(*ReferenceObject)->TryGetStringField(TEXT("url"), Uri))
		{
			continue;
		}

		const FString Label = ActionMetaDataDetail::MakeAssertionLabelFromUri(Uri);
		if (!Label.IsEmpty())
		{
			Labels.Add(Label);
		}
	}

	return Labels;
}

FString ReadAiDisclosureLabel(const FJsonObject& InAction)
{
	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	FString Label;
	if (InAction.TryGetObjectField(TEXT("parameters"), Parameters))
	{
		(*Parameters)->TryGetStringField(Keys::Unreal::CustomData::AiDisclosureKey, Label);
	}

	return Label;
}
}

#endif // WITH_C2PA
