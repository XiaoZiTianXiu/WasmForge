// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IniValidator.h"

#include "Logic/Validators/ValidatorFactory.h"
#include "Misc/ConfigContext.h"
#include "Misc/ConfigUtilities.h"
#include "Misc/StringOutputDevice.h"

#include "Models/ModelInterface.h"

REGISTER_VALIDATOR_TYPE(SubmitToolParseConstants::IniValidator, FIniValidator)


void FIniValidator::StartAsyncWork(const FString& CLDescription, const TArray<FSCFileRef>& FilteredFilesInCL, const TArray<const FTag*>& Tags)
{
	TArray<TArray<FSCFileRef>> Batches;
	Batches.Add(TArray<FSCFileRef>());

	// Change the batching if needed
	const int32 MaxTasks = FMath::Max(1, FilteredFilesInCL.Num() / 4);
	for (const FSCFileRef& File : FilteredFilesInCL)
	{
		if (Batches.Last().Num() >= MaxTasks)
		{
			Batches.Add(TArray<FSCFileRef>());
		}

		Batches.Last().Add(File);
	}

	for (const TArray<FSCFileRef>& Batch : Batches)
	{
		StartAsyncTask([this, Batch](const UE::Tasks::FCancellationToken& InCancellationToken) -> bool
			{
				return ValidateInis(Batch, InCancellationToken);
			});
	}
}

bool FIniValidator::ValidateInis(const TArray<FSCFileRef>& InFilteredFilesInCL, const UE::Tasks::FCancellationToken& InCancellationToken) const
{
	bool bValid = true;

	for (const FSCFileRef& File : InFilteredFilesInCL)
	{
		if (InCancellationToken.IsCanceled())
		{
			break;
		}

		const FString& Filename = File->GetFilename();

		// load it using standard .ini parsing
		FConfigFile IniFile;
		FConfigContext Context = FConfigContext::ReadSingleIntoLocalFile(IniFile);
		if (!Context.Load(*Filename))
		{
			LogFailure(FString::Printf(TEXT("[%s] %s: Failed to load ini file contents. If the file is empty, delete it instead of checking in!"), *GetValidatorName(), *Filename));
			bValid = false;
			continue;
		}

		TArray<FString> Errors;
		UE::ConfigUtilities::ValidateConfigFileSyntax(IniFile, Filename, Errors);

		for (const FString& Error : Errors)
		{
			LogFailure(FString::Printf(TEXT("[%s] %s"), *GetValidatorName(), *Error));
			bValid = false;
		}
	}

	return bValid;
}