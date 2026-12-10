// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/Json/ManifestReaderUtilsC2PA.h"

#if WITH_C2PA

#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Actions/ActionMetaDataC2PA.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"

namespace UE::ProvenanceC2PA::ManifestReaderUtils
{
TArray<TSharedPtr<FJsonObject>> FindNamedIngredients(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction,
	TFunctionRef<bool(const FJsonObject&)> InKeep)
{
	if (!InManifest || !InAction)
	{
		return {};
	}

	TArray<TSharedPtr<FJsonObject>> Ingredients;
	for (const FString& AssertionLabel : ActionMetaData::ReadIngredientAssertionLabels(*InAction))
	{
		const TSharedPtr<FJsonObject> Ingredient = IngredientMetaData::FindIngredientByAssertionLabel(*InManifest, AssertionLabel);
		if (!Ingredient)
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "An action names '%ls' as an ingredient, which this manifest does not hold.", *AssertionLabel);
			continue;
		}

		if (InKeep(*Ingredient))
		{
			Ingredients.Add(Ingredient);
		}
	}

	return Ingredients;
}
}

#endif // WITH_C2PA
