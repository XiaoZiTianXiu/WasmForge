// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBaseAsync.h"
#include "Tasks/Task.h"

namespace SubmitToolParseConstants
{
	const FString IniValidator = TEXT("IniValidator");
}

class FIniValidator final : public FValidatorBaseAsync
{
public:
	using FValidatorBaseAsync::FValidatorBaseAsync;

	virtual void StartAsyncWork(const FString& CLDescription, const TArray<FSCFileRef>& FilteredFilesInCL, const TArray<const FTag*>& Tags) override;

protected:
	bool ValidateInis(const TArray<FSCFileRef>& InFilteredFilesInCL, const UE::Tasks::FCancellationToken& InCancellationToken) const;

	virtual const FString& GetValidatorTypeName() const override
	{
		return SubmitToolParseConstants::IniValidator;
	}
};
