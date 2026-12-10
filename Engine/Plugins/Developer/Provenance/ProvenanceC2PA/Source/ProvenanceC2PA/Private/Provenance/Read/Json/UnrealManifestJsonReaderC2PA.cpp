// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/Json/UnrealManifestJsonReaderC2PA.h"

#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Provenance/Actions/ActionMetaDataC2PA.h"
#include "Provenance/Actions/ActionTypeUtilsC2PA.h"
#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"
#include "Provenance/Actions/EngineVersionChangedActionC2PA.h"
#include "Provenance/Assertions/AiDisclosureAssertionC2PA.h"
#include "Provenance/Assertions/EngineIdentityAssertionC2PA.h"
#include "Provenance/Assertions/UnrealAssetInfoUtils.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Provenance/Read/Json/ManifestReaderUtilsC2PA.h"
#include "Provenance/Sensitive/SensitiveReferenceJsonUtilsC2PA.h"
#include "Provenance/Store/WorkingStoreUtils.h"
#include "Templates/Function.h"
#endif // WITH_C2PA

#if WITH_C2PA
namespace UE::ProvenanceC2PA::UnrealManifestJsonReaderDetail
{
/**
 * @return The build recording at InIndex, or unset where the manifest says nothing about which build recorded.
 *
 * @param InIndex Where to start searching. Zero asks which build the manifest started under, every change of build
 * being somewhere after that; one past an action asks which build recorded that action.
 */
static TOptional<FEngineVersion> FindEngineRecordingFrom(const FActionCache& InActions, const FJsonObject& InManifest, int32 InIndex)
{
	for (int32 Index = InIndex; Index < InActions.GetActions().Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Action = InActions.FindActionOfType(Index, Keys::Unreal::Actions::EngineVersionChangedActionName);
		if (!Action)
		{
			continue;
		}

		const TOptional<FEngineIdentity> Previous = EngineVersionChangedAction::ReadPreviousEngine(*Action);
		if (Previous)
		{
			return EngineIdentityUtils::ToEngineVersion(*Previous);
		}
	}

	// Read from the assertion rather than from claim_generator_info, which names whoever generated the claim.
	const TOptional<FEngineIdentity> Recorded = EngineIdentityAssertion::ReadFromManifest(InManifest);
	if (!Recorded)
	{
		return {};
	}

	return EngineIdentityUtils::ToEngineVersion(*Recorded);
}

/** @return What the action records about itself, including where its sensitive custom data is stored. */
static AssetProvenance::FUnrealActionData ReadActionData(const FJsonObject& InManifest, const FJsonObject& InAction)
{
	AssetProvenance::FUnrealActionData ActionData = ActionMetaData::ReadUnrealFromAction(InAction);
	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	if (InAction.TryGetObjectField(TEXT("parameters"), Parameters))
	{
		ActionData.SensitiveCustomDataUrls = SensitiveReferenceJsonUtils::ReadCustomDataUrls(InManifest, **Parameters);
	}

	return ActionData;
}

/** @return What the ingredient records, including where its sensitive custom data is stored. */
static AssetProvenance::FUnrealIngredientData ReadIngredientData(const FJsonObject& InManifest, const FJsonObject& InIngredient)
{
	AssetProvenance::FUnrealIngredientData IngredientData = IngredientMetaData::ReadUnrealIngredientData(InIngredient);
	const TSharedPtr<FJsonObject>* MetaData = nullptr;
	if (InIngredient.TryGetObjectField(TEXT("metadata"), MetaData))
	{
		IngredientData.SensitiveCustomDataUrls = SensitiveReferenceJsonUtils::ReadCustomDataUrls(InManifest, **MetaData);
	}

	return IngredientData;
}

/** @return Where the prompt the action names is stored, or unset if it names none or the prompt is written as recorded. */
static TOptional<AssetProvenance::Sensitivity::FSensitiveURL> ReadSensitivePromptUrl(
	const TSharedPtr<FJsonObject>& InManifest, const TSharedPtr<FJsonObject>& InAction
	)
{
	if (!InManifest || !InAction)
	{
		return {};
	}

	for (const FString& AssertionLabel : ActionMetaData::ReadIngredientAssertionLabels(*InAction))
	{
		const TSharedPtr<FJsonObject> Ingredient = IngredientMetaData::FindIngredientByAssertionLabel(*InManifest, AssertionLabel);
		if (Ingredient && IngredientMetaData::IsPromptIngredient(*Ingredient))
		{
			return SensitiveReferenceJsonUtils::ReadPromptUrl(*InManifest, *Ingredient);
		}
	}

	return {};
}

/** @return The ingredients the action names that relate to the asset the way InRelationship says. */
static TArray<AssetProvenance::FUnrealIngredientData> CollectIngredients(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction,
	EIngredientRelationshipC2PA InRelationship,
	bool bInKeepPrompt
	)
{
	// Told apart by what each ingredient says it is rather than by which action names it. One action can do both - a
	// generative placement is a placement that a model performed - so the action's own type cannot separate them, and
	// asking it to would report everything a generative placement placed as something fed to the model.
	const TArray<TSharedPtr<FJsonObject>> Found = ManifestReaderUtils::FindNamedIngredients(InManifest, InAction,
		[InRelationship, bInKeepPrompt](const FJsonObject& InIngredient)
		{
			return IngredientMetaData::HasRelationship(InIngredient, InRelationship)
				&& (bInKeepPrompt || !IngredientMetaData::IsPromptIngredient(InIngredient));
		});

	TArray<AssetProvenance::FUnrealIngredientData> Ingredients;
	Ingredients.Reserve(Found.Num());
	for (const TSharedPtr<FJsonObject>& Ingredient : Found)
	{
		Ingredients.Add(ReadIngredientData(*InManifest, *Ingredient));
	}

	return Ingredients;
}

/** @return What the model was fed besides the prompt, which has an accessor of its own and so is left out here. */
static TArray<AssetProvenance::FUnrealIngredientData> CollectInputs(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction
	)
{
	return CollectIngredients(InManifest, InAction, EIngredientRelationshipC2PA::InputTo, /*bInKeepPrompt*/ false);
}

/** @return What the action put into the content, as opposed to what merely went into producing it. */
static TArray<AssetProvenance::FUnrealIngredientData> CollectPlaced(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction)
{
	return CollectIngredients(InManifest, InAction, EIngredientRelationshipC2PA::ComponentOf, /*bInKeepPrompt*/ true);
}

/** @return What the action discloses about the model that performed it, or unset if it names none. */
static TOptional<AssetProvenance::FAIUsageDisclosure> ReadDisclosure(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction
	)
{
	if (!InManifest || !InAction)
	{
		return {};
	}

	const FString AssertionLabel = ActionMetaData::ReadAiDisclosureLabel(*InAction);
	if (AssertionLabel.IsEmpty())
	{
		// Ordinary: disclosing the model is optional, and no manifest written outside Unreal carries this reference.
		return {};
	}

	const TSharedPtr<FJsonObject> Assertion = WorkingStoreJsonUtils::FindAssertion(*InManifest, AssertionLabel);
	const TSharedPtr<FJsonObject>* Data = nullptr;
	if (!Assertion || !Assertion->TryGetObjectField(TEXT("data"), Data))
	{
		// The action points at a disclosure the manifest does not hold, which is the failure the label reference exists to
		// make visible - the specification's own hashed reference could not be written, so nothing validates this one.
		UE_LOGF(LogProvenanceC2PA, Warning, "An action names '%ls' as its AI disclosure, which this manifest does not hold.", *AssertionLabel);
		return {};
	}

	return AiDisclosureAssertion::ReadAiDisclosure(**Data);
}

/** @return How the action says the work was performed, or unset if it says nothing at all. */
static TOptional<EDigitalSourceTypeC2PA> ReadSourceType(const TSharedPtr<FJsonObject>& InAction)
{
	return InAction ? ActionMetaData::ReadDigitalSourceType(*InAction) : TOptional<EDigitalSourceTypeC2PA>();
}
}
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA
{
FUnrealManifestJsonReaderC2PA::FUnrealManifestJsonReaderC2PA(TSharedRef<FJsonObject> InManifest, FManifestStoreSourceC2PA InSource)
	: Manifest(MoveTemp(InManifest))
	, Source(MoveTemp(InSource))
{
}

const FActionCache& FUnrealManifestJsonReaderC2PA::GetActionCache() const
{
	if (!CachedActions)
	{
		CachedActions.Emplace(*Manifest);
	}

	return *CachedActions;
}

TOptional<FString> FUnrealManifestJsonReaderC2PA::GetTitle() const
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

TOptional<FEngineVersion> FUnrealManifestJsonReaderC2PA::GetEngineVersion() const
{
#if WITH_C2PA
	// The earliest build the manifest names, which is not the one that signed it: a version is recorded over editor
	// sessions and syncs and frozen at the end of that, so claim_generator_info names whoever generated the claim rather
	// than whoever started what it describes. Asking from index zero is asking for the build before every change of build.
	const TOptional<FEngineVersion> Started = UnrealManifestJsonReaderDetail::FindEngineRecordingFrom(GetActionCache(), *Manifest, 0);
	if (Started)
	{
		return Started;
	}

	// Nothing says which build recorded, so the claim generator is the closest thing left. This is what a captured
	// content file's store answers with, having no assertions at all.
	const TSharedPtr<FJsonObject> Generator = WorkingStoreJsonUtils::FindClaimGeneratorInfo(*Manifest, Keys::Unreal::ClaimGeneratorName);
	FString VersionText;
	if (!Generator || !Generator->TryGetStringField(TEXT("version"), VersionText))
	{
		// Expected of a manifest built before the version was recorded this way.
		UE_LOGF(LogProvenanceC2PA, Verbose, "This manifest names no Unreal Engine build.");
		return {};
	}

	FEngineVersion Version;
	if (!FEngineVersion::Parse(VersionText, Version))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This manifest names the Unreal Engine build as '%ls', which is not a version.", *VersionText);
		return {};
	}

	return Version;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so the engine build that made the manifest cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FUnrealAssetInfo> FUnrealManifestJsonReaderC2PA::GetUnrealAssetInfo() const
{
#if WITH_C2PA
	const TOptional<FUnrealAssetProvenanceInfoC2PA> Recorded = UnrealAssetInfoUtils::ReadFromManifest(*Manifest);
	if (!Recorded)
	{
		return {};
	}

	return Recorded->AssetInfo;
#else
	// Nothing to say rather than nothing recorded: the manifest may well name an asset, and this build cannot open it.
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what asset the manifest is about cannot be read.");
	return {};
#endif
}

int32 FUnrealManifestJsonReaderC2PA::NumActions() const
{
#if WITH_C2PA
	return GetActionCache().GetActions().Num();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what was done to the asset cannot be read.");
	return 0;
#endif
}

AssetProvenance::EProvenanceActionType FUnrealManifestJsonReaderC2PA::GetActionType(int32 InIndex) const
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

AssetProvenance::FUnrealActionData FUnrealManifestJsonReaderC2PA::GetActionData(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindAction(InIndex);
	return Action ? UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) : AssetProvenance::FUnrealActionData();
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what was done to the asset cannot be read.");
	return {};
#endif
}

