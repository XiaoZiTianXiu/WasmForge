// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBaseAsync.h"

namespace SubmitToolParseConstants
{
	const FString PackageDataValidator = TEXT("PackageDataValidator");
}

class FPackageDataValidator final : public FValidatorBaseAsync
{
public:
	using FValidatorBaseAsync::FValidatorBaseAsync;

	FPackageDataValidator(const FName& InNameId, const FSubmitToolParameters& InParameters, TSharedRef<FSubmitToolServiceProvider> InServiceProvider, const FString& InDefinition);
	virtual ~FPackageDataValidator() = default;

	virtual void StartAsyncWork(const FString& InCLDescription, const TArray<FSCFileRef>& InFilteredFilesInCL, const TArray<const FTag*>& InTags) override;
private:

	virtual void ParseDefinition(const FString& InDefinition) override;

	

	virtual const FString& GetValidatorTypeName() const override
	{
		return SubmitToolParseConstants::PackageDataValidator;
	}
};
