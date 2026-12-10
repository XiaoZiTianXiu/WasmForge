// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Store/WorkingStoreJsonUtils.h"

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Array.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::ProvenanceC2PA::WorkingStoreJsonDetail
{
/**
 * @return The label InAssertion carries, or an empty string if it is not an object or names none.
 *
 * A store spells the second and later assertions of one kind as a plain label beside an instance number, where the
 * specification spells the same thing as a single label ending in __N. Joined back together here, so that an assertion's
 * identity is one string wherever this file searches for, compares or numbers one - and the same string an action uses
 * to reference it. Reading only the label would leave every repeat of a kind indistinguishable from the first.
 */
static FString GetAssertionLabel(const TSharedPtr<FJsonValue>& InAssertion)
{
	const TSharedPtr<FJsonObject>* AssertionObject = nullptr;
	FString Label;
	if (!InAssertion || !InAssertion->TryGetObject(AssertionObject) || !(*AssertionObject)->TryGetStringField(TEXT("label"), Label))
	{
		return FString();
	}

	// Instance zero is the first of its kind, whose label the specification leaves unsuffixed.
	int32 Instance = 0;
	const bool bIsRepeat = (*AssertionObject)->TryGetNumberField(TEXT("instance"), Instance) && Instance > 0;

	return bIsRepeat ? FString::Printf(TEXT("%s__%d"), *Label, Instance) : Label;
}
}

namespace UE::ProvenanceC2PA::WorkingStoreJsonUtils
{
TSharedPtr<FJsonObject> ParseStore(const FString& InStoreJson)
{
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(InStoreJson);
	TSharedPtr<FJsonObject> Store;
	if (!FJsonSerializer::Deserialize(Reader, Store) || !Store)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The C2PA manifest store could not be parsed.");
		return nullptr;
	}

	return Store;
}

FString FindActiveManifestLabel(const FJsonObject& InStore)
{
	FString ActiveManifestLabel;
	if (!InStore.TryGetStringField(TEXT("active_manifest"), ActiveManifestLabel))
	{
		// Not logged here. Every caller either reports it in its own terms or treats it as "no current version", and a
		// store this malformed would otherwise warn once per question asked of it.
		return FString();
	}

	return ActiveManifestLabel;
}

TSharedPtr<FJsonObject> FindActiveManifest(const FJsonObject& InStore)
{
	const FString ActiveManifestLabel = FindActiveManifestLabel(InStore);
	const TSharedPtr<FJsonObject>* Manifests = nullptr;
	if (ActiveManifestLabel.IsEmpty() || !InStore.TryGetObjectField(TEXT("manifests"), Manifests))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The C2PA manifest store names no active manifest.");
		return nullptr;
	}

	const TSharedPtr<FJsonObject>* ActiveManifest = nullptr;
	if (!(*Manifests)->TryGetObjectField(ActiveManifestLabel, ActiveManifest))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The C2PA manifest store has no manifest '%ls'.", *ActiveManifestLabel);
		return nullptr;
	}

	return *ActiveManifest;
}

TArray<FStoreManifestC2PA> FindAllManifests(const FJsonObject& InStore)
{
	const TSharedPtr<FJsonObject>* Manifests = nullptr;
	if (!InStore.TryGetObjectField(TEXT("manifests"), Manifests))
	{
		// Not logged: FindActiveManifest says the same thing about the same store, and every caller asks it too.
		return {};
	}

	// Sorted so that indexing into the result means the same thing twice running. A JSON object is read into a map,
	// which hands its keys back in a hash order that says nothing about the store.
	//
	// Copied out one at a time rather than through GetKeys, because a JSON object keys itself by a shared string rather
	// than by an FString and there is no overload that fills an array of the latter.
	TArray<FString> Labels;
	Labels.Reserve((*Manifests)->Values.Num());
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Manifest : (*Manifests)->Values)
	{
		Labels.Add(FString(Manifest.Key.ToView()));
	}

	// Ordered case sensitively, and said so, because comparing strings ignores case by default - which would leave two
	// labels differing only in case with no order between them, and so no fixed order for the list they are in.
	Labels.Sort([](const FString& InLeft, const FString& InRight)
	{
		return InLeft.Compare(InRight, ESearchCase::CaseSensitive) < 0;
	});

	TArray<FStoreManifestC2PA> AllManifests;
	AllManifests.Reserve(Labels.Num());
	for (const FString& Label : Labels)
	{
		const TSharedPtr<FJsonObject>* Manifest = nullptr;
		if ((*Manifests)->TryGetObjectField(Label, Manifest))
		{
			AllManifests.Add(FStoreManifestC2PA{ Label, (*Manifest).ToSharedRef() });
		}
	}

	return AllManifests;
}

