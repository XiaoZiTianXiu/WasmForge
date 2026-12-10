// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Tests/AsyncFunctionResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AsyncFunctionResult::Tests
{
	FString JsonToString(const TSharedRef<FJsonObject>& JsonObject);
}

class FAsyncFunctionResultVoidSpec :
	public FAsyncFunctionResultBaseSpec
{
public:
	using BaseSpec::BaseSpec;

	AUTORTFM_DISABLE
	virtual void Define() override
	{
		SetupCreateResult<UAsyncFunctionResultVoid>();
		SetResultValue = [this]()
			{
				return CastChecked<UAsyncFunctionResultVoid>(Result)->SetCompleted();
			};
		ExpectedJsonValue = MakeShared<FJsonValueNull>();
		BaseSpec::Define();

		It(TEXT("Should have a null JSON schema for the value"), [this]()
		{
			TestEqual(
				TEXT("JSON schema"),
				UE::AsyncFunctionResult::Tests::JsonToString(
					UAsyncFunctionResult::GetValueJsonSchema(UAsyncFunctionResultVoid::StaticClass())),
				TEXT(R"json({"description":"Always null","type":"null"})json"));
		});
	}

	virtual FString GetBeautifiedTestName() const override
	{
		return TEXT("System.AsyncFunctionResult.AsyncFunctionResult.Void");
	}
};

namespace
{
	FAsyncFunctionResultVoidSpec
		FAsyncFunctionResultVoidSpecInstance(
			TEXT("FAsyncFunctionResultVoidSpec"));
}

#endif  // WITH_DEV_AUTOMATION_TESTS