TOptional<FEngineVersion> FUnrealManifestJsonReaderC2PA::GetEngineVersionThatRecordedAction(int32 InIndex) const
{
#if WITH_C2PA
	const FActionCache& Actions = GetActionCache();
	if (!Actions.FindAction(InIndex))
	{
		return {};
	}

	// From the action after this one: a change of build is appended by the build it changed to, so the nearest one after
	// this action names whoever was recording here. That holds for a change of build asked about itself, which is why no
	// case needs an exception, and it is what makes the derived c2pa.opened at the front answer with the build this
	// version was opened under.
	return UnrealManifestJsonReaderDetail::FindEngineRecordingFrom(Actions, *Manifest, InIndex + 1);
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so which engine build recorded an action cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FCreationByHumanActionData> FUnrealManifestJsonReaderC2PA::GetCreationByHuman(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::CreatedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = UnrealManifestJsonReaderDetail::ReadSourceType(Action);
	const TOptional<AssetProvenance::ECreationSourceType> CreationType =
		SourceType ? DigitalSourceTypeUtils::FindCreationSourceType(*SourceType) : TOptional<AssetProvenance::ECreationSourceType>();
	if (!CreationType)
	{
		// Either not a creation at all, or one a model performed - ECreationSourceType has no value for that, and
		// GetCreationByAI is what answers it.
		return {};
	}

	AssetProvenance::FCreationByHumanActionData Creation{ UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) };
	Creation.SourceType = *CreationType;
	return Creation;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset came to be cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FCreationByAIActionData> FUnrealManifestJsonReaderC2PA::GetCreationByAI(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::CreatedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = UnrealManifestJsonReaderDetail::ReadSourceType(Action);
	if (!SourceType || !DigitalSourceTypeUtils::IsGenerative(*SourceType))
	{
		return {};
	}

	AssetProvenance::FCreationByAIActionData Creation{ UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) };
	Creation.Prompt = ReadPrompt(Action);
	Creation.SensitivePromptUrl = UnrealManifestJsonReaderDetail::ReadSensitivePromptUrl(Manifest, Action);
	Creation.Disclosure = UnrealManifestJsonReaderDetail::ReadDisclosure(Manifest, Action);
	Creation.Inputs = UnrealManifestJsonReaderDetail::CollectInputs(Manifest, Action);
	return Creation;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset came to be cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FEditByHumanActionData> FUnrealManifestJsonReaderC2PA::GetEditByHuman(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::EditedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = UnrealManifestJsonReaderDetail::ReadSourceType(Action);
	const TOptional<AssetProvenance::EHumanEditType> EditType =
		SourceType ? DigitalSourceTypeUtils::FindHumanEditType(*SourceType) : TOptional<AssetProvenance::EHumanEditType>();
	if (!EditType)
	{
		return {};
	}

	AssetProvenance::FEditByHumanActionData Edit{ UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) };
	Edit.EditType = *EditType;
	return Edit;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset was edited cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FEditByAIActionData> FUnrealManifestJsonReaderC2PA::GetEditByAI(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::EditedActionName);
	const TOptional<EDigitalSourceTypeC2PA> SourceType = UnrealManifestJsonReaderDetail::ReadSourceType(Action);
	const TOptional<AssetProvenance::EGenerativeEditType> EditType =
		SourceType ? DigitalSourceTypeUtils::FindGenerativeEditType(*SourceType) : TOptional<AssetProvenance::EGenerativeEditType>();
	if (!EditType)
	{
		return {};
	}

	AssetProvenance::FEditByAIActionData Edit{ UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) };
	Edit.EditType = *EditType;
	Edit.Prompt = ReadPrompt(Action);
	Edit.SensitivePromptUrl = UnrealManifestJsonReaderDetail::ReadSensitivePromptUrl(Manifest, Action);
	Edit.Disclosure = UnrealManifestJsonReaderDetail::ReadDisclosure(Manifest, Action);
	Edit.Inputs = UnrealManifestJsonReaderDetail::CollectInputs(Manifest, Action);
	return Edit;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so how the asset was edited cannot be read.");
	return {};
