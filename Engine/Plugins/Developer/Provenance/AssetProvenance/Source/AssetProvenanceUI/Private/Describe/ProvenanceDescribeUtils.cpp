// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Describe/ProvenanceDescribeUtils.h"

#include "Misc/AssertionMacros.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/EHumanOversightLevel.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Generic/BaseActionData.h"
#include "Provenance/Data/Generic/EIngredientRelationship.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"
#include "Provenance/Data/Generic/GenericIngredientData.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"
#include "Provenance/Data/Unreal/Actions/CreationByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/CreationByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByAIActionData.h"
#include "Provenance/Data/Unreal/Actions/EditByHumanActionData.h"
#include "Provenance/Data/Unreal/Actions/PlacementActionData.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Class.h"

namespace UE::AssetProvenanceUI::ProvenanceDescribeDetail
{
using ProvenanceDescribeUtils::EActionDetail;

const TCHAR* GetActionTypeName(AssetProvenance::EProvenanceActionType InActionType)
{
	static_assert(static_cast<int32>(AssetProvenance::EProvenanceActionType::Count) == 8, "EProvenanceActionType gained a value; name it below.");
	switch (InActionType)
	{
	case AssetProvenance::EProvenanceActionType::Created: return TEXT("Created");
	case AssetProvenance::EProvenanceActionType::Opened: return TEXT("Opened");
	case AssetProvenance::EProvenanceActionType::Placed: return TEXT("Placed");
	case AssetProvenance::EProvenanceActionType::Edited: return TEXT("Edited");
	case AssetProvenance::EProvenanceActionType::Converted: return TEXT("Converted");
	case AssetProvenance::EProvenanceActionType::AssetPathChanged: return TEXT("AssetPathChanged");
	case AssetProvenance::EProvenanceActionType::EngineVersionChanged: return TEXT("EngineVersionChanged");
	case AssetProvenance::EProvenanceActionType::Unknown: return TEXT("Unknown");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetCreationSourceTypeName(AssetProvenance::ECreationSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::ECreationSourceType::Count) == 4, "ECreationSourceType gained a value; name it below.");
	switch (InSourceType)
	{
	case AssetProvenance::ECreationSourceType::Human: return TEXT("a human");
	case AssetProvenance::ECreationSourceType::DigitalCapture: return TEXT("a digital capture");
	case AssetProvenance::ECreationSourceType::ComputationalCapture: return TEXT("a computational capture");
	case AssetProvenance::ECreationSourceType::PureAlgorithmicMedia: return TEXT("an algorithm alone");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetHumanEditTypeName(AssetProvenance::EHumanEditType InEditType)
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanEditType::Count) == 2, "EHumanEditType gained a value; name it below.");
	switch (InEditType)
	{
	case AssetProvenance::EHumanEditType::ManualTools: return TEXT("a human using non-generative tools");
	case AssetProvenance::EHumanEditType::AlgorithmicPass: return TEXT("an algorithm a human set going");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetGenerativeEditTypeName(AssetProvenance::EGenerativeEditType InEditType)
{
	static_assert(static_cast<int32>(AssetProvenance::EGenerativeEditType::Count) == 3, "EGenerativeEditType gained a value; name it below.");
	switch (InEditType)
	{
	case AssetProvenance::EGenerativeEditType::AlteredExistingContent: return TEXT("generative AI, altering what was there");
	case AssetProvenance::EGenerativeEditType::RegeneratedWholeOutput: return TEXT("generative AI, regenerating the whole output");
	case AssetProvenance::EGenerativeEditType::GeneratedCombinedElement: return TEXT("generative AI, combining in what it generated");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetPlacedSourceTypeName(AssetProvenance::EPlacedSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::EPlacedSourceType::Count) == 3, "EPlacedSourceType gained a value; name it below.");
	switch (InSourceType)
	{
	case AssetProvenance::EPlacedSourceType::Human: return TEXT("a human");
	case AssetProvenance::EPlacedSourceType::GenerativeInPlace: return TEXT("generative AI, adapting what it placed");
	case AssetProvenance::EPlacedSourceType::GenerativeElement: return TEXT("generative AI, combining an element in");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetHumanOversightLevelName(AssetProvenance::EHumanOversightLevel InLevel)
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanOversightLevel::Count) == 4, "EHumanOversightLevel gained a value; name it below.");
	switch (InLevel)
	{
	case AssetProvenance::EHumanOversightLevel::Unstated: return TEXT("nothing said about human involvement");
	case AssetProvenance::EHumanOversightLevel::FullyAutonomous: return TEXT("nobody reviewed the output");
	case AssetProvenance::EHumanOversightLevel::PromptGuided: return TEXT("prompted by a person, output unreviewed");
	case AssetProvenance::EHumanOversightLevel::HumanValidated: return TEXT("a person reviewed the output");
	default: checkNoEntry(); return TEXT("");
	}
}

const TCHAR* GetIngredientRelationshipName(AssetProvenance::EIngredientRelationship InRelationship)
{
	static_assert(static_cast<int32>(AssetProvenance::EIngredientRelationship::Count) == 4, "EIngredientRelationship gained a value; name it below.");
	switch (InRelationship)
	{
	case AssetProvenance::EIngredientRelationship::ParentOf: return TEXT("carried forward from");
	case AssetProvenance::EIngredientRelationship::ComponentOf: return TEXT("placed");
	case AssetProvenance::EIngredientRelationship::InputTo: return TEXT("fed in");
	case AssetProvenance::EIngredientRelationship::Other: return TEXT("related in some way to");
	default: checkNoEntry(); return TEXT("");
	}
}

/** @return What the disclosure says, as a clause naming the model and how closely a person watched it. */
FString DescribeDisclosure(const AssetProvenance::FAIUsageDisclosure& InDisclosure)
{
	const FString ModelName = InDisclosure.Model.ModelName.IsEmpty() ? TEXT("an unnamed model") : InDisclosure.Model.ModelName;
	if (InDisclosure.Oversight == AssetProvenance::EHumanOversightLevel::Unstated)
	{
		// The specification makes the level optional, so a disclosure from another tool may well name only its model.
		return FString::Printf(TEXT("using %s"), *ModelName);
	}

	return FString::Printf(TEXT("using %s (%s)"), *ModelName, GetHumanOversightLevelName(InDisclosure.Oversight));
}

/** @return What the ingredient carries beyond its identifier, or empty if it carries nothing. */
FString DescribeIngredient(const AssetProvenance::FUnrealIngredientData& InIngredient)
{
	TArray<FString> Parts;
	if (!InIngredient.Label.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("shown as \"%s\""), *InIngredient.Label));
	}

	if (!InIngredient.Description.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("\"%s\""), *InIngredient.Description));
	}

	if (!InIngredient.Tags.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("tagged %s"), *FString::JoinBy(InIngredient.Tags, TEXT(", "), [](FName Tag) { return Tag.ToString(); })));
	}

	for (const TPair<FString, FInstancedStruct>& Entry : InIngredient.CustomData)
	{
		const UScriptStruct* const Struct = Entry.Value.GetScriptStruct();
		Parts.Add(FString::Printf(TEXT("carrying %s as '%s'"), Struct ? *Struct->GetName() : TEXT("nothing"), *Entry.Key));
	}

	return FString::Join(Parts, TEXT(", "));
}

