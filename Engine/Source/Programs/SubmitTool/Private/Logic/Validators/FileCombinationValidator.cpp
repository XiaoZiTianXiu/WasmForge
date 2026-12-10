// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileCombinationValidator.h"

#include "Internationalization/Regex.h"
#include "Logic/Services/Interfaces/IChangelistService.h"
#include "Logic/Validators/ValidatorFactory.h"
#include "Misc/StringOutputDevice.h"
#include "Models/ModelInterface.h"

REGISTER_VALIDATOR_TYPE(SubmitToolParseConstants::FileCombinationValidator, FFileCombinationValidator)

namespace
{
	// Returns up to MaxToShow file paths joined by ", " with a "+N more" suffix if capped.
	FString JoinFilesWithCap(const TArray<FString>& Files, int32 MaxToShow = 3)
	{
		if (Files.IsEmpty())
		{
			return TEXT("(none)");
		}
		const int32 NumToShow = FMath::Min(MaxToShow, Files.Num());
		FString Result = FString::Join(TArrayView<const FString>(Files.GetData(), NumToShow), TEXT(", "));
		if (Files.Num() > MaxToShow)
		{
			Result += FString::Printf(TEXT(" (+%d more)"), Files.Num() - MaxToShow);
		}
		return Result;
	}
}

FFileCombinationValidator::FFileCombinationValidator(const FName& InNameId, const FSubmitToolParameters& InParameters, TSharedRef<FSubmitToolServiceProvider> InServiceProvider, const FString& InDefinition)
	: FValidatorBaseAsync(InNameId, InParameters, InServiceProvider, InDefinition)
{
	ParseDefinition(InDefinition);
}

void FFileCombinationValidator::StartAsyncWork(const FString& CLDescription, const TArray<FSCFileRef>& FilteredFilesInCL, const TArray<const FTag*>& Tags)
{
	// Snapshot the full CL file list on the game thread before entering the task.
	// Rules need to match against all files in the CL, not just the AppliesToCLRegex-filtered subset.
	TArray<FSCFileRef> AllFilesInCL;
	if (TSharedPtr<IChangelistService> ChangelistService = ServiceProvider.Pin()->GetService<IChangelistService>())
	{
		AllFilesInCL = ChangelistService->GetFilesInCL();
	}

	TArray<FSCFileRef> TriggerFiles = FilteredFilesInCL;
	this->StartAsyncTask([this, AllFilesInCL = MoveTemp(AllFilesInCL), TriggerFiles = MoveTemp(TriggerFiles)](const UE::Tasks::FCancellationToken& InCancellationToken) -> bool
	{
		return EvaluateRules(AllFilesInCL, TriggerFiles, InCancellationToken);
	});
}