#endif
}

TOptional<AssetProvenance::FPlacementActionData> FUnrealManifestJsonReaderC2PA::GetPlacement(int32 InIndex) const
{
#if WITH_C2PA
	const TSharedPtr<FJsonObject> Action = GetActionCache().FindActionOfType(InIndex, Keys::Standard::Actions::PlacedActionName);
	if (!Action)
	{
		return {};
	}

	AssetProvenance::FPlacementActionData Placement{ UnrealManifestJsonReaderDetail::ReadActionData(*Manifest, *Action) };
	Placement.Placed = UnrealManifestJsonReaderDetail::CollectPlaced(Manifest, Action);

	// A placement that states nothing was performed by a person. The field says a model was involved, so its absence
	// says one was not - which is exactly how a human placement is recorded, and why the default stands.
	const TOptional<EDigitalSourceTypeC2PA> SourceType = ActionMetaData::ReadDigitalSourceType(*Action);
	const TOptional<AssetProvenance::EPlacedSourceType> PlacedType =
		SourceType ? DigitalSourceTypeUtils::FindPlacedSourceType(*SourceType) : TOptional<AssetProvenance::EPlacedSourceType>();
	if (PlacedType)
	{
		Placement.SourceType = *PlacedType;
	}

	return Placement;
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so who placed the ingredients cannot be read.");
	return {};
#endif
}

