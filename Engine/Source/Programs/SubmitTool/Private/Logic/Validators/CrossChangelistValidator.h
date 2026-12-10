// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Validators/ValidatorBase.h"

namespace SubmitToolParseConstants
{
	const FString CrossChangelistValidator = TEXT("CrossChangelistValidator");
}

class FCrossChangelistValidator : public FValidatorBase
{
public:
	using FValidatorBase::FValidatorBase;

	virtual bool Validate(const FString& InCLDescription, const TArray<FSCFileRef>& InFilteredFilesInCL, const TArray<const FTag*>& InTags) override;
	virtual const FString& GetValidatorTypeName() const override { return SubmitToolParseConstants::CrossChangelistValidator; }

protected:
	TMap<FString, TArray<FString>> LoadUncontrolledCLs(const FString& InFile) const;

private:
	bool CheckHeaderAndCppInDifferentChangelist();
	bool CheckForFilesInUncontrolledCLFile(const TSet<FString>& InUProjects, const TSet<FString>& InUEFNProjects);

	TSet<FString> ExtractUProjectFiles(const TArray<FString>& InFiles);
	TSet<FString> ExtractSubProjectFiles(const TArray<FString>& InFiles);

};
