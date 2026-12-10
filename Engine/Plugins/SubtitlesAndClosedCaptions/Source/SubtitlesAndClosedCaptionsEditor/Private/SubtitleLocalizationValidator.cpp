// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubtitleLocalizationValidator.h"

#include "AssetRegistry/AssetRegistryHelpers.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/PackageLocalizationUtil.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Sound/SoundWave.h"
#include "Subtitles/SubtitlesAndClosedCaptionsTypes.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SubtitleLocalizationValidator)

#define LOCTEXT_NAMESPACE "SubtitleLocalizationValidator"

namespace
{
	// Reads the referenced USubtitleAsset's path straight from the asset registry tag emitted by
	// USoundWave::GetAssetRegistryTags. Returns an empty string when the Wave carries no subtitle reference.
	// Reading the tag (rather than the Wave's USubtitleReferenceAssetUserData) is what lets the validator compare
	// the source and localized Waves without loading either one.
	FString GetSubtitleAssetReference(const FAssetData& AssetData)
	{
		FString Reference;
		AssetData.GetTagValue<FString>(USubtitleReferenceAssetUserData::GetSubtitleAssetReferenceTagName(), Reference);

		if (!Reference.IsEmpty())
		{
			FSoftObjectPath SoftPath(Reference);
			UAssetRegistryHelpers::FixupRedirectedAssetPath(SoftPath);
			Reference = SoftPath.ToString();
		}

		return Reference;
	}
}

bool USubtitleLocalizationValidator::CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) const
{
	// Validate any SoundWave: a localized variant is checked against its source, and a source Wave is checked against
	// each of its localized variants. ValidateLoadedAsset_Implementation picks the direction.
	return Cast<USoundWave>(InAsset) != nullptr;
}

EDataValidationResult USubtitleLocalizationValidator::ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext)
{
	// Every subtitle reference is read from an asset registry tag (see USoundWave::GetAssetRegistryTags) rather than the
	// loaded objects, so nothing here loads an asset and this validates the last-saved (on-disk) state of each Wave - not
	// unsaved in-memory edits. That is intentional: which state an asset-with-unsaved-changes should be validated against
	// is ambiguous, and validation runs on saved state in the flows that matter (pre-submit changelist checks and cook).
	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	const FString PackageName = InAssetData.PackageName.ToString();

	if (FPackageName::IsLocalizedPackage(PackageName))
	{
		// Direction 1: this is a localized variant - compare it against its source (default-culture) Wave. The variant
		// shares its object (short) name with the source and only the package path differs (mirrors
		// USoundWave::CopyLocalizedSubtitleUserDataFromSource).
		const FString SourcePackageName = FPackageName::GetSourcePackagePath(PackageName);
		if (SourcePackageName.IsEmpty() || SourcePackageName == PackageName)
		{
			AssetPasses(InAsset);
			return EDataValidationResult::Valid;
		}

		const FSoftObjectPath SourceObjectPath(FTopLevelAssetPath(*SourcePackageName, InAssetData.AssetName));
		const FAssetData SourceAssetData = AssetRegistry.GetAssetByObjectPath(SourceObjectPath);
		if (!SourceAssetData.IsValid())
		{
			// Can't locate the source Wave to compare against (renamed, deleted, or not yet synced); let the asset pass.
			AssetPasses(InAsset);
			return EDataValidationResult::Valid;
		}

		const EDataValidationResult Result = ValidateVariantAgainstSource(
			InAssetData, GetSubtitleAssetReference(SourceAssetData), GetSubtitleAssetReference(InAssetData),
			/*bWarnOnLocalizedOnlyOverride*/ true);
		if (Result != EDataValidationResult::Invalid)
		{
			AssetPasses(InAsset);
		}
		return Result;
	}

	// Direction 2: this is a source (default-culture) Wave - confirm each of its localized variants stays in sync.
	// Localized variants are usually not part of the same changelist as the source, so without this an edit to the
	// source's reference would leave its variants unchecked until each happened to be validated on its own. "Failures
	// only": flag variants that are missing or mismatched, but leave the "variant adds a reference the source lacks"
	// case to Direction 1 (it is surfaced when the variant itself is validated) to avoid duplicate noise.
	const FString SourceObjectPathName = InAssetData.GetSoftObjectPath().ToString();
	const FString SourceReference = GetSubtitleAssetReference(InAssetData);

	FString LocalizedRoot;
	if (!FPackageLocalizationUtil::GetLocalizedRoot(SourceObjectPathName, FString(), LocalizedRoot))
	{
		AssetPasses(InAsset);
		return EDataValidationResult::Valid;
	}

	const TArray<FString>* CultureNames = FindOrCacheCulturesForLocalizedRoot(LocalizedRoot);
	if (!CultureNames)
	{
		AssetPasses(InAsset);
		return EDataValidationResult::Valid;
	}

	EDataValidationResult Result = EDataValidationResult::Valid;
	for (const FString& CultureName : *CultureNames)
	{
		FString LocalizedObjectPath;
		if (!FPackageLocalizationUtil::ConvertSourceToLocalized(SourceObjectPathName, CultureName, LocalizedObjectPath))
		{
			continue;
		}

		const FAssetData LocalizedAssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(LocalizedObjectPath));
		if (!LocalizedAssetData.IsValid())
		{
			// No variant exists for this culture - nothing to check.
			continue;
		}

		Result = CombineDataValidationResults(Result, ValidateVariantAgainstSource(
			LocalizedAssetData, SourceReference, GetSubtitleAssetReference(LocalizedAssetData),
			/*bWarnOnLocalizedOnlyOverride*/ false));
	}

	if (Result != EDataValidationResult::Invalid)
	{
		AssetPasses(InAsset);
	}
	return Result;
}

