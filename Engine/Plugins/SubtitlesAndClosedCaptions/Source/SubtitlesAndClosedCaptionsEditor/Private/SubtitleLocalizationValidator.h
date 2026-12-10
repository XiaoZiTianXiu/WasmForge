// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorValidatorBase.h"

#include "SubtitleLocalizationValidator.generated.h"

/**
 *  Validates that a localized USoundWave variant's subtitle reference stays in sync with its source (default-culture) Wave.
 *
 *  Runs in both directions: a localized variant compares it against its source; source Waves check corresponding localized variants.
 *  All comparisons read the subtitle reference from an asset registry tag (see USoundWave::GetAssetRegistryTags) and never load an asset.
 */
UCLASS()
class USubtitleLocalizationValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

protected:
	virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) override;

private:
	// Compares one (source, localized variant) pair and reports any problem against VariantAssetData. Returns Invalid for
	// a missing or mismatched variant reference. A variant that references a Subtitle asset the source lacks only warns
	// when bWarnOnLocalizedOnlyOverride is set (the variant-direction check); the source-direction check leaves it alone.
	EDataValidationResult ValidateVariantAgainstSource(const FAssetData& VariantAssetData, const FString& SourceReference, const FString& VariantReference, bool bWarnOnLocalizedOnlyOverride);

	// The cultures that have a localized tree under InLocalizedRootPath (its subfolders), cached per root. Returns null
	// only if the root path can't be resolved to a directory.
	const TArray<FString>* FindOrCacheCulturesForLocalizedRoot(const FString& InLocalizedRootPath);

	TMap<FString, TArray<FString>> CachedCulturesForLocalizedRoots;
};
