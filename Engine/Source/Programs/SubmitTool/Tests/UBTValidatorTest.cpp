// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logic/Validators/UBTValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FUBTValidatorTestHelper : public FUBTValidator
{
public:
	FUBTValidatorTestHelper()
		: FUBTValidator(
			FName(TEXT("TestUBT")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	TArray<FString> TestFilterFiles(const TArray<FString>& InFiles, const FString& InDirectory, const TArray<FString>& InExcludedDirectories)
	{
		return FilterFiles(InFiles, InDirectory, InExcludedDirectories);
	}
};


GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::EmptyInput", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Result = Helper.TestFilterFiles({}, TEXT("/d/root/Engine"), {});
	CHECK_EQUALS(TEXT("Empty input produces empty output"), Result.Num(), 0);
}

GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::FileUnderDirectory", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Files = { TEXT("/d/root/Engine/Source/Runtime/alpha.cpp") };
	TArray<FString> Result = Helper.TestFilterFiles(Files, TEXT("/d/root/Engine"), {});
	CHECK_EQUALS(TEXT("File under directory is included"), Result.Num(), 1);
}

GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::FileNotUnderDirectory", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Files = { TEXT("/d/other/Source/beta.cpp") };
	TArray<FString> Result = Helper.TestFilterFiles(Files, TEXT("/d/root/Engine"), {});
	CHECK_EQUALS(TEXT("File not under directory is excluded"), Result.Num(), 0);
}

GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::FileUnderExcludedDirectory", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Files = { TEXT("/d/root/Engine/Plugins/Game/alpha.cpp") };
	TArray<FString> Excluded = { TEXT("/d/root/Engine/Plugins") };
	TArray<FString> Result = Helper.TestFilterFiles(Files, TEXT("/d/root/Engine"), Excluded);
	CHECK_EQUALS(TEXT("File under excluded directory is excluded"), Result.Num(), 0);
}

GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::MixedFiles", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Files = {
		TEXT("/d/root/Engine/Source/alpha.cpp"),
		TEXT("/d/other/beta.cpp"),
		TEXT("/d/root/Engine/Source/baz.cpp"),
	};
	TArray<FString> Result = Helper.TestFilterFiles(Files, TEXT("/d/root/Engine"), {});
	CHECK_EQUALS(TEXT("Only files under directory are included"), Result.Num(), 2);
}

GROUP_TEST_CASE("UBTValidatorTest", "SubmitTool::Logic::Validators::FUBTValidator::FilterFiles::ExcludedDirectoryTakesPrecedence", "[SubmitTool][Logic][Validators][FUBTValidator]")
{
	FUBTValidatorTestHelper Helper;
	TArray<FString> Files = {
		TEXT("/d/root/Engine/Source/Runtime/alpha.cpp"),
		TEXT("/d/root/Engine/Plugins/beta.cpp"),
	};
	TArray<FString> Excluded = { TEXT("/d/root/Engine/Plugins") };
	TArray<FString> Result = Helper.TestFilterFiles(Files, TEXT("/d/root/Engine"), Excluded);
	CHECK_EQUALS(TEXT("Excluded directory takes precedence over parent directory match"), Result.Num(), 1);
}

#endif
