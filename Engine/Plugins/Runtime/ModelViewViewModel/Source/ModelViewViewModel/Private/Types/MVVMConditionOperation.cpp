// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/MVVMConditionOperation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MVVMConditionOperation)

#ifndef CASE_ENUM_TO_TEXT
#define CASE_ENUM_TO_TEXT(txt) case txt: return TEXT(#txt);
#endif

const TCHAR* LexToString(EMVVMConditionOperation Enum)
{
	switch (Enum)
	{
		FOREACH_ENUM_EMVVMCONDITIONOPERATION(CASE_ENUM_TO_TEXT)
	}
	return TEXT("<Unknown EMVVMConditionOperation>");
}