//~ Begin the generic view - what any manifest is obliged to carry, and so reads the same whoever wrote it.

/**
 * @return How the work was performed, out of whichever vocabulary fits the action, or empty if it says nothing.
 *
 * Asked of every vocabulary rather than only the one the action's type suggests, because each already answers unset for
 * an action it does not describe.
 */
FString DescribeHowPerformed(const AssetProvenance::IGenericManifestReader& InReader, int32 InIndex)
{
	if (const TOptional<AssetProvenance::ECreationSourceType> Creation = InReader.GetCreationType(InIndex))
	{
		return GetCreationSourceTypeName(*Creation);
	}

	if (const TOptional<AssetProvenance::EHumanEditType> HumanEdit = InReader.GetHumanEditType(InIndex))
	{
		return GetHumanEditTypeName(*HumanEdit);
	}

	if (const TOptional<AssetProvenance::EGenerativeEditType> GenerativeEdit = InReader.GetGenerativeEditType(InIndex))
	{
		return GetGenerativeEditTypeName(*GenerativeEdit);
	}

	if (const TOptional<AssetProvenance::EPlacedSourceType> Placed = InReader.GetPlacedSourceType(InIndex))
	{
		return GetPlacedSourceTypeName(*Placed);
	}

	// A generative creation lands here: ECreationSourceType has no value for it, and IsActionByAI is what says so.
	return InReader.IsActionByAI(InIndex) ? TEXT("generative AI") : FString();
}

