// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"

#include "USDPregenSettings.generated.h"

UCLASS(BlueprintType, config = USDPregen, defaultconfig, meta = (DisplayName = "USD Pregen"))
class USDPREGENINTERCHANGE_API UUSDPregenSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUSDPregenSettings();

	/** Content directory where USD Pregen imports will place assets. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, config, Category = "USD Pregen", meta = (ContentDir))
	FDirectoryPath ImportContentPath;

	/**
	 * Template used to build the package sub-path for UAssets produced by USD Pregen imports.
	 *
	 * Each placeholder is meant to take the form of a `${...}` block,
	 * with one or more $PLACEHOLDERs inside of it. When the $PLACEHOLDER
	 * has value, the whole contents of the block are used, but when it
	 * does not the entire block is skipped.
	 *
	 * For example, if we have
	 * 	- DEFINITION_NAME = "Ball"
	 * 	- DEFINITION_VERSION = "" (or no value)
	 * 	- PERMUTATION_ID = "my_perm"
	 * 	- templateStr = "assets/${$DEFINITION_NAME}/${versions/$DEFINITION_VERSION}/${permutations/id_$PERMUTATION_ID}"
	 *
	 * Then the import will end up producing the path "assets/Ball/permutations/id_my_perm"
	 *
	 * Recognized $PLACEHOLDERS:
	 *   DEFINITION_NAME    - definitions.back().GetName()
	 *   DEFINITION_VERSION - definitions.back().GetVersion()
	 *   DEFINITION_UID     - definitions.back().GetUniqueId()
	 *   PERMUTATION_ID     - targetUid.GetPermutationUid()
	 *   ASSET_TYPE         - the assetType parameter
	 *   METADATA:KEY       - looks up KEY in the leaf definition's
	 *                        metadata VtDictionary (populated from USD
	 *                        assetInfo, less the built-in keys). Nested
	 *                        dicts are descended via colon-separated
	 *                        paths, e.g. METADATA:nested:subcategory.
	 *                        Non-scalar leaf values (dicts/arrays) and
	 *                        missing keys both resolve to empty.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, config, Category = "USD Pregen")
	FString PackageSubPathTemplate = TEXT("assets/${$DEFINITION_NAME}/${versions/$DEFINITION_VERSION}/${permutations/id_$PERMUTATION_ID}");

	/**
	 * Pipeline stack used for USD Pregen scene imports via Interchange.
	 * These pipelines override the default Interchange pipeline stack when importing through the Pregen button.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, config, Category = "USD Pregen", meta = (AllowedClasses = "/Script/InterchangeCore.InterchangePipelineBase, /Script/InterchangeEngine.InterchangeBlueprintPipelineBase, /Script/InterchangeEngine.InterchangePythonPipelineAsset"))
	TArray<FSoftObjectPath> Pipelines;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};
