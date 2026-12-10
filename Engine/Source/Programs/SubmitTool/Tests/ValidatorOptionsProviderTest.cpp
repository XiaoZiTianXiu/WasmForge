// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logging/LogScopedVerbosityOverride.h"
#include "Logging/LogVerbosity.h"

#include "Logic/Validators/ValidatorOptionsProvider.h"
#include "Logging/SubmitToolLog.h"

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::DefaultConstruction", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	CHECK_EQUALS(TEXT("GetValidatorOptions empty by default"), Provider.GetValidatorOptions().Num(), 0);
	CHECK_EQUALS(TEXT("GetSelectedOptions empty by default"), Provider.GetSelectedOptions().Num(), 0);
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::InitializeValidatorOptions::StandardType", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("key1"), TEXT("value1")}, {TEXT("key2"), TEXT("value2")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), Options, TEXT("key1"), EValidatorOptionType::Standard);

	CHECK_EQUALS(TEXT("One option group registered"), Provider.GetValidatorOptions().Num(), 1);
	CHECK_EQUALS(TEXT("Option group has two entries"), Provider.GetValidatorOptions()[TEXT("OptionName")].Num(), 2);
	CHECK_EQUALS(TEXT("Option type is Standard"), Provider.GetOptionType(TEXT("OptionName")), EValidatorOptionType::Standard);
	CHECK_EQUALS(TEXT("Initial selected key"), Provider.GetSelectedOptionKey(TEXT("OptionName")), TEXT("key1"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::InitializeValidatorOptions::FilePathType", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("path1"), TEXT("/usr/bin/tool")}};
	Provider.InitializeValidatorOptions(TEXT("ExecutablePath"), Options, TEXT("path1"), EValidatorOptionType::FilePath);

	CHECK_EQUALS(TEXT("Option type is FilePath"), Provider.GetOptionType(TEXT("ExecutablePath")), EValidatorOptionType::FilePath);
	CHECK_EQUALS(TEXT("Selected key is path1"), Provider.GetSelectedOptionKey(TEXT("ExecutablePath")), TEXT("path1"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::InitializeValidatorOptions::MultipleOptionGroups", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> OptionsA = {{TEXT("opt1"), TEXT("val1")}};
	TMap<FString, FString> OptionsB = {{TEXT("optA"), TEXT("valA")}, {TEXT("optB"), TEXT("valB")}};
	Provider.InitializeValidatorOptions(TEXT("GroupA"), OptionsA, TEXT("opt1"), EValidatorOptionType::Standard);
	Provider.InitializeValidatorOptions(TEXT("GroupB"), OptionsB, TEXT("optA"), EValidatorOptionType::FilePath);

	CHECK_EQUALS(TEXT("Two option groups registered"), Provider.GetValidatorOptions().Num(), 2);
	CHECK_EQUALS(TEXT("GroupA type is Standard"), Provider.GetOptionType(TEXT("GroupA")), EValidatorOptionType::Standard);
	CHECK_EQUALS(TEXT("GroupB type is FilePath"), Provider.GetOptionType(TEXT("GroupB")), EValidatorOptionType::FilePath);
	CHECK_EQUALS(TEXT("GroupA selected key"), Provider.GetSelectedOptionKey(TEXT("GroupA")), TEXT("opt1"));
	CHECK_EQUALS(TEXT("GroupB selected key"), Provider.GetSelectedOptionKey(TEXT("GroupB")), TEXT("optA"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::InitializeValidatorOptions::OverwritesExistingOption", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> OriginalOptions = {{TEXT("key1"), TEXT("value1")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), OriginalOptions, TEXT("key1"), EValidatorOptionType::Standard);

	TMap<FString, FString> NewOptions = {{TEXT("newKey"), TEXT("newValue")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), NewOptions, TEXT("newKey"), EValidatorOptionType::FilePath);

	CHECK_EQUALS(TEXT("Still one option group"), Provider.GetValidatorOptions().Num(), 1);
	CHECK_EQUALS(TEXT("Option replaced with new entry"), Provider.GetValidatorOptions()[TEXT("OptionName")].Num(), 1);
	CHECK_EQUALS(TEXT("Type updated to FilePath"), Provider.GetOptionType(TEXT("OptionName")), EValidatorOptionType::FilePath);
	CHECK_EQUALS(TEXT("Selected key updated"), Provider.GetSelectedOptionKey(TEXT("OptionName")), TEXT("newKey"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetSelectedOptionKey::NonExistingOption", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	CHECK_EQUALS(TEXT("Returns empty string for unknown option"), Provider.GetSelectedOptionKey(TEXT("NonExistentOption")), TEXT(""));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetSelectedOptionKey::ExistsInOptionsButNotSelected", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogSubmitTool, ELogVerbosity::NoLogging);

	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("key1"), TEXT("value1")}};
	Provider.InitializeValidatorOptions(TEXT("OptionA"), Options, TEXT("key1"), EValidatorOptionType::Standard);

	CHECK_EQUALS(TEXT("Returns empty for option not in SelectedOptions"), Provider.GetSelectedOptionKey(TEXT("OptionB")), TEXT(""));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetSelectedOptionValue::ValidSelection", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("key1"), TEXT("value1")}, {TEXT("key2"), TEXT("value2")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), Options, TEXT("key2"), EValidatorOptionType::Standard);

	CHECK_EQUALS(TEXT("Returns value for selected key"), Provider.GetSelectedOptionValue(TEXT("OptionName")), TEXT("value2"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetSelectedOptionValue::NonExistingOptionName", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	CHECK_EQUALS(TEXT("Returns empty for unknown option name"), Provider.GetSelectedOptionValue(TEXT("NonExistentOption")), TEXT(""));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetSelectedOptionValue::EmptyWhenSelectedKeyNotInOptions", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("key2"), TEXT("value2")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), Options, TEXT("key1"), EValidatorOptionType::Standard);

	CHECK_EQUALS(TEXT("Returns empty when selected key is absent from options"), Provider.GetSelectedOptionValue(TEXT("OptionName")), TEXT(""));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetOptionType::NonExistingOption", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	CHECK_EQUALS(TEXT("Returns Invalid for unknown option"), Provider.GetOptionType(TEXT("NonExistentOption")), EValidatorOptionType::Invalid);
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::SetSelectedOption::NonExistingOptionName", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	Provider.SetSelectedOption(TEXT("NonExistentOption"), TEXT("someValue"));

	CHECK_EQUALS(TEXT("Options unchanged after no-op"), Provider.GetValidatorOptions().Num(), 0);
	CHECK_EQUALS(TEXT("SelectedOptions unchanged after no-op"), Provider.GetSelectedOptions().Num(), 0);
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::SetSelectedOption::NonExistingOptionValue", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	TMap<FString, FString> Options = {{TEXT("key1"), TEXT("value1")}};
	Provider.InitializeValidatorOptions(TEXT("OptionName"), Options, TEXT("key1"), EValidatorOptionType::Standard);

	Provider.SetSelectedOption(TEXT("OptionName"), TEXT("nonExistentValue"));

	CHECK_EQUALS(TEXT("Selected key unchanged after invalid value"), Provider.GetSelectedOptionKey(TEXT("OptionName")), TEXT("key1"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetUserPrefsKey::Format", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("MyValidator")));

	CHECK_EQUALS(TEXT("UserPrefs key has expected format"), Provider.GetUserPrefsKey(TEXT("MyOption")), TEXT("Validator_MyValidator_MyOption"));
}

GROUP_TEST_CASE("ValidatorOptionsProviderTest", "SubmitTool::Logic::Validators::FValidatorOptionsProvider::GetUserPrefsKey::EmptyOptionName", "[SubmitTool][Logic][Validators][FValidatorOptionsProvider]")
{
	FValidatorOptionsProvider Provider(FName(TEXT("TestValidator")));

	CHECK_EQUALS(TEXT("UserPrefs key with empty option name"), Provider.GetUserPrefsKey(TEXT("")), TEXT("Validator_TestValidator_"));
}

#endif