/** @return What the action carries beyond its type, as much of it as the generic view can see. */
FString DescribeGenericAction(const AssetProvenance::IGenericManifestReader& InReader, int32 InIndex)
{
	const AssetProvenance::FBaseActionData ActionData = InReader.GetActionData(InIndex);

	TArray<FString> Parts;
	if (!ActionData.Description.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("\"%s\""), *ActionData.Description));
	}

	const FString HowPerformed = DescribeHowPerformed(InReader, InIndex);
	if (!HowPerformed.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("by %s"), *HowPerformed));
	}

	if (ActionData.TimeUtc)
	{
		Parts.Add(FString::Printf(TEXT("at %s"), *ActionData.TimeUtc->ToIso8601()));
	}

	return FString::Join(Parts, TEXT(", "));
}

//~ Begin the Unreal view - everything above, plus what rests on a convention of ours.

/** One action, ready to be written: the clauses that go on its own line, and the lines that go under it. */
struct FActionLogLines
{
	FString Summary;
	TArray<FString> Detail;
};

/**
 * @return InKindParts with what the action says about itself around them, as one line.
 *
 * What any action carries brackets what its kind carries: the description opens the line, and the timestamp, tags and
 * custom data close it, whichever kind of action this is.
 */
FString JoinActionParts(const AssetProvenance::FUnrealActionData& InActionData, TArray<FString> InKindParts)
{
	TArray<FString> Parts;
	if (!InActionData.Description.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("\"%s\""), *InActionData.Description));
	}

	Parts.Append(MoveTemp(InKindParts));

	if (InActionData.TimeUtc)
	{
		Parts.Add(FString::Printf(TEXT("at %s"), *InActionData.TimeUtc->ToIso8601()));
	}

	if (!InActionData.Tags.IsEmpty())
	{
		Parts.Add(FString::Printf(TEXT("tagged %s"), *FString::JoinBy(InActionData.Tags, TEXT(", "), [](FName Tag) { return Tag.ToString(); })));
	}

	for (const TPair<FString, FInstancedStruct>& Entry : InActionData.CustomData)
	{
		const UScriptStruct* const Struct = Entry.Value.GetScriptStruct();
		Parts.Add(FString::Printf(TEXT("carrying %s as '%s'"), Struct ? *Struct->GetName() : TEXT("nothing"), *Entry.Key));
	}

	return FString::Join(Parts, TEXT(", "));
}

/** @return What a generative action discloses, and what it was asked for where that still fits on one line. */
TArray<FString> DescribeGenerativeParts(
	const TOptional<AssetProvenance::FAIUsageDisclosure>& InDisclosure,
	const TOptional<AssetProvenance::FPrompt>& InPrompt,
	EActionDetail InDetail)
{
	TArray<FString> Parts;
	if (InDisclosure)
	{
		Parts.Add(DescribeDisclosure(*InDisclosure));
	}
	else
	{
		// Worth saying rather than leaving silent: the action claims generative work and discloses nothing about it, which
		// is legal and is exactly what a reader should be able to notice.
		Parts.Add(TEXT("disclosing no model"));
	}

	// Only in the summary. A prompt can run to a paragraph, and buried among half a dozen comma-separated clauses it is
	// unreadable - so the detailed view gives it a line of its own instead.
	if (InDetail == EActionDetail::Actions && InPrompt)
	{
		Parts.Add(FString::Printf(TEXT("prompted with \"%s\""), *InPrompt->Text));
	}

	return Parts;
}

/** @return The lines a generative action's prompt and inputs get to themselves. */
TArray<FString> DescribeGenerativeDetail(
	const TOptional<AssetProvenance::FPrompt>& InPrompt,
	TConstArrayView<AssetProvenance::FUnrealIngredientData> InInputs)
{
	TArray<FString> Lines;

	// First, and in full. It is the one input whose content the manifest actually carries, so it is the one worth reading
	// rather than merely identifying - and the only reason the detailed view is worth running on a generative action.
	if (InPrompt)
	{
		Lines.Add(FString::Printf(TEXT("prompted with: \"%s\""), *InPrompt->Text));
	}

	for (const AssetProvenance::FUnrealIngredientData& Ingredient : InInputs)
	{
		const FString Described = DescribeIngredient(Ingredient);
		Lines.Add(FString::Printf(TEXT("fed to the model: '%s'%s%s"),
			*Ingredient.ID, Described.IsEmpty() ? TEXT("") : TEXT(" - "), *Described));
	}

	return Lines;
}

