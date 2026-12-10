// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Misc/AssertionMacros.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Provenance/Payload/UnrealCustomDataC2PA.h"

namespace UE::ProvenanceC2PA::IngredientMetaDataDetail
{
/** How an ingredient states the relationship, which is the standard's spelling rather than ours. */
static FStringView ToRelationshipName(EIngredientRelationshipC2PA InRelationship)
{
	static_assert(static_cast<int32>(EIngredientRelationshipC2PA::Count) == 2,
		"EIngredientRelationshipC2PA gained a value; give it the name a manifest states it under below.");

	switch (InRelationship)
	{
	case EIngredientRelationshipC2PA::ComponentOf: return TEXTVIEW("componentOf");
	case EIngredientRelationshipC2PA::InputTo: return TEXTVIEW("inputTo");
	default: checkNoEntry(); return FStringView();
	}
}

/**
 * @return What InName says about how the ingredient relates to the asset, or Other if it says something unfamiliar.
 *
 * The whole vocabulary rather than the two values above, because reading has to account for relationships nothing here
 * may write: parentOf is produced by importing and signing, and another tool's manifest may state anything at all.
 */
static AssetProvenance::EIngredientRelationship ToRelationship(FStringView InName)
{
	static_assert(static_cast<int32>(AssetProvenance::EIngredientRelationship::Count) == 4,
		"EIngredientRelationship gained a value; match the name a manifest states it under below.");

	// Case sensitively, since these are case sensitive terms and comparing strings ignores case by default.
	if (InName.Equals(TEXTVIEW("parentOf"), ESearchCase::CaseSensitive))
	{
		return AssetProvenance::EIngredientRelationship::ParentOf;
	}
	if (InName.Equals(TEXTVIEW("componentOf"), ESearchCase::CaseSensitive))
	{
		return AssetProvenance::EIngredientRelationship::ComponentOf;
	}
	if (InName.Equals(TEXTVIEW("inputTo"), ESearchCase::CaseSensitive))
	{
		return AssetProvenance::EIngredientRelationship::InputTo;
	}

	return AssetProvenance::EIngredientRelationship::Other;
}

/** @return The ingredients the definition or manifest holds, or null if it holds none. */
static const TArray<TSharedPtr<FJsonValue>>* FindIngredients(const FJsonObject& InManifest)
{
	const TArray<TSharedPtr<FJsonValue>>* Ingredients = nullptr;
	return InManifest.TryGetArrayField(TEXT("ingredients"), Ingredients) ? Ingredients : nullptr;
}

/** @return An ingredient whose content is a prompt, carrying InMetaData and no `data`. */
static TSharedRef<FJsonObject> MakePromptIngredientWithoutData(FStringView InId, const TSharedRef<FJsonObject>& InMetaData)
{
	const TSharedRef<FJsonObject> Ingredient = MakeShared<FJsonObject>();

	Ingredient->SetStringField(TEXT("label"), FString(InId));
	Ingredient->SetStringField(TEXT("relationship"), FString(ToRelationshipName(EIngredientRelationshipC2PA::InputTo)));

	// Stated here rather than left to the stream's format argument, which only fills the field in when it is absent.
	Ingredient->SetStringField(TEXT("format"), Keys::Unreal::Ingredients::PromptFormat);

	// snake_case, unlike the metadata's own fields: the ingredient's fields are the library's naming and the metadata's
	// are the standard's. What reaches a signed v3 ingredient assertion comes out as dataTypes either way.
	const TSharedRef<FJsonObject> DataType = MakeShared<FJsonObject>();
	DataType->SetStringField(TEXT("type"), Keys::Standard::Assertions::PromptDataType);
	Ingredient->SetArrayField(TEXT("data_types"), { MakeShared<FJsonValueObject>(DataType) });

	Ingredient->SetObjectField(TEXT("metadata"), InMetaData);
	return Ingredient;
}
}

