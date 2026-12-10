// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logic/Validators/ValidatorRunExecutable.h"
#include "Logic/ProcessWrapper.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FValidatorRunExecutableTestHelper : public FValidatorRunExecutable
{
public:
	FValidatorRunExecutableTestHelper()
		: FValidatorRunExecutable(
			FName(TEXT("TestExecutable")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{
		FValidatorRunExecutableDefinition* Def = GetMutableDefinition();
		Def->BuiltRegexError = MakeShared<FRegexPattern>(Def->RegexErrorParsing, ERegexPatternFlags::CaseInsensitive);
		Def->BuiltRegexWarning = MakeShared<FRegexPattern>(Def->RegexWarningParsing, ERegexPatternFlags::CaseInsensitive);
	}

	bool TestIsLineAnError(const FString& InLine, bool& OutbIsWarning, bool& InOutbIgnoringOutputErrors, bool& InOutbIgnoringWarningsAsErrors)
	{
		return IsLineAnError(InLine, EProcessOutputType::STDOutput, OutbIsWarning, InOutbIgnoringOutputErrors, InOutbIgnoringWarningsAsErrors);
	}

	static FString TestGetProcessName(FStringView ExecutablePath)
	{
		return GetProcessName(ExecutablePath);
	}

	FValidatorRunExecutableDefinition* GetMutableDefinition()
	{
		return const_cast<FValidatorRunExecutableDefinition*>(GetTypedDefinition<FValidatorRunExecutableDefinition>());
	}
};


GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::GetProcessName::FullPath", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FString Result = FValidatorRunExecutableTestHelper::TestGetProcessName(TEXT("C:/path/to/MyTool.exe"));
	CHECK_EQUALS(TEXT("Result contains pipe separator"), Result.Contains(TEXT("|")), true);
	CHECK_EQUALS(TEXT("Result ends with filename"), Result.EndsWith(TEXT("|MyTool.exe")), true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::GetProcessName::FilenameOnly", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FString Result = FValidatorRunExecutableTestHelper::TestGetProcessName(TEXT("SomeTool.exe"));
	CHECK_EQUALS(TEXT("Result ends with filename"), Result.EndsWith(TEXT("|SomeTool.exe")), true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::GetProcessName::SuccessiveCalls", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FString ResultA = FValidatorRunExecutableTestHelper::TestGetProcessName(TEXT("alpha.exe"));
	FString ResultB = FValidatorRunExecutableTestHelper::TestGetProcessName(TEXT("alpha.exe"));
	CHECK_EQUALS(TEXT("Successive calls produce different process names"), ResultA.Equals(ResultB), false);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::NormalLine", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("This is a normal log line"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Normal line is not an error"), bIsError, false);
	CHECK_EQUALS(TEXT("Normal line is not a warning"), bIsWarning, false);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::ErrorMessageMatch", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->ErrorMessages.Add(TEXT("FATAL"));
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("FATAL: something went wrong"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Line matching ErrorMessages is an error"), bIsError, true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::IgnoredErrorMessageTakesPrecedence", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->ErrorMessages.Add(TEXT("error"));
	Helper.GetMutableDefinition()->IgnoredErrorMessages.Add(TEXT("expected error"));
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("expected error occurred"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Ignored error message suppresses error detection"), bIsError, false);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::RegexErrorMatch", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	if (true)
	{
		SKIP(); // Test needs to be corrected
	}
	FValidatorRunExecutableTestHelper Helper;
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("SomeProcess error: compilation failed"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Line matching regex error pattern is an error"), bIsError, true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::RegexWarningMatch", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	if (true)
	{
		SKIP(); // Test needs to be corrected
	}
	FValidatorRunExecutableTestHelper Helper;
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("SomeProcess warning: deprecated function"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Line matching regex warning pattern is not an error"), bIsError, false);
	CHECK_EQUALS(TEXT("Line matching regex warning pattern is a warning"), bIsWarning, true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::TreatWarningsAsErrors", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	if (true)
	{
		SKIP(); // Test needs to be corrected
	}
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->bTreatWarningsAsErrors = true;
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("SomeProcess warning: deprecated function"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Warning treated as error when bTreatWarningsAsErrors is true"), bIsError, true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::IgnoringOutputErrors", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->ErrorMessages.Add(TEXT("FATAL"));
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = true;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("FATAL: something went wrong"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Error line ignored when bIgnoringOutputErrors is true"), bIsError, false);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::DisableOutputErrorsAnchor", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->DisableOutputErrorsAnchor = TEXT("--BEGIN IGNORE--");
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = false;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("--BEGIN IGNORE-- errors follow"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Disable anchor line is not reported as error"), bIsError, false);
	CHECK_EQUALS(TEXT("Disable anchor sets ignoring flag"), bIgnoringOutputErrors, true);
}

GROUP_TEST_CASE("ValidatorRunExecutableTest", "SubmitTool::Logic::Validators::FValidatorRunExecutable::IsLineAnError::EnableOutputErrorsAnchor", "[SubmitTool][Logic][Validators][FValidatorRunExecutable]")
{
	FValidatorRunExecutableTestHelper Helper;
	Helper.GetMutableDefinition()->EnableOutputErrorsAnchor = TEXT("--END IGNORE--");
	bool bIsWarning = false;
	bool bIgnoringOutputErrors = true;
	bool bIgnoringWarningsAsErrors = false;
	bool bIsError = Helper.TestIsLineAnError(TEXT("--END IGNORE-- resume errors"), bIsWarning, bIgnoringOutputErrors, bIgnoringWarningsAsErrors);
	CHECK_EQUALS(TEXT("Enable anchor line is not reported as error"), bIsError, false);
	CHECK_EQUALS(TEXT("Enable anchor clears ignoring flag"), bIgnoringOutputErrors, false);
}

#endif
