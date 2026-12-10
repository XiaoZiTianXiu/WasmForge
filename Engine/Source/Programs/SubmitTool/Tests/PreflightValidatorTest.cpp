// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logic/Validators/PreflightValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FPreflightValidatorTestHelper : public FPreflightValidator
{
	static FSubmitToolParameters TestParameters;

public:
	FPreflightValidatorTestHelper()
		: FPreflightValidator(
			FName(TEXT("TestPreflight")),
			TestParameters,
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	FString TestGetURLTextblock(const FString& InPFId) const
	{
		return GetURLTextblock(InPFId);
	}

	static void SetHordeServerAddress(const FString& InAddress)
	{
		TestParameters.HordeParameters.HordeServerAddress = InAddress;
	}
};

FSubmitToolParameters FPreflightValidatorTestHelper::TestParameters{};


GROUP_TEST_CASE("PreflightValidatorTest", "SubmitTool::Logic::Validators::FPreflightValidator::GetURLTextblock::EmptyServerAddress", "[SubmitTool][Logic][Validators][FPreflightValidator]")
{
	FPreflightValidatorTestHelper::SetHordeServerAddress(TEXT(""));
	FPreflightValidatorTestHelper Helper;
	FString Result = Helper.TestGetURLTextblock(TEXT("alphabeta"));
	CHECK_EQUALS(TEXT("Result contains href with job path"), Result.Contains(TEXT("href=\"job/alphabeta\"")), true);
	CHECK_EQUALS(TEXT("Result contains preflight ID as text"), Result.Contains(TEXT(">alphabeta</")), true);
}

GROUP_TEST_CASE("PreflightValidatorTest", "SubmitTool::Logic::Validators::FPreflightValidator::GetURLTextblock::WithServerAddress", "[SubmitTool][Logic][Validators][FPreflightValidator]")
{
	FPreflightValidatorTestHelper::SetHordeServerAddress(TEXT("https://horde.example.com/"));
	FPreflightValidatorTestHelper Helper;
	FString Result = Helper.TestGetURLTextblock(TEXT("alphabeta"));
	CHECK_EQUALS(TEXT("Result contains full server address in href"), Result.Contains(TEXT("href=\"https://horde.example.com/job/alphabeta\"")), true);
	CHECK_EQUALS(TEXT("Result contains preflight ID as text"), Result.Contains(TEXT(">alphabeta</")), true);
}

GROUP_TEST_CASE("PreflightValidatorTest", "SubmitTool::Logic::Validators::FPreflightValidator::GetURLTextblock::HyperLinkStyle", "[SubmitTool][Logic][Validators][FPreflightValidator]")
{
	FPreflightValidatorTestHelper::SetHordeServerAddress(TEXT(""));
	FPreflightValidatorTestHelper Helper;
	FString Result = Helper.TestGetURLTextblock(TEXT("alphabeta"));
	CHECK_EQUALS(TEXT("Result contains browser anchor id"), Result.Contains(TEXT("id=\"browser\"")), true);
	CHECK_EQUALS(TEXT("Result contains Hyperlink style"), Result.Contains(TEXT("style=\"Hyperlink\"")), true);
}

#endif
