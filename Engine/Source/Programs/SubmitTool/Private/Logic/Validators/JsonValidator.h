// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBaseAsync.h"
#include "Tasks/Task.h"

namespace SubmitToolParseConstants
{
	const FString JsonValidator = TEXT("JsonValidator");
}

class FJsonValidator : public FValidatorBaseAsync
{
public:
	FJsonValidator(const FName& InNameId, const FSubmitToolParameters& InParameters, TSharedRef<FSubmitToolServiceProvider> InServiceProvider, const FString& InDefinition);

	virtual void StartAsyncWork(const FString& CLDescription, const TArray<FSCFileRef>& FilteredFilesInCL, const TArray<const FTag*>& Tags) override;

protected:
	bool ValidateJson(const TArray<FSCFileRef>& InFilteredFilesInCL, const UE::Tasks::FCancellationToken& InCancellationToken) const;
	virtual void ParseDefinition(const FString& InDefinition) override;

	virtual const FString& GetValidatorTypeName() const override
	{
		return SubmitToolParseConstants::JsonValidator;
	}
};
