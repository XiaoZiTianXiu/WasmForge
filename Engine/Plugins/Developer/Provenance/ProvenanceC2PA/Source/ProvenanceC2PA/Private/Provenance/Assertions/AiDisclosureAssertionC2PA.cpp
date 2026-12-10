// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Assertions/AiDisclosureAssertionC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Misc/AssertionMacros.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::AiDisclosureAssertionDetail
{
/**
 * @return How the specification spells InLevel, and empty for the one value it has no spelling for.
 *
 * A genuinely closed set, unlike the model type above. Unstated is empty rather than unreachable because stating nothing
 * is what the field's absence means, and both directions below key off that: writing leaves the field out, and reading
 * has nothing to match against.
 */
static FStringView ToHumanOversightLevelName(AssetProvenance::EHumanOversightLevel InLevel)
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanOversightLevel::Count) == 4,
		"EHumanOversightLevel gained a value; give it the name the specification states it under below. The set is closed, so a new one needs the specification to have grown too.");

	switch (InLevel)
	{
	case AssetProvenance::EHumanOversightLevel::Unstated: return FStringView();
	case AssetProvenance::EHumanOversightLevel::FullyAutonomous: return TEXTVIEW("fully_autonomous");
	case AssetProvenance::EHumanOversightLevel::PromptGuided: return TEXTVIEW("prompt_guided");
	case AssetProvenance::EHumanOversightLevel::HumanValidated: return TEXTVIEW("human_validated");
	default: checkNoEntry(); return FStringView();
	}
}

/**
 * @return Which level InName spells, or unset if it spells none. Derived from the writing table so the two cannot disagree.
 *
 * Still an optional, even though the vocabulary now has a value for "not said": a name outside the set has to stay
 * distinguishable from one that was never there, because the two mean different things to the caller. Values with no
 * spelling are skipped rather than matched, so an empty name cannot resolve to Unstated.
 */
static TOptional<AssetProvenance::EHumanOversightLevel> FindHumanOversightLevel(const FString& InName)
{
	for (int32 Index = 0; Index < static_cast<int32>(AssetProvenance::EHumanOversightLevel::Count); ++Index)
	{
		const AssetProvenance::EHumanOversightLevel Level = static_cast<AssetProvenance::EHumanOversightLevel>(Index);
		const FStringView Name = ToHumanOversightLevelName(Level);
		if (!Name.IsEmpty() && FStringView(InName).Equals(Name, ESearchCase::CaseSensitive))
		{
			return Level;
		}
	}

	return {};
}
}

namespace UE::ProvenanceC2PA::AiDisclosureAssertion
{
TSharedRef<FJsonObject> MakeAiDisclosureObject(const AssetProvenance::FAIUsageDisclosure& InDisclosure)
{
	const TSharedRef<FJsonObject> Disclosure = MakeShared<FJsonObject>();
	Disclosure->SetStringField(TEXT("modelType"), Keys::Standard::Assertions::GenericModelType);

	// Left out rather than written empty, since both are optional and an empty name is not a name.
	if (!InDisclosure.Model.ModelName.IsEmpty())
	{
		Disclosure->SetStringField(TEXT("modelName"), InDisclosure.Model.ModelName);
	}

	if (!InDisclosure.Model.ModelIdentifier.IsEmpty())
	{
		Disclosure->SetStringField(TEXT("modelIdentifier"), InDisclosure.Model.ModelIdentifier);
	}

	// Nested one level down, in the content profile, rather than beside the model. The specification puts it there because
	// it describes the process the content came out of rather than the model itself. The whole profile is left out where
	// no level was stated, since the level is all Unreal puts in one and an empty profile would only say the question
	// had been answered.
	const FStringView OversightName = AiDisclosureAssertionDetail::ToHumanOversightLevelName(InDisclosure.Oversight);
	if (!OversightName.IsEmpty())
	{
		const TSharedRef<FJsonObject> ContentProfile = MakeShared<FJsonObject>();
		ContentProfile->SetStringField(TEXT("humanOversightLevel"), FString(OversightName));
		Disclosure->SetObjectField(TEXT("contentProfile"), ContentProfile);
	}

	// No scientificDomain. It is optional, Unreal has nothing to put in it, and the specification's own example writes it
	// as a bare string where its schema requires an array - so the shape to write is not yet settled.
	return Disclosure;
}

TOptional<AssetProvenance::FAIUsageDisclosure> ReadAiDisclosure(const FJsonObject& InData)
{
	// Unstated where the assertion says nothing, which the specification permits and which is a different answer from
	// saying something nothing recognises - see below.
	AssetProvenance::EHumanOversightLevel Oversight = AssetProvenance::EHumanOversightLevel::Unstated;

	const TSharedPtr<FJsonObject>* ContentProfile = nullptr;
	FString OversightName;
	if (InData.TryGetObjectField(TEXT("contentProfile"), ContentProfile)
		&& (*ContentProfile)->TryGetStringField(TEXT("humanOversightLevel"), OversightName))
	{
		const TOptional<AssetProvenance::EHumanOversightLevel> Found = AiDisclosureAssertionDetail::FindHumanOversightLevel(OversightName);
		if (!Found)
		{
			// The specification closes this set, so a value outside it means the assertion was written against a different
			// version of it - which is not something to guess at, and not something to report as having said nothing.
			UE_LOGF(LogProvenanceC2PA, Warning, "This manifest states the human oversight level as '%ls', which is not one of the three the specification defines.",
				*OversightName);
			return {};
		}

		Oversight = *Found;
	}

	AssetProvenance::FAIModelInfo Model;
	InData.TryGetStringField(TEXT("modelName"), Model.ModelName);
	InData.TryGetStringField(TEXT("modelIdentifier"), Model.ModelIdentifier);

	return AssetProvenance::FAIUsageDisclosure(MoveTemp(Model), Oversight);
}
}

#endif // WITH_C2PA
