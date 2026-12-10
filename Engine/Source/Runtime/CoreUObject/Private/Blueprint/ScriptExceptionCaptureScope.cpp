// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScriptExceptionCaptureScope.h"

#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ScriptExceptionCaptureScope)

void UScriptExceptionCaptureScope::CallFunction(TFunction<void()>&& Func)
{
	FunctionToCall = MoveTemp(Func);

	UFunction* CallFunctionInternalObject =
		FindFunctionChecked(FName(TEXT("CallFunctionInternal")));
	ProcessEvent(CallFunctionInternalObject, nullptr);

	FunctionToCall.Reset();
}

void UScriptExceptionCaptureScope::CallFunctionInternal()
{
	if (FunctionToCall.IsSet())
	{
		FunctionToCall();
	}
}
