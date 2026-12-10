// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestChangelistValidator.h"

#include "AssetRegistry/AssetData.h"
#include "DataValidationChangelist.h"
#include "Misc/DataValidation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TestChangelistValidator)

#if WITH_DEV_AUTOMATION_TESTS

ETestChangelistValidatorMode UTestChangelistValidator::Mode = ETestChangelistValidatorMode::Inactive;

FText UTestChangelistValidator::FailureText()
{
	return INVTEXT("Test validator rejected this changelist");
}

bool UTestChangelistValidator::CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const
{
	return Mode != ETestChangelistValidatorMode::Inactive && InObject && InObject->IsA<UDataValidationChangelist>();
}

EDataValidationResult UTestChangelistValidator::ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& Context)
{
	if (Mode == ETestChangelistValidatorMode::Fail)
	{
		Context.AddError(FailureText());
		return EDataValidationResult::Invalid;
	}
	return EDataValidationResult::Valid;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
