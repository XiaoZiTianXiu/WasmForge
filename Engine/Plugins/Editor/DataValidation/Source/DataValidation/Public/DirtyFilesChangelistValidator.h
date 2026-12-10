// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorValidatorBase.h"
#include "DirtyFilesChangelistValidator.generated.h"

#define UE_API DATAVALIDATION_API

class UPackage;

/**
* Validates there is no unsaved files in the changelist about to be submitted.
*/
UCLASS(MinimalAPI)
class UDirtyFilesChangelistValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

protected:
	UE_API virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) const override;
	UE_API virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext) override;
};

#undef UE_API
