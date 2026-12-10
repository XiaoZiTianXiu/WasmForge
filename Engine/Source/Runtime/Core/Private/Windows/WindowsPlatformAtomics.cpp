// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Windows/WindowsPlatformAtomics.h"
#include "Misc/AssertionMacros.h"
#include "Logging/LogMacros.h"
#include "Templates/UnrealTemplate.h"
#include "CoreGlobals.h"


void FWindowsPlatformAtomics::HandleAtomicsFailure(const TCHAR* InFormat, ...)
{
	TCHAR TempStr[1024];
	GET_TYPED_VARARGS(TCHAR, TempStr, UE_ARRAY_COUNT(TempStr), UE_ARRAY_COUNT(TempStr) - 1, InFormat, InFormat);
	UE_LOGF(LogWindows, Fatal, "%ls", TempStr);
}