TSharedPtr<FJsonObject> FindAssertion(const FJsonObject& InManifest, FStringView InLabel)
{
	const TArray<TSharedPtr<FJsonValue>>* Assertions = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("assertions"), Assertions))
	{
		return nullptr;
	}

	for (const TSharedPtr<FJsonValue>& Assertion : *Assertions)
	{
		const TSharedPtr<FJsonObject>* AssertionObject = nullptr;
		if (!Assertion || !Assertion->TryGetObject(AssertionObject))
		{
			continue;
		}

		if (FStringView(WorkingStoreJsonDetail::GetAssertionLabel(Assertion)) == InLabel)
		{
			return *AssertionObject;
		}
	}

	return nullptr;
}

TArray<TSharedPtr<FJsonObject>> FindAssertionBodies(const FJsonObject& InManifest, FStringView InLabelPrefix)
{
	const TArray<TSharedPtr<FJsonValue>>* Assertions = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("assertions"), Assertions))
	{
		return {};
	}

	TArray<TSharedPtr<FJsonObject>> Bodies;
	for (const TSharedPtr<FJsonValue>& Assertion : *Assertions)
	{
		const FString Label = WorkingStoreJsonDetail::GetAssertionLabel(Assertion);
		if (!FStringView(Label).StartsWith(InLabelPrefix, ESearchCase::CaseSensitive))
		{
			continue;
		}

		const TSharedPtr<FJsonObject>* AssertionObject = nullptr;
		const TSharedPtr<FJsonObject>* Data = nullptr;
		if (Assertion->TryGetObject(AssertionObject) && (*AssertionObject)->TryGetObjectField(TEXT("data"), Data))
		{
			Bodies.Add(*Data);
		}
	}

	return Bodies;
}

TArray<TArray<TSharedPtr<FJsonObject>>> FindActionSections(const FJsonObject& InManifest)
{
	const TArray<TSharedPtr<FJsonValue>>* Assertions = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("assertions"), Assertions))
	{
		return {};
	}

	TArray<TArray<TSharedPtr<FJsonObject>>> Sections;
	for (const TSharedPtr<FJsonValue>& Assertion : *Assertions)
	{
		const TSharedPtr<FJsonObject>* AssertionObject = nullptr;
		// Case sensitively, because a label is case sensitive and StartsWith would otherwise ignore case by default.
		if (!Assertion || !Assertion->TryGetObject(AssertionObject)
			|| !WorkingStoreJsonDetail::GetAssertionLabel(Assertion).StartsWith(Keys::Standard::Assertions::ActionsLabelPrefix, ESearchCase::CaseSensitive))
		{
			continue;
		}

		const TSharedPtr<FJsonObject>* Data = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Actions = nullptr;
		if (!(*AssertionObject)->TryGetObjectField(TEXT("data"), Data) || !(*Data)->TryGetArrayField(TEXT("actions"), Actions))
		{
			// An actions assertion with no actions in it is not something to report as a section, since there is nothing
			// in it to index. Still worth saying, because it means a manifest recorded one and we cannot see into it.
			UE_LOGF(LogProvenanceC2PA, Warning, "This manifest records actions in a shape that cannot be read.");
			continue;
		}

		TArray<TSharedPtr<FJsonObject>>& Section = Sections.AddDefaulted_GetRef();
		Section.Reserve(Actions->Num());
		for (const TSharedPtr<FJsonValue>& Action : *Actions)
		{
			const TSharedPtr<FJsonObject>* ActionObject = nullptr;
			if (Action && Action->TryGetObject(ActionObject))
			{
				Section.Add(*ActionObject);
			}
		}
	}

	return Sections;
}

void SetThumbnailRef(FJsonObject& InOutDefinition, FStringView InMimeType, FStringView InIdentifier)
{
	const TSharedRef<FJsonObject> ThumbnailRef = MakeShared<FJsonObject>();
	ThumbnailRef->SetStringField(TEXT("format"), FString(InMimeType));
	ThumbnailRef->SetStringField(TEXT("identifier"), FString(InIdentifier));

	// Set rather than merged into what is there, because the two fields together name one image and half of an old
	// reference beside half of a new one names nothing.
	InOutDefinition.SetObjectField(TEXT("thumbnail"), ThumbnailRef);
}

TSharedPtr<FJsonObject> FindClaimGeneratorInfo(const FJsonObject& InManifest, FStringView InName)
{
	const TArray<TSharedPtr<FJsonValue>>* Generators = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("claim_generator_info"), Generators))
	{
		return nullptr;
	}

	for (const TSharedPtr<FJsonValue>& Generator : *Generators)
	{
		const TSharedPtr<FJsonObject>* GeneratorObject = nullptr;
		FString Name;
		if (Generator && Generator->TryGetObject(GeneratorObject)
			&& (*GeneratorObject)->TryGetStringField(TEXT("name"), Name)
			&& FStringView(Name) == InName)
		{
			return *GeneratorObject;
		}
	}

	return nullptr;
}
}
