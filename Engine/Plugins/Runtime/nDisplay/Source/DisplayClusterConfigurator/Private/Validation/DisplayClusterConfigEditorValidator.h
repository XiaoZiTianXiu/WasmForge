// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterConfiguratorScriptTypes.h"
#include "EditorValidatorBase.h"

#include "DisplayClusterConfigEditorValidator.generated.h"

class UDisplayClusterBlueprint;

namespace UE::DisplayClusterConfigurator::Validation
{
	/**
	 * Runs the nDisplay config validators (UDisplayClusterConfigurationValidator) on the asset's config, as compiling
	 * the asset does, without compiling or changing it. Empty when the config is valid or the asset has no config.
	 */
	TArray<FDisplayClusterConfigValidationMessage> ValidateBlueprintConfig(UDisplayClusterBlueprint* Blueprint);
}

/**
 * Reports the nDisplay config validation findings of nDisplay assets through Data Validation ("Validate Assets",
 * validate on save, UEditorValidatorSubsystem): errors fail the asset, warnings are reported as warnings.
 */
UCLASS()
class UDisplayClusterConfigEditorValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

protected:
	//~ Begin UEditorValidatorBase
	virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) override;
	//~ End UEditorValidatorBase
};
