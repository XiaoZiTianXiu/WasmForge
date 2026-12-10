// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/ReplayResult.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ReplayResult)

#define CASE_EREPLAYRESULT_TO_TEXT_RET(txt) case txt: ReturnVal = TEXT(#txt); break;

const TCHAR* LexToString(EReplayResult Result)
{
	const TCHAR* ReturnVal = TEXT("::Invalid");

	switch (Result)
	{
		FOREACH_ENUM_EREPLAYRESULT(CASE_EREPLAYRESULT_TO_TEXT_RET)
	}

	while (*ReturnVal != ':')
	{
		ReturnVal++;
	}

	ReturnVal += 2;

	return ReturnVal;
}

#undef CASE_EREPLAYRESULT_TO_TEXT_RET
