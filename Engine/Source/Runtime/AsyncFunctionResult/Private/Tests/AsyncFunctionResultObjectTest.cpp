// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultObject.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

// Not built on UE_ASYNC_FUNCTION_RESULT_WITH_VALUE_SPEC: that macro makes its expected value with a
// second factory call, which for an object is a different instance from the one the result holds.
BEGIN_DEFINE_SPEC(
	FAsyncFunctionResultObjectSpec,
	"System.AsyncFunctionResult.AsyncFunctionResult.Object",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FAsyncFunctionResultObjectSpec)

void FAsyncFunctionResultObjectSpec::Define()
{
	It(TEXT("completes with the object it is given."), [this]()
		{
			TStrongObjectPtr<UAsyncFunctionResultObject> Result(NewObject<UAsyncFunctionResultObject>());
			UObject* Expected = GetTransientPackage();

			TestTrue(TEXT("SetValue"), Result->SetValue(Expected));
			TestTrue(TEXT("IsComplete"), Result->bIsComplete);
			TestTrue(TEXT("NoError"), Result->Error.IsEmpty());
			TestTrue(TEXT("Value"), Result->Value == Expected);
			TestTrue(TEXT("JsonNamesTheObject"),
				Result->GetValueAsJsonString().Contains(Expected->GetPathName()));
		});

	It(TEXT("completes with null."), [this]()
		{
			TStrongObjectPtr<UAsyncFunctionResultObject> Result(NewObject<UAsyncFunctionResultObject>());

			TestTrue(TEXT("SetValue"), Result->SetValue(nullptr));
			TestTrue(TEXT("IsComplete"), Result->bIsComplete);
			TestTrue(TEXT("NoError"), Result->Error.IsEmpty());
			TestTrue(TEXT("Value"), Result->Value == nullptr);
		});

	It(TEXT("keeps the value of its first completion."), [this]()
		{
			TStrongObjectPtr<UAsyncFunctionResultObject> Result(NewObject<UAsyncFunctionResultObject>());
			UObject* First = GetTransientPackage();
			AddExpectedError(TEXT("more than once"), EAutomationExpectedErrorFlags::Contains, 1);

			TestTrue(TEXT("FirstSetValue"), Result->SetValue(First));
			TestFalse(TEXT("SecondSetValue"), Result->SetValue(Result.Get()));
			TestTrue(TEXT("Value"), Result->Value == First);
		});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
