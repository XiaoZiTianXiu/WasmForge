// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestInterface/ProvenanceValidationTestAPI.h"

#if WITH_AUTOMATION_WORKER

#if WITH_C2PA

#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "ProvenanceC2PAModule.h"
#include "Provenance/Store/WorkingStoreUtils.h"

namespace UE::ProvenanceC2PA::ValidationTestDetail
{
/** Adds the entries of InStatusLists' failure list, one of the success / informational / failure triples a report holds. */
static void AppendFailures(const FJsonObject& InStatusLists, TArray<TestInterface::FValidationFailureItem>& OutFailures)
{
	const TArray<TSharedPtr<FJsonValue>>* Failures = nullptr;
	if (!InStatusLists.TryGetArrayField(TEXT("failure"), Failures))
	{
		return;
	}

	for (const TSharedPtr<FJsonValue>& Failure : *Failures)
	{
		const TSharedPtr<FJsonObject>* FailureObject = nullptr;
		if (!Failure || !Failure->TryGetObject(FailureObject))
		{
			continue;
		}

		TestInterface::FValidationFailureItem Item;
		(*FailureObject)->TryGetStringField(TEXT("code"), Item.Code);
		(*FailureObject)->TryGetStringField(TEXT("url"), Item.Url);
		(*FailureObject)->TryGetStringField(TEXT("explanation"), Item.Explanation);

		// The same failure is often repeated by a later manifest's report.
		OutFailures.AddUnique(MoveTemp(Item));
	}
}

static TArray<TestInterface::FValidationFailureItem>& FindOrAddFailures(
	TestInterface::FProvenanceValidationResult& InOutResult, const FString& InManifestLabel
	)
{
	TestInterface::FManifestValidationResult* const Found = InOutResult.Manifests.FindByPredicate(
		[&InManifestLabel](const TestInterface::FManifestValidationResult& InManifest)
		{
			return InManifest.ManifestLabel == InManifestLabel;
		}
	);
	if (Found)
	{
		return Found->Failures;
	}

	return InOutResult.Manifests.Add_GetRef({ .ManifestLabel = InManifestLabel }).Failures;
}

/** Adds the failures of a validation_results object reporting on InManifestLabel, including those of its ingredient deltas. */
static void AppendReport(
	const FJsonObject& InValidationResults, const FString& InManifestLabel, TestInterface::FProvenanceValidationResult& InOutResult
	)
{
	TArray<TestInterface::FValidationFailureItem>& Failures = FindOrAddFailures(InOutResult, InManifestLabel);

	const TSharedPtr<FJsonObject>* ActiveManifest = nullptr;
	if (InValidationResults.TryGetObjectField(TEXT("activeManifest"), ActiveManifest))
	{
		AppendFailures(**ActiveManifest, Failures);
	}

	const TArray<TSharedPtr<FJsonValue>>* IngredientDeltas = nullptr;
	if (!InValidationResults.TryGetArrayField(TEXT("ingredientDeltas"), IngredientDeltas))
	{
		return;
	}

	for (const TSharedPtr<FJsonValue>& Delta : *IngredientDeltas)
	{
		const TSharedPtr<FJsonObject>* DeltaObject = nullptr;
		const TSharedPtr<FJsonObject>* ValidationDeltas = nullptr;
		if (Delta && Delta->TryGetObject(DeltaObject) && (*DeltaObject)->TryGetObjectField(TEXT("validationDeltas"), ValidationDeltas))
		{
			AppendFailures(**ValidationDeltas, Failures);
		}
	}
}

/** Adds the report each of InManifest's ingredients carries for its own manifest. */
static void AppendIngredientReports(const FJsonObject& InManifest, TestInterface::FProvenanceValidationResult& InOutResult)
{
	const TArray<TSharedPtr<FJsonValue>>* Ingredients = nullptr;
	if (!InManifest.TryGetArrayField(TEXT("ingredients"), Ingredients))
	{
		return;
	}

	for (const TSharedPtr<FJsonValue>& Ingredient : *Ingredients)
	{
		const TSharedPtr<FJsonObject>* IngredientObject = nullptr;
		if (!Ingredient || !Ingredient->TryGetObject(IngredientObject))
		{
			continue;
		}

		// The report is about the ingredient's manifest, not about InManifest. Ingredients without a manifest carry none.
		FString IngredientManifestLabel;
		const TSharedPtr<FJsonObject>* ValidationResults = nullptr;
		const bool bHasReport = (*IngredientObject)->TryGetStringField(TEXT("active_manifest"), IngredientManifestLabel)
			&& (*IngredientObject)->TryGetObjectField(TEXT("validation_results"), ValidationResults);
		if (bHasReport)
		{
			AppendReport(**ValidationResults, IngredientManifestLabel, InOutResult);
		}
	}
}

static TestInterface::FProvenanceValidationResult CollectFailures(const FJsonObject& InStore)
{
	TestInterface::FProvenanceValidationResult Result;

	// validation_status is skipped: it repeats the failures of the active manifest's report.
	const TSharedPtr<FJsonObject>* ValidationResults = nullptr;
	if (InStore.TryGetObjectField(TEXT("validation_results"), ValidationResults))
	{
		AppendReport(**ValidationResults, WorkingStoreJsonUtils::FindActiveManifestLabel(InStore), Result);
	}

	for (const WorkingStoreJsonUtils::FStoreManifestC2PA& Manifest : WorkingStoreJsonUtils::FindAllManifests(InStore))
	{
		AppendIngredientReports(*Manifest.Manifest, Result);
	}

	return Result;
}
}

#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::TestInterface
{
TOptional<FProvenanceValidationResult> ValidateProvenanceData(FStringView InFilePath)
{
#if WITH_C2PA
	if (!FProvenanceC2PAModule::IsLibraryAvailable())
	{
		return {};
	}

	const FString FilePath(InFilePath);
	TArray<uint8> Content;
	if (!FFileHelper::LoadFileToArray(Content, *FilePath))
	{
		return {};
	}

	const FManifestStoreSourceC2PA Source{ .Bytes = Content, .MediaType = FPaths::GetExtension(FilePath), .bVerify = true, .bExpectsStore = false };
	const TSharedPtr<FJsonObject> Store = WorkingStoreUtils::ReadStore(Source);
	if (!Store)
	{
		return {};
	}

	return ValidationTestDetail::CollectFailures(*Store);
#else
	return {};
#endif // WITH_C2PA
}
}

#endif // WITH_AUTOMATION_WORKER