namespace UE::ProvenanceC2PA::IngredientMetaData
{
FString MakeCallerIngredientLabel(FStringView InId)
{
	return FString(Keys::Unreal::Ingredients::CallerLabelPrefix) + FString(InId);
}

TSharedPtr<FJsonObject> MakeIngredientObject(
	FStringView InId,
	FStringView InLabel,
	FStringView InDescription,
	TConstArrayView<FName> InTags,
	const TMap<FString, FString>& InCustomDataText,
	EIngredientRelationshipC2PA InRelationship,
	TConstArrayView<FString> InSensitiveDataLabels
	)
{
	const TSharedRef<FJsonObject> Ingredient = MakeShared<FJsonObject>();

	// The label is how the builder keys its ingredients, and so what an action's ingredientIds resolves against. Left
	// unset the library would key this one by a generated identifier the caller never sees and could not name.
	Ingredient->SetStringField(TEXT("label"), MakeCallerIngredientLabel(InId));
	Ingredient->SetStringField(TEXT("relationship"), FString(IngredientMetaDataDetail::ToRelationshipName(InRelationship)));

	// The title is what a viewer shows, which is a different job from the label above: one is read by people, the other
	// only ever by the claim builder.
	if (!InLabel.IsEmpty())
	{
		Ingredient->SetStringField(TEXT("title"), FString(InLabel));
	}

	if (!InDescription.IsEmpty())
	{
		Ingredient->SetStringField(TEXT("description"), FString(InDescription));
	}

	// Always written, even for an ingredient carrying nothing else, because the identifier mirror lives in here and is
	// what keeps the caller's own name recoverable - unprefixed, unlike the label above.
	const TSharedRef<FJsonObject> MetaData = MakeShared<FJsonObject>();
	MetaData->SetStringField(Keys::Unreal::CustomData::IdMetaDataKey, FString(InId));
	UnrealCustomData::WriteTags(*MetaData, InTags);
	if (!UnrealCustomData::WriteCustomData(*MetaData, InCustomDataText))
	{
		return nullptr;
	}
	UnrealCustomData::WriteSensitiveDataLink(*MetaData, InSensitiveDataLabels);

	Ingredient->SetObjectField(TEXT("metadata"), MetaData);
	return Ingredient;
}

TSharedRef<FJsonObject> MakePromptIngredientObject(FStringView InId, FStringView InResourceId)
{
	// The same mirror every ingredient of ours carries, for the same reason: the action naming this one resolves against
	// its label, and a label lost to an archive round trip would fail the signature rather than be dropped.
	const TSharedRef<FJsonObject> MetaData = MakeShared<FJsonObject>();
	MetaData->SetStringField(Keys::Unreal::CustomData::IdMetaDataKey, FString(InId));

	const TSharedRef<FJsonObject> Ingredient = IngredientMetaDataDetail::MakePromptIngredientWithoutData(InId, MetaData);

	// Names the resource rather than carrying the text. Claim build reads those bytes, wraps them in an embedded data
	// assertion and puts the hashed URI it gets back here, which is why no alg or hash is written.
	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetStringField(TEXT("format"), Keys::Unreal::Ingredients::PromptFormat);
	Data->SetStringField(TEXT("identifier"), FString(InResourceId));
	Ingredient->SetObjectField(TEXT("data"), Data);

	return Ingredient;
}

TSharedRef<FJsonObject> MakeSensitivePromptIngredientObject(FStringView InId, const FString& InReferenceLabel)
{
	const TSharedRef<FJsonObject> MetaData = MakeShared<FJsonObject>();
	MetaData->SetStringField(Keys::Unreal::CustomData::IdMetaDataKey, FString(InId));
	UnrealCustomData::WriteSensitiveDataLink(*MetaData, MakeArrayView(&InReferenceLabel, 1));

	return IngredientMetaDataDetail::MakePromptIngredientWithoutData(InId, MetaData);
}

FString ReadIngredientId(const FJsonObject& InIngredient)
{
	const TSharedPtr<FJsonObject>* MetaData = nullptr;
	if (InIngredient.TryGetObjectField(TEXT("metadata"), MetaData))
	{
		FString Id;
		if ((*MetaData)->TryGetStringField(Keys::Unreal::CustomData::IdMetaDataKey, Id))
		{
			return Id;
		}
	}

	// An ingredient recorded before the mirror existed, or by something other than Unreal. Its label is the best answer
	// available, and is the right one wherever a label has survived.
	FString Label;
	InIngredient.TryGetStringField(TEXT("label"), Label);
	return Label;
}

AssetProvenance::FUnrealIngredientData ReadUnrealIngredientData(const FJsonObject& InIngredient)
{
	AssetProvenance::FUnrealIngredientData IngredientData(ReadIngredientId(InIngredient));

	// The manifest's own field names are the standard's, and ours invert them: what a viewer shows is the title, where
	// our Label means that and the ingredient's label is the builder key. @see the mapping table in the README.
	InIngredient.TryGetStringField(TEXT("title"), IngredientData.Label);
	InIngredient.TryGetStringField(TEXT("description"), IngredientData.Description);

	// Written into the ingredient's metadata rather than beside its own fields, which is the only place on an ingredient
	// where a key the library does not recognise survives to a signature.
	const TSharedPtr<FJsonObject>* MetaData = nullptr;
	if (InIngredient.TryGetObjectField(TEXT("metadata"), MetaData))
	{
		UnrealCustomData::ReadTags(**MetaData, IngredientData.Tags);
		UnrealCustomData::ReadCustomData(**MetaData, IngredientData.CustomData);
	}

	return IngredientData;
}

AssetProvenance::FGenericIngredientData ReadGenericIngredientData(const FJsonObject& InIngredient)
{
	AssetProvenance::FGenericIngredientData IngredientData;

	FString Relationship;
	InIngredient.TryGetStringField(TEXT("relationship"), Relationship);
	IngredientData.Relationship = IngredientMetaDataDetail::ToRelationship(Relationship);

	// The manifest's own field names are the standard's, and ours invert them: what a viewer shows is the title, where
	// our Label means that and the ingredient's label is the builder key. @see the mapping table in the README.
	InIngredient.TryGetStringField(TEXT("title"), IngredientData.Label);
	InIngredient.TryGetStringField(TEXT("description"), IngredientData.Description);

	return IngredientData;
}

TSharedPtr<FJsonObject> FindIngredientByAssertionLabel(const FJsonObject& InManifest, FStringView InAssertionLabel)
{
	const TArray<TSharedPtr<FJsonValue>>* const Ingredients = IngredientMetaDataDetail::FindIngredients(InManifest);
	if (!Ingredients || InAssertionLabel.IsEmpty())
	{
		return nullptr;
	}

	for (const TSharedPtr<FJsonValue>& Ingredient : *Ingredients)
	{
		const TSharedPtr<FJsonObject>* IngredientObject = nullptr;
		FString Label;
		if (!Ingredient || !Ingredient->TryGetObject(IngredientObject)
			|| !(*IngredientObject)->TryGetStringField(TEXT("label"), Label))
		{
			continue;
		}

		// Case sensitively, since a label is, and FString's operator== is not.
		if (FStringView(Label).Equals(InAssertionLabel, ESearchCase::CaseSensitive))
		{
			return *IngredientObject;
		}
	}

	return nullptr;
}

bool IsPromptIngredient(const FJsonObject& InIngredient)
{
	// On the ingredient rather than on its data reference, which is where it is written and the only placement that
	// survives a v2 claim at all.
	//
	// **snake_case, not camelCase.** A manifest read back is the library's own Ingredient struct serialized, and its serde
	// names are snake_case; camelCase is what the *signed v3 assertion* carries, which is a different document. Reading
	// the wrong one is silent - the field is simply never found, and every prompt reads as an ordinary input.
	const TArray<TSharedPtr<FJsonValue>>* DataTypes = nullptr;
	if (!InIngredient.TryGetArrayField(TEXT("data_types"), DataTypes))
	{
		return false;
	}

	return DataTypes->ContainsByPredicate([](const TSharedPtr<FJsonValue>& DataType)
	{
		const TSharedPtr<FJsonObject>* DataTypeObject = nullptr;
		FString Type;
		return DataType
			&& DataType->TryGetObject(DataTypeObject)
			&& (*DataTypeObject)->TryGetStringField(TEXT("type"), Type)
			&& Type.Equals(Keys::Standard::Assertions::PromptDataType, ESearchCase::CaseSensitive);
	});
}

bool HasRelationship(const FJsonObject& InIngredient, EIngredientRelationshipC2PA InRelationship)
{
	FString Relationship;
	if (!InIngredient.TryGetStringField(TEXT("relationship"), Relationship))
	{
		return false;
	}

	// Compared as a view, because FString::Equals takes another FString and the name to match against is a view. Case
	// sensitively, since these are case sensitive terms and comparing strings ignores case by default.
	return FStringView(Relationship).Equals(IngredientMetaDataDetail::ToRelationshipName(InRelationship), ESearchCase::CaseSensitive);
}

FString ReadDataResourceUri(const FJsonObject& InIngredient)
{
	const TSharedPtr<FJsonObject>* Data = nullptr;
	FString Identifier;
	if (InIngredient.TryGetObjectField(TEXT("data"), Data))
	{
		// An absolute JUMBF URI once the ingredient has been read back, where what was written was a builder resource
		// name. The library resolves the one into the other when the claim is built.
		(*Data)->TryGetStringField(TEXT("identifier"), Identifier);
	}

	return Identifier;
}

}

#endif // WITH_C2PA
