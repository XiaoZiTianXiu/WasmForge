// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "AsyncFunctionResult/AsyncFunctionResultJson.h"
#include "Tests/AsyncFunctionResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

class FAsyncFunctionResultJsonSpec :
	public FAsyncFunctionResultBaseSpec
{
public:
	using BaseSpec::BaseSpec;

	AUTORTFM_DISABLE
	virtual void Define() override
	{
		SetupCreateResult<UAsyncFunctionResultJsonTestStub>();
		SetResultValue = [this]()
			{
				return CastChecked<UAsyncFunctionResultJsonTestStub>(Result)->SetValue(
					MakeShared<FJsonValueString>(TEXT("hello")));
			};
		ExpectedJsonValue = MakeShared<FJsonValueString>(TEXT("hello"));
		BaseSpec::Define();
	}

	virtual FString GetBeautifiedTestName() const override
	{
		return TEXT("System.AsyncFunctionResult.AsyncFunctionResult.Json");
	}
};

namespace
{
	FAsyncFunctionResultJsonSpec FAsyncFunctionResultJsonSpecInstance(
		TEXT("FAsyncFunctionResultJsonSpec"));
}

#endif  // WITH_DEV_AUTOMATION_TESTS