FActionLogLines DescribeCreationByHuman(const AssetProvenance::FCreationByHumanActionData& InAction)
{
	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InAction, { FString::Printf(TEXT("by %s"), GetCreationSourceTypeName(InAction.SourceType)) });
	return Lines;
}

FActionLogLines DescribeCreationByAI(const AssetProvenance::FCreationByAIActionData& InAction, EActionDetail InDetail)
{
	TArray<FString> Parts = { FString(TEXT("by generative AI")) };
	Parts.Append(DescribeGenerativeParts(InAction.Disclosure, InAction.Prompt, InDetail));

	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InAction, MoveTemp(Parts));
	Lines.Detail = DescribeGenerativeDetail(InAction.Prompt, InAction.Inputs);
	return Lines;
}

FActionLogLines DescribeEditByHuman(const AssetProvenance::FEditByHumanActionData& InAction)
{
	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InAction, { FString::Printf(TEXT("by %s"), GetHumanEditTypeName(InAction.EditType)) });
	return Lines;
}

FActionLogLines DescribeEditByAI(const AssetProvenance::FEditByAIActionData& InAction, EActionDetail InDetail)
{
	TArray<FString> Parts = { FString::Printf(TEXT("by %s"), GetGenerativeEditTypeName(InAction.EditType)) };
	Parts.Append(DescribeGenerativeParts(InAction.Disclosure, InAction.Prompt, InDetail));

	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InAction, MoveTemp(Parts));
	Lines.Detail = DescribeGenerativeDetail(InAction.Prompt, InAction.Inputs);
	return Lines;
}

FActionLogLines DescribePlacement(const AssetProvenance::FPlacementActionData& InAction)
{
	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InAction, { FString::Printf(TEXT("by %s"), GetPlacedSourceTypeName(InAction.SourceType)) });

	for (const AssetProvenance::FUnrealIngredientData& Ingredient : InAction.Placed)
	{
		const FString Described = DescribeIngredient(Ingredient);
		Lines.Detail.Add(FString::Printf(TEXT("placed '%s'%s%s"),
			*Ingredient.ID, Described.IsEmpty() ? TEXT("") : TEXT(" - "), *Described));
	}

	return Lines;
}

/**
 * @return The action at InIndex, as the Unreal view sees it.
 *
 * The type decides which accessor answers, and where a kind has two the generative one is asked first: whether a model
 * was involved is the distinction the pair exists to draw.
 */
FActionLogLines DescribeUnrealAction(const AssetProvenance::IUnrealManifestReader& InReader, int32 InIndex, EActionDetail InDetail)
{
	static_assert(static_cast<int32>(AssetProvenance::EProvenanceActionType::Count) == 8,
		"EProvenanceActionType gained a value; decide whether it has an accessor of its own below.");

	switch (InReader.GetActionType(InIndex))
	{
	case AssetProvenance::EProvenanceActionType::Created:
	{
		if (const TOptional<AssetProvenance::FCreationByAIActionData> Creation = InReader.GetCreationByAI(InIndex))
		{
			return DescribeCreationByAI(*Creation, InDetail);
		}

		if (const TOptional<AssetProvenance::FCreationByHumanActionData> Creation = InReader.GetCreationByHuman(InIndex))
		{
			return DescribeCreationByHuman(*Creation);
		}

		break;
	}
	case AssetProvenance::EProvenanceActionType::Edited:
	{
		if (const TOptional<AssetProvenance::FEditByAIActionData> Edit = InReader.GetEditByAI(InIndex))
		{
			return DescribeEditByAI(*Edit, InDetail);
		}

		if (const TOptional<AssetProvenance::FEditByHumanActionData> Edit = InReader.GetEditByHuman(InIndex))
		{
			return DescribeEditByHuman(*Edit);
		}

		break;
	}
	case AssetProvenance::EProvenanceActionType::Placed:
	{
		if (const TOptional<AssetProvenance::FPlacementActionData> Placement = InReader.GetPlacement(InIndex))
		{
			return DescribePlacement(*Placement);
		}

		break;
	}
	case AssetProvenance::EProvenanceActionType::Opened: [[fallthrough]];
	case AssetProvenance::EProvenanceActionType::Converted: [[fallthrough]];
	case AssetProvenance::EProvenanceActionType::AssetPathChanged: [[fallthrough]];
	case AssetProvenance::EProvenanceActionType::EngineVersionChanged: [[fallthrough]];
	case AssetProvenance::EProvenanceActionType::Unknown:
		break;
	default:
		checkNoEntry();
		break;
	}

	// Everything the typed accessors do not cover, and everything they declined - an action stating a source type none of
	// the vocabularies has a value for still says the rest of what any action says.
	FActionLogLines Lines;
	Lines.Summary = JoinActionParts(InReader.GetActionData(InIndex), {});
	return Lines;
}
}

