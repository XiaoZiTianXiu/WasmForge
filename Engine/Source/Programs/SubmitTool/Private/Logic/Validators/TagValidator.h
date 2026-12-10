// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBase.h"
struct FUserData;
class FTag;

namespace SubmitToolParseConstants
{
	const FString TagValidator = TEXT("TagValidator");
}

class FTagValidator : public FValidatorBase
{
public:
	using FValidatorBase::FValidatorBase;

	virtual bool Validate(const FString& InCLDescription, const TArray<FSCFileRef>& InFilteredFilesInCL, const TArray<const FTag*>& InTags) override;
	virtual const FString& GetValidatorTypeName() const override { return SubmitToolParseConstants::TagValidator; }

protected:
	bool ValidateTag(const FTag* InTag, const TArray<TSharedPtr<FUserData>>& InP4Users, const TArray<TSharedPtr<FString>>& InP4Groups) const;

	virtual void Tick(float InDeltaTime) override;

private:
	TArray<const FTag*> P4UserTags;
	bool bHasFinished = false;
	bool bResult = false;
};
