// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "SourceControlHelpers.h"
#include "TestChangelistValidator.h"
#include "Tests/FakeSourceControlProvider.h"
#include "UObject/StrongObjectPtr.h"

// These tests go through the real UEditorValidatorSubsystem, which registers the changelist validation
// delegate that USourceControlHelpers::ValidateChangelist and SubmitChangelist use.
BEGIN_DEFINE_SPEC(FSourceControlValidatorRegistrationSpec, "Editor.SourceControl.Helpers.ValidatorRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Validation waits for the asset registry to finish scanning, so these tests expect it to be idle.
	bool IsAssetRegistryIdle()
	{
		const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (AssetRegistry && AssetRegistry->IsLoadingAssets())
		{
			AddWarning(TEXT("Skipped: the asset registry is still scanning, which validation waits for"));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FSourceControlValidatorRegistrationSpec)

void FSourceControlValidatorRegistrationSpec::Define()
{
	using namespace UE::SourceControl::Testing;

	Describe(TEXT("ValidateChangelist"), [this]()
	{
		It(TEXT("Reports Invalid with the validator's error when validation fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			FScopedTestChangelistValidatorMode FailMode(ETestChangelistValidatorMode::Fail);
			AddExpectedError(UTestChangelistValidator::FailureText().ToString(), EAutomationExpectedErrorFlags::Contains, 0);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Verdict is Invalid"), Result->Value.Verdict == EDataValidationResult::Invalid);
			const FString ExpectedError = UTestChangelistValidator::FailureText().ToString();
			TestTrue(TEXT("Errors include the validator's message"),
				Result->Value.Errors.ContainsByPredicate([&ExpectedError](const FString& Error)
				{
					return Error.Contains(ExpectedError);
				}));
		});

		It(TEXT("Reports Valid with no errors when validation passes"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			FScopedTestChangelistValidatorMode PassMode(ETestChangelistValidatorMode::Pass);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Verdict is Valid"), Result->Value.Verdict == EDataValidationResult::Valid);
			TestEqual(TEXT("No errors"), Result->Value.Errors.Num(), 0);
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