namespace UE::AssetProvenanceUI::ProvenanceDescribeUtils
{
FActionText DescribeUnrealAction(const AssetProvenance::IUnrealManifestReader& InReader, int32 InIndex, EActionDetail InDetail)
{
	ProvenanceDescribeDetail::FActionLogLines Lines = ProvenanceDescribeDetail::DescribeUnrealAction(InReader, InIndex, InDetail);

	FActionText Text;
	Text.ActionType = InReader.GetActionType(InIndex);
	Text.Kind = ProvenanceDescribeDetail::GetActionTypeName(Text.ActionType);
	Text.Summary = MoveTemp(Lines.Summary);
	if (InDetail == EActionDetail::ActionsAndIngredients)
	{
		Text.Detail = MoveTemp(Lines.Detail);
	}
	return Text;
}

FActionText DescribeGenericAction(const AssetProvenance::IGenericManifestReader& InReader, int32 InIndex, EActionDetail InDetail)
{
	FActionText Text;
	Text.ActionType = InReader.GetActionType(InIndex);
	Text.Kind = ProvenanceDescribeDetail::GetActionTypeName(Text.ActionType);
	Text.Summary = ProvenanceDescribeDetail::DescribeGenericAction(InReader, InIndex);
	if (InDetail != EActionDetail::ActionsAndIngredients)
	{
		return Text;
	}

	// The tool and its own parameters are where a manifest from another tool says what it did - a generator's model and
	// prompt, say - since the standard defines nothing more specific for them.
	const AssetProvenance::FBaseActionData ActionData = InReader.GetActionData(InIndex);
	if (!ActionData.SoftwareAgent.IsEmpty())
	{
		Text.Detail.Add(FString::Printf(TEXT("Tool: %s"), *ActionData.SoftwareAgent));
	}

	for (const TPair<FString, FString>& Parameter : ActionData.Parameters)
	{
		Text.Detail.Add(FString::Printf(TEXT("%s: %s"), *Parameter.Key, *Parameter.Value));
	}

	// Each says how it relates to the asset, which is the only thing separating what was placed into the content from
	// what merely went into producing it - and the only place the generic view sees a prompt at all, as an input it
	// can name but not read.
	for (const AssetProvenance::FGenericIngredientData& Ingredient : InReader.GetIngredients(InIndex))
	{
		const FString Label = Ingredient.Label.IsEmpty() ? TEXT("(unnamed)") : Ingredient.Label;
		const FString Described = Ingredient.Description.IsEmpty()
			? FString()
			: FString::Printf(TEXT(" - \"%s\""), *Ingredient.Description);
		Text.Detail.Add(FString::Printf(TEXT("%s '%s'%s"),
			ProvenanceDescribeDetail::GetIngredientRelationshipName(Ingredient.Relationship), *Label, *Described));
	}
	return Text;
}

TArray<FString> DescribeDisclosures(const AssetProvenance::IGenericManifestReader& InReader)
{
	TArray<FString> Lines;
	for (const AssetProvenance::FAIUsageDisclosure& Disclosure : InReader.GetAIUsageDisclosures())
	{
		Lines.Add(FString::Printf(TEXT("Discloses %s"), *ProvenanceDescribeDetail::DescribeDisclosure(Disclosure)));
	}
	return Lines;
}

FString GetManifestDisplayName(const AssetProvenance::IGenericManifestReader& InReader)
{
	const TOptional<FString> Title = InReader.GetTitle();
	return Title && !Title->IsEmpty() ? *Title : FString(TEXT("(untitled)"));
}
}
