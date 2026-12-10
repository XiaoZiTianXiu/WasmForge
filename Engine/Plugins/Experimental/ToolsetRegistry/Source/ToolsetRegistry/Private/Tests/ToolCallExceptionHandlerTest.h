// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogVerbosity.h"
#include "Misc/CoreMisc.h"
#include "UObject/Stack.h"

#include "ToolsetRegistry/RaiseScriptError.h"

#include "ToolCallExceptionHandlerTest.generated.h"


UCLASS(BlueprintType)
class UToolCallExceptionHandlerTestObject : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="ToolCallExceptionHandlerTest")
	void TestSpecObjectParam(UToolCallExceptionHandlerTestObject* TestObject) {}

	UFUNCTION(BlueprintCallable, Category="ToolCallExceptionHandlerTest")
	void TestMultipleRefs(
		UToolCallExceptionHandlerTestObject* FirstObject,
		UToolCallExceptionHandlerTestObject* SecondObject) {}

	UFUNCTION(BlueprintCallable, Category="ToolCallExceptionHandlerTest")
	void TestEmptyError()
	{
		// Raise an explicitly empty error
		UE::ToolsetRegistry::RaiseScriptError(FString());
	}

	// Reports straight to the handler with no script stack, the way native code without a script frame does.
	UFUNCTION(BlueprintCallable, Category="ToolCallExceptionHandlerTest")
	void TestScriptHandlerError()
	{
		FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, TEXT("a script handler error"), TEXT(""));
	}

	UFUNCTION(BlueprintCallable, Category="ToolCallExceptionHandlerTest")
	void TestScriptMessageWarning()
	{
		FFrame::KismetExecutionMessage(TEXT("a script message warning"), ELogVerbosity::Warning);
	}
};
