// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultJson.h"

#include "AsyncFunctionResultTest.generated.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(
	FAsyncFunctionResultBaseSpec,
	"System.AsyncFunctionResult.AsyncFunctionResult.Base",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	using BaseSpec = FAsyncFunctionResultBaseSpec;

	// Called by test cases to set the result's value.
	// This *must* be set to execute the tests.
	TFunction<bool()> SetResultValue;
	// Queried by test cases to check the result's value.
	// This *must* be set to execute the tests.
	TSharedPtr<FJsonValue> ExpectedJsonValue;
	// Called by before each test case to create the result.
	TFunction<TObjectPtr<UAsyncFunctionResult>()> CreateResult;
	// Result operated on in each test.
	TObjectPtr<UAsyncFunctionResult> Result;

	// Set the CreateResult function to create an AsyncResultT instance.
	template<typename AsyncResultT>
	void SetupCreateResult()
	{
		CreateResult = [this]()
			{
				return TObjectPtr<UAsyncFunctionResult>(NewObject<AsyncResultT>());
			};
	}

	// Setup SetResultValue, ExpectedJsonValue and CreateResult.
	template<typename AsyncResultT, typename ValueT>
	void Setup(
		TFunction<TSharedPtr<FJsonValue>(const ValueT&)>& CreateExpectedJsonValue,
		TFunction<ValueT()>& InCreateExpectedValue)
	{
		SetupCreateResult<AsyncResultT>();

		SetResultValue =
			[this, CreateExpectedValue = InCreateExpectedValue]()
			{
				return CastChecked<AsyncResultT>(Result)->SetValue(CreateExpectedValue());
			};

		ExpectedJsonValue = CreateExpectedJsonValue(InCreateExpectedValue());
	}

	// NOTE: This intentionally doesn't use END_DEFINE_SPEC() as we want to avoid instantiating
	// this class.
};

// Create a test case for a async result with a value type that can be initialized on construction
// from a constant.
//
// @param AsyncResultValueShortName is the short name of the test case, this is typically the type
//   under test.
// @param AsyncResultType is the type of the UAsyncFunctionResult subclass being tested.
// @param ValueType is type the value of the value that is set to complete the result.
// @param ExpectedValueFactory is a callable that should create the expected value.
// @param ExpectedJsonValueFactory is a callable that takes a reference to the expected value
//   and return TSharedPtr<FJsonValue> to verify the result's value is correctly converted to the
//   expected JSON value.
#define UE_ASYNC_FUNCTION_RESULT_WITH_VALUE_SPEC(                                                 \
		AsyncResultValueShortName, AsyncResultType, ValueType, ExpectedValueFactory,               \
		ExpectedJsonValueFactory)                                                                  \
	class FAsyncFunctionResult##AsyncResultValueShortName##Spec :                                  \
		public FAsyncFunctionResultBaseSpec                                                        \
	{                                                                                              \
	public:                                                                                        \
		using BaseSpec::BaseSpec;                                                                  \
	                                                                                               \
		AUTORTFM_DISABLE                                                                           \
		virtual void Define() override                                                             \
		{                                                                                          \
			Setup<AsyncResultType, ValueType>(JsonValueFactory, ValueFactory);                     \
			BaseSpec::Define();                                                                    \
		}                                                                                          \
	                                                                                               \
		virtual FString GetBeautifiedTestName() const override                                     \
		{                                                                                          \
			return TEXT("System.AsyncFunctionResult.AsyncFunctionResult."                                  \
			            #AsyncResultValueShortName);                                               \
		}                                                                                          \
		                                                                                           \
		TFunction<ValueType()> ValueFactory = ExpectedValueFactory;                                \
		TFunction<TSharedPtr<FJsonValue>(const ValueType&)> JsonValueFactory =                     \
			ExpectedJsonValueFactory;                                                              \
	};                                                                                             \
	                                                                                               \
	namespace                                                                                      \
	{                                                                                              \
		FAsyncFunctionResult##AsyncResultValueShortName##Spec                                      \
		    FAsyncFunctionResult##AsyncResultValueShortName##SpecInstance(                         \
		        TEXT(UE_INLINE_STRINGIFY(                                                          \
		            FAsyncFunctionResultWith##AsyncResultValueShortName##Spec)));                  \
	}

#endif  // WITH_DEV_AUTOMATION_TESTS

// Concrete UAsyncFunctionResultJson subclass for tests. Pins a recognizable schema so spec
// assertions can verify it flows through GetValueJsonSchema.
UCLASS(BlueprintType, Hidden)
class UAsyncFunctionResultJsonTestStub : public UAsyncFunctionResultJson
{
	GENERATED_BODY()

public:
	virtual TSharedRef<FJsonObject> MakeJsonSchema() const override
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("string"));
		return Schema;
	}
};