EDataValidationResult USubtitleLocalizationValidator::ValidateVariantAgainstSource(const FAssetData& VariantAssetData, const FString& SourceReference, const FString& VariantReference, const bool bWarnOnLocalizedOnlyOverride)
{
	// Reported against VariantAssetData (not the asset currently being validated) so the message log links to the
	// offending localized variant regardless of which direction we arrived from.
	if (SourceReference == VariantReference)
	{
		// Includes the case where neither Wave has subtitles (both empty) - nothing to enforce.
		return EDataValidationResult::Valid;
	}

	if (SourceReference.IsEmpty())
	{
		// The localized variant references a Subtitle asset its source doesn't. This is an unusual but legitimate
		// per-culture override (CopyLocalizedSubtitleUserDataFromSource deliberately respects an existing reference).
		// Only the variant-direction check warns about it; the source-direction check ignores it (failures only).
		if (bWarnOnLocalizedOnlyOverride)
		{
			AssetMessage(VariantAssetData, EMessageSeverity::Warning, FText::Format(LOCTEXT("LocalizedOnlyOverride",
				"Localized SoundWave references Subtitle asset '{0}', but its source SoundWave has no subtitle reference. This is treated as a deliberate per-culture override - confirm it is intended."),
				FText::FromString(VariantReference)));
		}
		return EDataValidationResult::Valid;
	}

	if (VariantReference.IsEmpty())
	{
		AssetMessage(VariantAssetData, EMessageSeverity::Error, FText::Format(LOCTEXT("MissingLocalizedReference",
			"Localized SoundWave is missing its subtitle reference; its source references Subtitle asset '{0}'. Subtitles will be lost in this culture. Run 'Fix Localized Subtitle Waves' to copy the reference from the source."),
			FText::FromString(SourceReference)));
		return EDataValidationResult::Invalid;
	}

	// Both reference a Subtitle asset, but not the same one - the shared-asset invariant is broken.
	AssetMessage(VariantAssetData, EMessageSeverity::Error, FText::Format(LOCTEXT("MismatchedLocalizedReference",
		"Localized SoundWave references Subtitle asset '{0}', but its source SoundWave references '{1}'. Localized variants must share the source's Subtitle asset. Run 'Fix Localized Subtitle Waves' to restore the source reference."),
		FText::FromString(VariantReference),
		FText::FromString(SourceReference)));
	return EDataValidationResult::Invalid;
}

const TArray<FString>* USubtitleLocalizationValidator::FindOrCacheCulturesForLocalizedRoot(const FString& InLocalizedRootPath)
{
	// Mirrors UEditorValidator_Localization::FindOrCacheCulturesForLocalizedRoot: the cultures with a localized tree are
	// just the subfolders of the L10N root. Cached per root so a full-scan pass over many Waves stays cheap.
	if (const TArray<FString>* CachedCultures = CachedCulturesForLocalizedRoots.Find(InLocalizedRootPath))
	{
		return CachedCultures;
	}

	FString LocalizedRootFilePath;
	if (!FPackageName::TryConvertLongPackageNameToFilename(InLocalizedRootPath, LocalizedRootFilePath))
	{
		return nullptr;
	}

	TArray<FString> CultureNames;
	IFileManager::Get().IterateDirectory(*LocalizedRootFilePath, [&CultureNames](const TCHAR* FilenameOrDirectory, bool bIsDirectory)
	{
		if (bIsDirectory)
		{
			// UE localization resource folders use "en-US" style while ICU uses "en_US"; canonicalize so the names match ConvertSourceToLocalized.
			CultureNames.AddUnique(FCulture::GetCanonicalName(FPaths::GetCleanFilename(FilenameOrDirectory)));
		}
		return true;
	});
	CultureNames.Sort();

	return &CachedCulturesForLocalizedRoots.Add(InLocalizedRootPath, MoveTemp(CultureNames));
}

#undef LOCTEXT_NAMESPACE
