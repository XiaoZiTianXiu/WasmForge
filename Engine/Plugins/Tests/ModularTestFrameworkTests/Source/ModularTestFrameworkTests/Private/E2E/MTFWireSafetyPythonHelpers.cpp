// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFWireSafetyPythonHelpers.h"

#include "E2E/MTFWireSafety.h"
#include "ModularTestLog.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFWireSafetyPythonHelpers)

bool UMTFWireSafetyPythonHelpers::ValidateClassFunctionWireSafety(UClass* Class, FName FunctionName)
{
	if (Class == nullptr)
	{
		UE_LOGF(LogModularTest, Error, "ValidateClassFunctionWireSafety: Class is null");
		return false;
	}

	UFunction* Function = Class->FindFunctionByName(FunctionName);
	if (Function == nullptr)
	{
		UE_LOGF(LogModularTest, Error, "ValidateClassFunctionWireSafety: Function '%ls' not found on '%ls'", *FunctionName.ToString(), *Class->GetPathName());
		return false;
	}

	FString Error;
	if (!UE::MTF::ValidateUFunctionWireSafety(Function, Error))
	{
		UE_LOGF(LogModularTest, Error, "ValidateClassFunctionWireSafety: %ls", *Error);
		return false;
	}

	return true;
}