bool FFileCombinationValidator::EvaluateRules(const TArray<FSCFileRef>& InAllFilesInCL, const TArray<FSCFileRef>& InTriggerFiles, const UE::Tasks::FCancellationToken& InCancellationToken) const
{
	bool bAllErrorRulesPassed = true;
	const FFileCombinationValidatorDefinition* TypedDef = GetTypedDefinition<FFileCombinationValidatorDefinition>();

	for (const FFileCombinationRule& Rule : TypedDef->Rules)
	{
		if (InCancellationToken.IsCanceled())
		{
			break;
		}

		if (Rule.BuiltPatterns.IsEmpty())
		{
			continue;
		}

		// For each pattern, collect every CL file path that matches it
		TArray<TArray<FString>> MatchedFiles;
		MatchedFiles.SetNum(Rule.BuiltPatterns.Num());

		for (int32 PatIdx = 0; PatIdx < Rule.BuiltPatterns.Num(); ++PatIdx)
		{
			for (const FSCFileRef& File : InAllFilesInCL)
			{
				if (FRegexMatcher(*Rule.BuiltPatterns[PatIdx], File->GetFilename()).FindNext())
				{
					MatchedFiles[PatIdx].Add(File->GetFilename());
				}
			}
		}

		bool bRulePassed = true;
		FString ViolationDetail;

		switch (Rule.Operator)
		{
			case EFileCombinationOperator::Require:
			{
				for (int32 i = 0; i < MatchedFiles.Num(); ++i)
				{
					if (MatchedFiles[i].IsEmpty())
					{
						ViolationDetail += FString::Printf(TEXT("\n  Missing: \"%s\" matched no files in CL"), *Rule.RegexPatterns[i]);
						bRulePassed = false;
					}
				}
				break;
			}
			case EFileCombinationOperator::ExclusiveOr:
			{
				if (Rule.BuiltPatterns.Num() < 2)
				{
					UE_LOGF(LogSubmitTool, Warning, "[%ls] ExclusiveOr rule \"%ls\" has fewer than 2 patterns and will never produce a meaningful result — skipping", *GetValidatorName(), *Rule.Message);
					continue;
				}

				TArray<int32> MatchingIndices;
				for (int32 i = 0; i < MatchedFiles.Num(); ++i)
				{
					if (!MatchedFiles[i].IsEmpty()) MatchingIndices.Add(i);
				}

				if (MatchingIndices.Num() != 1)
				{
					bRulePassed = false;
					if (MatchingIndices.IsEmpty())
					{
						ViolationDetail += TEXT("\n  No patterns matched any files in the CL (exactly one required)");
					}
					else
					{
						for (const int32 Idx : MatchingIndices)
						{
							ViolationDetail += FString::Printf(TEXT("\n  \"%s\" matched: %s"), *Rule.RegexPatterns[Idx], *JoinFilesWithCap(MatchedFiles[Idx]));
						}
					}
				}
				break;
			}

			case EFileCombinationOperator::Forbid:
			{
				for (int32 i = 0; i < MatchedFiles.Num(); ++i)
				{
					if (!MatchedFiles[i].IsEmpty())
					{
						bRulePassed = false;
						ViolationDetail += FString::Printf(TEXT("\n  \"%s\" matched: %s"), *Rule.RegexPatterns[i], *JoinFilesWithCap(MatchedFiles[i]));
					}
				}
				break;
			}
			default:
			{
				LogFailure(FString::Printf(TEXT("[%s] Invalid configuration for rule with Regex Patterns: %s"), *GetValidatorName(), *FString::Join(Rule.RegexPatterns, TEXT(" - "))));
				break;
			}
		}

		if (!bRulePassed)
		{
			TArray<FString> TriggerFileNames;
			for (const FSCFileRef& File : InTriggerFiles)
			{
				TriggerFileNames.Add(File->GetFilename());
			}
			const FString TriggerDetail = TriggerFileNames.IsEmpty() ? TEXT("") : FString::Printf(TEXT("\n  Triggered by: %s"), *JoinFilesWithCap(TriggerFileNames));
			const FString Msg = FString::Printf(TEXT("[%s] %s%s%s"), *GetValidatorName(), *Rule.Message, *TriggerDetail, *ViolationDetail);
			const bool bForceWarning = Rule.Severity == EFileCombinationRuleSeverity::Warning;
			LogFailure(Msg, bForceWarning);

			if (!bForceWarning || Definition->bTreatWarningsAsErrors)
			{
				bAllErrorRulesPassed = false;
			}
		}
	}

	return bAllErrorRulesPassed;
}

void FFileCombinationValidator::ParseDefinition(const FString& InDefinition)
{
	FStringOutputDevice Errors;
	FFileCombinationValidatorDefinition LocalDef;
	FFileCombinationValidatorDefinition::StaticStruct()->ImportText(*InDefinition, &LocalDef, nullptr, 0, &Errors, FFileCombinationValidatorDefinition::StaticStruct()->GetName());

	if (!Errors.IsEmpty())
	{
		UE_LOGF(LogSubmitTool, Error, "[%ls] Error loading parameter file %ls", *GetValidatorName(), *Errors);
		FModelInterface::SetErrorState();
	}
	else
	{
		for (FFileCombinationRule& Rule : LocalDef.Rules)
		{
			for (const FString& PatternStr : Rule.RegexPatterns)
			{
				TSharedPtr<FRegexPattern> Pattern = MakeShared<FRegexPattern>(PatternStr, ERegexPatternFlags::CaseInsensitive);
				if (FRegexMatcher(*Pattern, FString()).GetBeginLimit() == INDEX_NONE)
				{
					UE_LOGF(LogSubmitTool, Error, "[%ls] Invalid regex pattern \"%ls\" in rule \"%ls\"", *GetValidatorName(), *PatternStr, *Rule.Message);
					FModelInterface::SetErrorState();
					continue;
				}
				Rule.BuiltPatterns.Add(MoveTemp(Pattern));
			}
		}
	}

	Definition = MakeUnique<FFileCombinationValidatorDefinition>(MoveTemp(LocalDef));
}
