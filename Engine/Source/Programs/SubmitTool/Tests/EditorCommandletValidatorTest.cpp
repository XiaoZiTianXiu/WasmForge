// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logic/Validators/EditorCommandletValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FEditorCommandletValidatorTestHelper : public FEditorCommandletValidator
{
public:
	FEditorCommandletValidatorTestHelper()
		: FEditorCommandletValidator(
			FName(TEXT("TestEditorCommandlet")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	void TestExtractArgumentValues(FString& InArguments, const FString& InKey, TSet<FString>& InOutValues, const TCHAR InDelimiter = TCHAR(',')) const
	{
		ExtractArgumentValues(InArguments, InKey, InOutValues, InDelimiter);
	}
};


GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::KeyNotPresent", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-SomeArg -OtherArg");
	TSet<FString> Values;
	Helper.TestExtractArgumentValues(Args, TEXT("-DisablePlugins="), Values);
	CHECK_EQUALS(TEXT("Arguments string is unchanged"), Args, FString(TEXT("-SomeArg -OtherArg")));
	CHECK_EQUALS(TEXT("No values extracted"), Values.Num(), 0);
}

GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::SingleValueAtEnd", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-DisablePlugins=PluginA");
	TSet<FString> Values;
	Helper.TestExtractArgumentValues(Args, TEXT("-DisablePlugins="), Values);
	CHECK_EQUALS(TEXT("Arguments string is cleared"), Args, FString(TEXT("")));
	CHECK_EQUALS(TEXT("One value extracted"), Values.Num(), 1);
	CHECK_EQUALS(TEXT("Extracted value is correct"), Values.Contains(TEXT("PluginA")), true);
}

GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::MultipleValuesAtEnd", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-DisablePlugins=A,B,C");
	TSet<FString> Values;
	Helper.TestExtractArgumentValues(Args, TEXT("-DisablePlugins="), Values);
	CHECK_EQUALS(TEXT("Arguments string is cleared"), Args, FString(TEXT("")));
	CHECK_EQUALS(TEXT("Three values extracted"), Values.Num(), 3);
	CHECK_EQUALS(TEXT("Value A present"), Values.Contains(TEXT("A")), true);
	CHECK_EQUALS(TEXT("Value B present"), Values.Contains(TEXT("B")), true);
	CHECK_EQUALS(TEXT("Value C present"), Values.Contains(TEXT("C")), true);
}

GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::KeyInMiddleOfArguments", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-Args -DisablePlugins=A,B,C -OtherArg");
	TSet<FString> Values;
	Helper.TestExtractArgumentValues(Args, TEXT("-DisablePlugins="), Values);
	CHECK_EQUALS(TEXT("Key and values removed from arguments"), Args, FString(TEXT("-Args -OtherArg")));
	CHECK_EQUALS(TEXT("Three values extracted"), Values.Num(), 3);
	CHECK_EQUALS(TEXT("Value A present"), Values.Contains(TEXT("A")), true);
	CHECK_EQUALS(TEXT("Value B present"), Values.Contains(TEXT("B")), true);
	CHECK_EQUALS(TEXT("Value C present"), Values.Contains(TEXT("C")), true);
}

GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::CustomDelimiter", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-EnablePlugins=X|Y|Z");
	TSet<FString> Values;
	Helper.TestExtractArgumentValues(Args, TEXT("-EnablePlugins="), Values, TEXT('|'));
	CHECK_EQUALS(TEXT("Arguments string is cleared"), Args, FString(TEXT("")));
	CHECK_EQUALS(TEXT("Three values extracted with custom delimiter"), Values.Num(), 3);
	CHECK_EQUALS(TEXT("Value X present"), Values.Contains(TEXT("X")), true);
	CHECK_EQUALS(TEXT("Value Y present"), Values.Contains(TEXT("Y")), true);
	CHECK_EQUALS(TEXT("Value Z present"), Values.Contains(TEXT("Z")), true);
}

GROUP_TEST_CASE("EditorCommandletValidatorTest", "SubmitTool::Logic::Validators::FEditorCommandletValidator::ExtractArgumentValues::MergesWithExistingValues", "[SubmitTool][Logic][Validators][FEditorCommandletValidator]")
{
	FEditorCommandletValidatorTestHelper Helper;
	FString Args = TEXT("-DisablePlugins=NewPlugin");
	TSet<FString> Values;
	Values.Add(TEXT("ExistingPlugin"));
	Helper.TestExtractArgumentValues(Args, TEXT("-DisablePlugins="), Values);
	CHECK_EQUALS(TEXT("Both old and new values present"), Values.Num(), 2);
	CHECK_EQUALS(TEXT("Existing value retained"), Values.Contains(TEXT("ExistingPlugin")), true);
	CHECK_EQUALS(TEXT("New value added"), Values.Contains(TEXT("NewPlugin")), true);
}

#endif
