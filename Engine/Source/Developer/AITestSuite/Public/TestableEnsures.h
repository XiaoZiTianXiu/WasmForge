// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreGlobals.h"
#include "HAL/Platform.h"

AITESTSUITE_API DECLARE_LOG_CATEGORY_EXTERN(LogTestableEnsures, Log, All);

//-----------------------------------------------------------------------------
// support for testable ensure and check
//-----------------------------------------------------------------------------
namespace UE::AITestSuite
{
	AITESTSUITE_API extern int32 TestsInProgress;
}

#define AITEST_SCOPED_CHECK(PartialTextToExpect, NumOccurrences) \
	GetTestRunner().AddExpectedErrorPlain(PartialTextToExpect, EAutomationExpectedErrorFlags::Contains, NumOccurrences); \
	ON_SCOPE_EXIT \
	{ \
		--UE::AITestSuite::TestsInProgress; \
		FAutomationTestExecutionInfo ExecutionInfo; \
		GetTestRunner().GetExecutionInfo(ExecutionInfo); \
		if (ExecutionInfo.GetWarningTotal() + ExecutionInfo.GetErrorTotal() > 0) \
		{ \
			UE::AITestSuite::ConditionallyBreakOnTestFail(); \
		} \
	}; \
	++UE::AITestSuite::TestsInProgress

#define aiTestableEnsureMsgf(InExpression, InFormat, ... ) \
	(LIKELY(!!(InExpression)) || ([&]() \
		{ \
			if (UNLIKELY(UE::AITestSuite::TestsInProgress > 0)) \
			{ \
				UE_LOG(LogTestableEnsures, Warning, InFormat, ##__VA_ARGS__); \
			} \
			else \
			{ \
				ensureMsgf(InExpression, InFormat, ##__VA_ARGS__); \
			} \
		return false; \
		} ()))

#define aiTestableCheckf(InExpression, InFormat, ... ) \
	if (UNLIKELY(UE::AITestSuite::TestsInProgress > 0)) \
	{ \
		if (!(InExpression))\
		{ \
			UE_LOG(LogTestableEnsures, Error, InFormat, ##__VA_ARGS__); \
			return; \
		}\
	} \
	else \
	{ \
		checkf(InExpression, InFormat, ##__VA_ARGS__); \
	}

#define aiTestableCheckfReturn(InExpression, ReturnExpression, InFormat, ... ) \
	if (UNLIKELY(UE::AITestSuite::TestsInProgress > 0)) \
	{ \
		if (!(InExpression)) \
		{ \
			UE_LOG(LogTestableEnsures, Error, InFormat, ##__VA_ARGS__); \
			ReturnExpression; \
		} \
	} \
	else \
	{ \
		checkf(InExpression, InFormat, ##__VA_ARGS__); \
	}
