// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/Json/GenericManifestJsonReaderC2PA.h"

#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Containers/UnrealString.h"
#include "Provenance/Actions/ActionMetaDataC2PA.h"
#include "Provenance/Actions/ActionTypeUtilsC2PA.h"
#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"
#include "Provenance/Assertions/AiDisclosureAssertionC2PA.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Provenance/Read/Json/ManifestReaderUtilsC2PA.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA
{
FGenericManifestJsonReaderC2PA::FGenericManifestJsonReaderC2PA(TSharedRef<FJsonObject> InManifest)
	: Manifest(MoveTemp(InManifest))
{
}

const FActionCache& FGenericManifestJsonReaderC2PA::GetActionCache() const
{
	if (!CachedActions)
	{
		CachedActions.Emplace(*Manifest);
	}

	return *CachedActions;
}

TOptional<FString> FGenericManifestJsonReaderC2PA::GetTitle() const
{
#if WITH_C2PA
	FString Title;
	if (!Manifest->TryGetStringField(TEXT("title"), Title))
	{
		return {};
	}

	return Title;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what the manifest calls its content cannot be read.");
	return {};
#endif
}

int32 FGenericManifestJsonReaderC2PA::NumActions() const
{
#if WITH_C2PA
	return GetActionCache().GetActions().Num();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what was done to the asset cannot be read.");
	return 0;
#endif
}

AssetProvenance::EProvenanceActionType FGenericManifestJsonReaderC2PA::GetActionType(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindAction(InIndex);

	FString ActionName;
	if (!Action || !Action->TryGetStringField(TEXT("action"), ActionName))
	{
		// An action naming no action at all is malformed, and indistinguishable from here to one naming something we do
		// not model. The specification requires the field, so this only happens on a manifest that is already wrong.
		return AssetProvenance::EProvenanceActionType::Unknown;
	}

	return ActionTypeUtils::FromActionName(ActionName);
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what was done to the asset cannot be read.");
	return AssetProvenance::EProvenanceActionType::Unknown;
#endif
}

AssetProvenance::FBaseActionData FGenericManifestJsonReaderC2PA::GetActionData(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindAction(InIndex);
	return Action ? ActionMetaData::ReadBaseFromAction(*Action) : AssetProvenance::FBaseActionData();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what was done to the asset cannot be read.");
	return {};
#endif
}

bool FGenericManifestJsonReaderC2PA::IsActionByAI(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindAction(InIndex);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = Action ? ActionMetaData::ReadDigitalSourceType(*Action) : TOptional<EDigitalSourceTypeC2PA>();

	// Read from what the manifest states rather than from any disclosure beside it, so this holds for a manifest written
	// by something else and stays true where a model was used and nothing was disclosed about it.
	return SourceType && DigitalSourceTypeUtils::IsGenerative(*SourceType);
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so whether a model did the work cannot be read.");
	return false;
#endif
}

TArray<AssetProvenance::FGenericIngredientData> FGenericManifestJsonReaderC2PA::GetIngredients(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindAction(InIndex);

	// Every ingredient the action names, each carrying its own relationship. Separating them is left to the caller here,
	// because which distinction matters depends on what is being asked - and the relationship is stated on the ingredient
	// rather than implied by the action, one generative action being able to place and to feed a model at once.
	TArray<AssetProvenance::FGenericIngredientData> Ingredients;
	for (const TSharedPtr<FJsonObject>& Ingredient : ManifestReaderUtils::FindNamedIngredients(Manifest, Action, [](const FJsonObject&) { return true; }))
	{
		Ingredients.Add(IngredientMetaData::ReadGenericIngredientData(*Ingredient));
	}

	return Ingredients;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what the action was performed on cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::ECreationSourceType> FGenericManifestJsonReaderC2PA::GetCreationType(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::CreatedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = Action ? ActionMetaData::ReadDigitalSourceType(*Action) : TOptional<EDigitalSourceTypeC2PA>();

	// A creation by a model reads as unset: ECreationSourceType has no value for it, IsActionByAI being what answers that.
	return SourceType ? DigitalSourceTypeUtils::FindCreationSourceType(*SourceType) : TOptional<AssetProvenance::ECreationSourceType>();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset came to be cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::EHumanEditType> FGenericManifestJsonReaderC2PA::GetHumanEditType(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::EditedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = Action ? ActionMetaData::ReadDigitalSourceType(*Action) : TOptional<EDigitalSourceTypeC2PA>();

	return SourceType ? DigitalSourceTypeUtils::FindHumanEditType(*SourceType) : TOptional<AssetProvenance::EHumanEditType>();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset was edited cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::EGenerativeEditType> FGenericManifestJsonReaderC2PA::GetGenerativeEditType(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::EditedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = Action ? ActionMetaData::ReadDigitalSourceType(*Action) : TOptional<EDigitalSourceTypeC2PA>();

	return SourceType ? DigitalSourceTypeUtils::FindGenerativeEditType(*SourceType) : TOptional<AssetProvenance::EGenerativeEditType>();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset was edited cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::EPlacedSourceType> FGenericManifestJsonReaderC2PA::GetPlacedSourceType(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::PlacedActionName);
	if (!Action)
	{
		return {};
	}

	const TOptional<EDigitalSourceTypeC2PA> SourceType = ActionMetaData::ReadDigitalSourceType(*Action);
	if (!SourceType)
	{
		// A placement that states nothing was performed by a person. The field says a model was involved, so its absence
		// says one was not - which is exactly how a human placement is recorded.
		return AssetProvenance::EPlacedSourceType::Human;
	}

	return DigitalSourceTypeUtils::FindPlacedSourceType(*SourceType);
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so who placed the ingredients cannot be read.");
	return {};
#endif
}

TArray<AssetProvenance::FAIUsageDisclosure> FGenericManifestJsonReaderC2PA::GetAIUsageDisclosures() const
{
#if WITH_C2PA
	// Every disclosure the manifest holds, in the order it holds them. Which action used which is not answerable here:
	// the reference tying the two together is one of ours, and reading it is the Unreal reader's business.
	TArray<AssetProvenance::FAIUsageDisclosure> Disclosures;
	for (const TSharedPtr<FJsonObject>& Data : WorkingStoreJsonUtils::FindAssertionBodies(*Manifest, Keys::Standard::Assertions::AiDisclosureLabel))
	{
		if (const TOptional<AssetProvenance::FAIUsageDisclosure> Disclosure = AiDisclosureAssertion::ReadAiDisclosure(*Data))
		{
			Disclosures.Add(*Disclosure);
		}
	}

	return Disclosures;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what models were used cannot be read.");
	return {};
#endif
}
}
