// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Logic/Validators/CrossChangelistValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FCrossChangelistValidatorTestHelper : public FCrossChangelistValidator
{
public:
	FCrossChangelistValidatorTestHelper()
		: FCrossChangelistValidator(
			FName(TEXT("TestCrossChangelist")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	TMap<FString, TArray<FString>> TestLoadUncontrolledCLs(const FString& InFile) const
	{
		return LoadUncontrolledCLs(InFile);
	}
};

namespace
{
	FString GetTempFilePath()
	{
		return FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("SubmitToolTest_UncontrolledCLs.json"));
	}

	void WriteTempFile(const FString& Content)
	{
		FFileHelper::SaveStringToFile(Content, *GetTempFilePath());
	}

	void DeleteTempFile()
	{
		IFileManager::Get().Delete(*GetTempFilePath());
	}
}


GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::NonExistentFile", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(TEXT("/nonexistent/path/file.json"));
	CHECK_EQUALS(TEXT("Non-existent file returns empty map"), Result.Num(), 0);
}

GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::ValidJsonSingleChangelist", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	const FString Json = TEXT(R"({"version":1,"changelists":[{"description":"My CL","files":["file1.cpp","file2.h"]}]})");
	WriteTempFile(Json);

	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(GetTempFilePath());

	CHECK_EQUALS(TEXT("One changelist is parsed"), Result.Num(), 1);
	CHECK_EQUALS(TEXT("Changelist description key exists"), Result.Contains(TEXT("My CL")), true);
	CHECK_EQUALS(TEXT("Changelist contains two files"), Result[TEXT("My CL")].Num(), 2);

	DeleteTempFile();
}

GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::ValidJsonMultipleChangelists", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	const FString Json = TEXT(R"({"version":1,"changelists":[{"description":"CL One","files":["a.cpp"]},{"description":"CL Two","files":["b.cpp","c.cpp"]}]})");
	WriteTempFile(Json);

	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(GetTempFilePath());

	CHECK_EQUALS(TEXT("Two changelists are parsed"), Result.Num(), 2);
	CHECK_EQUALS(TEXT("CL One has one file"), Result[TEXT("CL One")].Num(), 1);
	CHECK_EQUALS(TEXT("CL Two has two files"), Result[TEXT("CL Two")].Num(), 2);

	DeleteTempFile();
}

GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::EmptyFilesArray", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	const FString Json = TEXT(R"({"version":1,"changelists":[{"description":"Empty CL","files":[]}]})");
	WriteTempFile(Json);

	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(GetTempFilePath());

	CHECK_EQUALS(TEXT("Changelist with empty files is parsed"), Result.Num(), 1);
	CHECK_EQUALS(TEXT("Empty files array produces empty array"), Result[TEXT("Empty CL")].Num(), 0);

	DeleteTempFile();
}

GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::VersionTooHigh", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	const FString Json = TEXT(R"({"version":99,"changelists":[{"description":"My CL","files":["file.cpp"]}]})");
	WriteTempFile(Json);

	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(GetTempFilePath());

	CHECK_EQUALS(TEXT("Version too high returns empty map"), Result.Num(), 0);

	DeleteTempFile();
}

GROUP_TEST_CASE("CrossChangelistValidatorTest", "SubmitTool::Logic::Validators::FCrossChangelistValidator::LoadUncontrolledCLs::InvalidJson", "[SubmitTool][Logic][Validators][FCrossChangelistValidator]")
{
	WriteTempFile(TEXT("this is not valid json {{{"));

	FCrossChangelistValidatorTestHelper Helper;
	TMap<FString, TArray<FString>> Result = Helper.TestLoadUncontrolledCLs(GetTempFilePath());

	CHECK_EQUALS(TEXT("Invalid JSON returns empty map"), Result.Num(), 0);

	DeleteTempFile();
}

#endif
