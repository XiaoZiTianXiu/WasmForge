// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "HAL/FileManager.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tasks/Task.h"

#include "Logic/Validators/JsonValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Logging/SubmitToolLog.h"
#include "Parameters/SubmitToolParameters.h"
#include "Models/SCFile.h"

class FJsonValidatorTestHelper : public FJsonValidator
{
public:
	FJsonValidatorTestHelper()
		: FJsonValidator(
			FName(TEXT("TestJsonValidator")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	bool TestValidateJson(const TArray<FSCFileRef>& InFiles, const UE::Tasks::FCancellationToken& InToken) const
	{
		return ValidateJson(InFiles, InToken);
	}
};

namespace
{
	FString GetTempJsonPath(const FString& InName)
	{
		return FPaths::Combine(FPlatformProcess::UserTempDir(), FString::Printf(TEXT("SubmitToolTest_%s.json"), *InName));
	}

	FSCFileRef MakeSCFileRef(const FString& InPath)
	{
		return MakeShared<FSCFile>(InPath, InPath, ESCFileState::Edit);
	}
}


GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::EmptyFileList", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files;
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);
	CHECK_EQUALS(TEXT("Empty file list returns true"), bResult, true);
}

GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::ValidJson", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	const FString TempPath = GetTempJsonPath(TEXT("ValidJson"));
	FFileHelper::SaveStringToFile(TEXT("{\"key\":\"value\",\"number\":42}"), *TempPath);

	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files = { MakeSCFileRef(TempPath) };
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);

	CHECK_EQUALS(TEXT("Valid JSON file returns true"), bResult, true);

	IFileManager::Get().Delete(*TempPath);
}

GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::ValidJsonArray", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	const FString TempPath = GetTempJsonPath(TEXT("ValidJsonArray"));
	FFileHelper::SaveStringToFile(TEXT("[1,2,3]"), *TempPath);

	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files = { MakeSCFileRef(TempPath) };
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);

	CHECK_EQUALS(TEXT("Valid JSON array returns true"), bResult, true);

	IFileManager::Get().Delete(*TempPath);
}

GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::InvalidJson", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidators, ELogVerbosity::Fatal);
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidatorsResult, ELogVerbosity::Fatal);

	const FString TempPath = GetTempJsonPath(TEXT("InvalidJson"));
	FFileHelper::SaveStringToFile(TEXT("{invalid json}"), *TempPath);

	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files = { MakeSCFileRef(TempPath) };
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);

	CHECK_EQUALS(TEXT("Invalid JSON file returns false"), bResult, false);

	IFileManager::Get().Delete(*TempPath);
}

GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::NonExistentFile", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidators, ELogVerbosity::Fatal);
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidatorsResult, ELogVerbosity::Fatal);

	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files = { MakeSCFileRef(TEXT("/nonexistent/path/file.json")) };
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);
	CHECK_EQUALS(TEXT("Non-existent file returns false"), bResult, false);
}

GROUP_TEST_CASE("JsonValidatorTest", "SubmitTool::Logic::Validators::FJsonValidator::ValidateJson::MixedValidAndInvalid", "[SubmitTool][Logic][Validators][FJsonValidator]")
{
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidators, ELogVerbosity::Fatal);
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogValidatorsResult, ELogVerbosity::Fatal);

	const FString ValidPath = GetTempJsonPath(TEXT("Mixed_Valid"));
	const FString InvalidPath = GetTempJsonPath(TEXT("Mixed_Invalid"));
	FFileHelper::SaveStringToFile(TEXT("{\"ok\":true}"), *ValidPath);
	FFileHelper::SaveStringToFile(TEXT("not json at all"), *InvalidPath);

	FJsonValidatorTestHelper Helper;
	UE::Tasks::FCancellationToken CancellationToken;
	TArray<FSCFileRef> Files = { MakeSCFileRef(ValidPath), MakeSCFileRef(InvalidPath) };
	bool bResult = Helper.TestValidateJson(Files, CancellationToken);

	CHECK_EQUALS(TEXT("One invalid file causes overall failure"), bResult, false);

	IFileManager::Get().Delete(*ValidPath);
	IFileManager::Get().Delete(*InvalidPath);
}

#endif
