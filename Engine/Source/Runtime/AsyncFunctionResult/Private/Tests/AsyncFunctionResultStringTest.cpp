// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "Tests/AsyncFunctionResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

UE_ASYNC_FUNCTION_RESULT_WITH_VALUE_SPEC(
	String, UAsyncFunctionResultString, FString,
	[]() -> FString { return TEXT("Done"); },
	[](const FString& ExpectedValue) -> TSharedPtr<FJsonValue> {
		return MakeShared<FJsonValueString>(ExpectedValue);
	})

#endif  // WITH_DEV_AUTOMATION_TESTS