const AssetProvenance::ISensitiveManifestDataExchange& FUnrealManifestJsonReaderC2PA::GetSensitiveDataExchange() const
{
	if (!SensitiveDataExchange)
	{
		SensitiveDataExchange.Emplace(*Manifest);
	}

	return *SensitiveDataExchange;
}

TOptional<AssetProvenance::FPrompt> FUnrealManifestJsonReaderC2PA::ReadPrompt(const TSharedPtr<FJsonObject>& InAction) const
{
#if WITH_C2PA
	if (!InAction)
	{
		return {};
	}

	// The prompt is one of the inputs the action names, told apart from the rest by what it says it is.
	FString ResourceUri;
	for (const FString& AssertionLabel : ActionMetaData::ReadIngredientAssertionLabels(*InAction))
	{
		const TSharedPtr<FJsonObject> Ingredient = IngredientMetaData::FindIngredientByAssertionLabel(*Manifest, AssertionLabel);
		if (Ingredient && IngredientMetaData::IsPromptIngredient(*Ingredient))
		{
			ResourceUri = IngredientMetaData::ReadDataResourceUri(*Ingredient);
			break;
		}
	}

	if (ResourceUri.IsEmpty())
	{
		return {};
	}

	// Remembered because reading one costs a whole store read, and the same prompt is asked for once per line of a log.
	// A remembered failure counts: a resource the store cannot produce will not produce it on the second attempt either.
	if (const TOptional<FString>* const Remembered = ResourceTextCache.Find(ResourceUri))
	{
		return *Remembered ? AssetProvenance::FPrompt(**Remembered) : TOptional<AssetProvenance::FPrompt>();
	}

	TArray<uint8> Bytes;
	if (!WorkingStoreUtils::ReadStoreResource(Source, ResourceUri, Bytes))
	{
		ResourceTextCache.Add(ResourceUri, TOptional<FString>());
		return {};
	}

	// UTF-8 because that is what was written, and what text/plain is read as by everything that will look at it. Bounded
	// by the byte count rather than trusting a terminator the manifest never promised.
	const FString Text = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
	ResourceTextCache.Add(ResourceUri, Text);
	return AssetProvenance::FPrompt(Text);
#else
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so what the model was asked for cannot be read.");
	return {};
#endif
}
}
