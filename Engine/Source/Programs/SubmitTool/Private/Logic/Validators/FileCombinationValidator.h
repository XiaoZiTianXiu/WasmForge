// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBaseAsync.h"

namespace SubmitToolParseConstants
{
	const FString FileCombinationValidator = TEXT("FileCombinationValidator");
}

///
/// Async validator that enforces logical combination rules between groups of files in the CL.
///
/// Each rule specifies a set of regex patterns and an operator (Require, ExclusiveOr, Forbid).
/// A pattern "matches" when at least one file path in the full CL file list satisfies the regex.
/// Rules may have per-rule severity (Warning or Error).
///
class FFileCombinationValidator final : public FValidatorBaseAsync
{
public:
	FFileCombinationValidator(const FName& InNameId, const FSubmitToolParameters& InParameters, TSharedRef<FSubmitToolServiceProvider> InServiceProvider, const FString& InDefinition);

	virtual void StartAsyncWork(const FString& CLDescription, const TArray<FSCFileRef>& FilteredFilesInCL, const TArray<const FTag*>& Tags) override;

protected:
	virtual void ParseDefinition(const FString& InDefinition) override;

	virtual const FString& GetValidatorTypeName() const override
	{
		return SubmitToolParseConstants::FileCombinationValidator;
	}

private:
	bool EvaluateRules(const TArray<FSCFileRef>& InAllFilesInCL, const TArray<FSCFileRef>& InTriggerFiles, const UE::Tasks::FCancellationToken& InCancellationToken) const;
};
